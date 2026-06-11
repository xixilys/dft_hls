# 负载 1 Fixed-Case Complete HLS Compute Core 设计文档

## 0. 版本定位

当前文档定位：

| 版本 | 用途 | 范围 |
|---|---|---|
| `v1.0-rc` | 作为最终设计手册主体提交审核 | 明确 fixed-case complete compute core 的范围、数据流、模块、验证和 benchmark 口径 |
| `v1.0-final` | 作为进入核心编码前的实现基线 | 增加 V1 Baseline Configuration，确定 FFT 实现选型、`cdiaghg` solver 路线、descriptor 字段、augmentation/newd interface 和 sign-off checklist |

本文当前主体按 `v1.0-rc` 组织；文末列出 `v1.0-final` 需要补齐的实现基线项。文档统一使用“V1 基线配置”“实现选型”“编码前确定”“报告中明确”等工程表达。

## 1. 设计目标

本设计面向 QE workload 1：ground-state SCF / band 求解路径。第一版最终交付不是若干 smoke kernel，而是：

```text
workload1 fixed-case FPGA complete compute core
```

含义是：固定 demo case、固定有效势 `V_eff`、固定 FFT grid、固定 pseudopotential / augmentation layout、固定 `nsub` 和固定 Davidson update pattern，在单个 SCF 轮内，把 workload1 的主要计算子系统放到 FPGA compute core 中真实执行。

第一版目标不是实现完整 QE，也不是实现完整 FPGA 板卡系统，而是验证 FPGA 在 workload1 固定 case 的主要计算热区中是否有机会通过以下方式相对 GPU 形成优势：

```text
多 k 点流水
中间数据驻留
Hψ / projector / overlap / partial density 数据流融合
规则归约树
减少细粒度 host 控制和同步
```

第一版最终形态定义为：

```text
fixed-case complete compute core
```

含义是：

- 不从零实现 PCIe；
- 不实现完整 QE `pw.x`；
- 不实现完整 full-SCF；
- 不追求生产级通用性；
- 固定 case 下不能抽掉关键计算；
- FFT、Sψ、Gram、固定规模 `cdiaghg`、Davidson update、density IFFT / reduction、fixed-demo augmentation / newd 都必须在最终 compute core 路径中真实执行或有明确的 final-mode 覆盖。

smoke / debug path 只作为实现过程中的 bring-up mode，不允许作为最终研究 claim：

| 模式 | 性质 | 是否允许作为最终研究 claim |
|---|---|---|
| `debug_no_fft` | 调试 Hψ/projector/Gram，`vlocpsi_g_ref` 外部输入 | 否 |
| `debug_oracle_cdiaghg` | 调试 Gram/residual，`ε/C` 外部输入 | 否 |
| `debug_external_psi_r` | 调试 density，`ψ(r)` 外部输入 | 否 |
| `final_fixed_case_core` | FFT/vloc、Sψ、Gram、FPGA `cdiaghg`、Davidson update、density IFFT / reduction 在 FPGA 上真实执行 | 是 |
| `final_fixed_case_core_plus_newd` | 在 final core 基础上加入 fixed-demo augmentation / newd | 是，适合 interface / balanced case |

最终 V1 报告不得以 smoke path 作为主要结论。`Hψ_without_vloc_compute`、`cdiaghg_oracle`、external `ψ(r)` 只能用于单元 bring-up、reference 对照和调试。最终 V1 必须启用：

```text
FPGA FFT / vloc path
FPGA Sψ mode 1 or 2
FPGA Gram / overlap
FPGA fixed-size cdiaghg dense solver
FPGA Davidson residual / update path
FPGA IFFT + density path
fixed-demo augmentation / newd, if claiming interface-case density completeness
```

## 2. 设计结论

第一版最终 compute core 应实现 workload1 固定 case 中的以下流程：

```text
固定 demo case
固定 V_eff
单 SCF 轮内

ψ(G), β(G), D, V_loc(r), S parameters, occupations, weights
  → k-point / band batch scheduler

  → Hψ engine
      → scatter compact ψ(G) to FFT grid
      → IFFT: ψ(G) → ψ(r)
      → pointwise multiply: V_loc(r)ψ(r)
      → FFT: V_loc(r)ψ(r) → V_locψ(G)
      → kinetic Tψ
      → projector p_l=<β_l|ψ>
      → nonlocal V_NLψ=Σ_l D_l β_l p_l
      → Hψ = Tψ + V_locψ + V_NLψ

  → Sψ engine
      → at least simplified Sψ = ψ + projector_overlap_correction
      → target: QE-extracted Sψ operator / parameters

  → Gram / overlap engine
      → H_ij=<ψ_i|Hψ_j>
      → S_ij=<ψ_i|Sψ_j>

  → FPGA cdiaghg dense solver
      → solve H C = S C ε
      → output ε, C

  → Ritz rotation engine
      → Ψ_Ritz  = Ψ_sub C
      → HΨ_Ritz = HΨ_sub C
      → SΨ_Ritz = SΨ_sub C

  → Davidson residual / update path
      → residual r_n = HΨ_Ritz,n - ε_n SΨ_Ritz,n
      → residual norm
      → convergence mask
      → preconditioned residual
      → S-inner-product orthogonalization
      → trial/subspace append, fixed-size

  → density path
      → select occupied Ritz wavefunctions ψ_occ_g
      → FPGA IFFT: ψ_occ_g → ψ_occ_r
      → ρ_k(r)=Σ_n w_k occ_n,k |ψ_occ_n,k(r)|²
      → ρ_out(r)=Σ_k ρ_k(r)

  → fixed-demo augmentation / newd path, for interface case
      → augmentation density
      → ρ_total = ρ_out + augmentation density
```

第一版仍不覆盖以下内容。这些是通用性或系统边界取舍，不是跳过关键计算：

| 不做内容 | 为什么可以不做 |
|---|---|
| 完整 QE `pw.x` | 研究对象是 FPGA compute core，不是重写 QE |
| 完整 full-SCF loop | 外层 SCF 控制、I/O、restart、收敛策略继续由 host/QE 管 |
| PCIe shell / XRT / board runtime | 属于系统集成，不是 workload1 核心计算本身 |
| 任意 FFT grid / 任意 QE FFT planner | 第一版固定 demo grid 即可 |
| 所有 pseudopotential / 所有材料分支 | 第一版固定 representative case 和固定 layout 即可 |
| 生产级全尺寸 `cdiaghg` | 第一版固定 `nsub`，例如 16/32 或从 demo case 抽取固定规模 |
| 完整 QE restart / locking / exceptional Davidson branches | 第一版做 fixed-size inner loop 是合理取舍 |
| 生产级通用 `newd/addusdens` | 第一版做 fixed-demo augmentation 表和固定累加顺序 |
| `v_of_rho / mix_rho` 全流程 | 可留在 host 或后续；不是第一阶段证明 FPGA 主热区能力的必要条件 |

最终版不应跳过以下内容：

| 不应跳过内容 | 原因 |
|---|---|
| `vloc_psi / FFT` | 实测中它是 `h_psi` 内部最大子项，跳过会严重削弱 Hψ 代表性 |
| 固定规模 `cdiaghg` | 如果永远 oracle，FPGA 只能叫 Davidson debug dataflow，不能叫 fixed-case solver core |
| `Sψ` 至少 mode 1 | 否则 `S_ij` 只是 Gram 接口验证，不是完整 overlap 路径 |
| density IFFT + `sum_band` | `sum_band` 是 workload1 稳定第二热点 |
| fixed-demo `newd/addusdens` | 对 TiN/HfO2、Si/HfO2 等 interface / balanced case 有代表性 |

后文完整性评分采用两条口径，不能混用：

```text
fixed-case compute completeness:
  评价第一版在固定 demo case、固定 grid、固定 nsub、固定 layout 下是否真实执行关键计算。

production-generic completeness:
  评价是否覆盖完整 QE pw.x、任意 grid、所有 pseudopotential 分支、所有 Davidson 分支和板卡 runtime。
```

第一版最终目标是让 fixed-case compute completeness 达到 `A-` 或更高；production-generic completeness 可以明确留到后续阶段。

第一版尤其需要强调 `vloc_psi` 边界。production motif 实测中，`vloc_psi` 是 `h_psi` 内部最大子项，约占 `h_psi` 的 60.5% - 73.8%。因此：

```text
debug_no_fft: Hψ_without_vloc_compute
  输入 vlocpsi_g_ref，FPGA 只计算 kinetic + projector + nonlocal + Hψ sum。
  该模式用于验证数据流、projector、nonlocal writeback 和 Gram 接口。

final_fixed_case_core: Hψ_with_vloc_fft_compute
  设计探索阶段 FFT 来源不预先锁死；
  编码前必须确定一个 final FFT provider，
  在 FPGA 数据面中真实执行 ψ(G) → IFFT → V_loc(r)ψ(r) → FFT → V_locψ(G)。
  该模式是最终 V1 Hψ 路径。
```

如果最终报告仍停留在 `Hψ_without_vloc_compute`，则不得声明覆盖完整 `h_psi`，只能声明覆盖 `h_psi` 中除 `vloc_psi/FFT` 外的数据面骨架。

Hψ 完整性按以下口径声明：

| 模式 | Hψ 完整性 | 可以声明什么 |
|---|---|---|
| `debug_no_fft / Hψ_without_vloc_compute` | `B-` | 只用于 bring-up，不作为最终 Hψ claim |
| `final_fixed_case_core / Hψ_with_vloc_fft_compute` | `A-` | FPGA 通过可综合 FFT 真实计算 demo-size `vloc_psi`，fixed-case Hψ 子图完整 |
| 生产级通用 Hψ | 尚未达到 | 需要覆盖 QE 生产路径中的完整 3D FFT layout、G-vector scatter/gather、transpose、归一化、多 spin / 多规格网格和板卡级数据驻留 |
 
换言之，V1 final core 的主要风险不是单个 FFT primitive 的数学定义，而是 FFT primitive 与 QE compact G-space layout、3D transpose、HBM buffer、scatter/gather、normalization 和 reference 数据的一致集成。

## 3. 对应计算图区域

该 fixed-case compute core 对应 workload 1 计算图中的以下路径：

```text
electrons
  ├─ c_bands
  │   └─ cegterg / Davidson
  │       ├─ h_psi
  │       │   ├─ C_KINETIC: 动能项
  │       │   ├─ C_FFT_VLOC: scatter / IFFT / V_loc(r) multiply / FFT / gather
  │       │   ├─ R_PROJECT: calbec / projector
  │       │   ├─ R_NONLOCAL: add_vuspsi
  │       │   └─ C_HPSI: Hψ 合成
  │       ├─ C_SPSI: Sψ
  │       ├─ R_OVERLAP: H_ij / S_ij
  │       ├─ C_CDIAGHG: fixed-size generalized eigensolver
  │       ├─ C_RITZ_ROTATION: ΨC / HΨC / SΨC
  │       └─ C_UPDATE: Ritz residual / precondition / orthogonalize / trial 更新
  │
  └─ sum_band
      ├─ C_IFFT_DENSITY: ψ(G) → ψ(r)
      ├─ R_SUM_BAND: partial density / cross-k reduction
      └─ C_NEWD_FIXED: fixed-demo augmentation / newd, when interface density completeness is claimed
```

节点映射：

| Compute core 模块 | 计算图节点 | QE 计时项 |
|---|---|---|
| k 点任务队列 | `L_K`, `L_CBANDS` | `c_bands` 外层 |
| Davidson 局部状态 | `L_DAVIDSON`, `R_DIAG` | `cegterg` |
| 动能项 | `C_KINETIC` | `h_psi` 内部 |
| FFT / 局域势 | `C_FFT_VLOC` | `vloc_psi` |
| projector 投影 | `R_PROJECT` | `h_psi:calbec`, `calbec` |
| 非局域回写 | `R_NONLOCAL` | `add_vuspsi` |
| Hψ 合成 | `C_HPSI`, `T_HPSI` | `h_psi` |
| Sψ | `C_SPSI` | `s_psi` |
| overlap / Gram | `R_OVERLAP` | `cegterg:over` |
| 固定规模 cdiaghg | `C_CDIAGHG` | `cdiaghg` |
| Ritz rotation | `C_RITZ_ROTATION` | `cegterg` 子空间旋转 / Ritz vector 构造 |
| residual / update | `C_UPDATE`, `C_GPSI` | `cegterg:upda`, `g_psi` |
| density IFFT | `C_IFFT_DENSITY` | `sum_band` 内部 FFT 路径 |
| partial density | `R_SUM_BAND` 局部 | `sum_band:loo` |
| 跨 k density reduction | `R_SUM_BAND` 汇总 | `sum_band` |
| fixed-demo augmentation / newd | `C_NEWD_FIXED` | `newd`, `addusdens` |

## 4. 为什么选择这一块

本地 GPU QE 实测显示，production IC motif 中 workload 1 的主要时间集中在：

```text
c_bands ≈ electrons 的 70% - 86%
cegterg ≈ c_bands 的 93% - 97%
```

其中 `h_psi`、`cegterg:over`、`s_psi`、`update/last` 是 `cegterg` 内部需要单独看待的子路径；`sum_band` 是 `electrons` 下稳定第二热点。

选择本 compute core 的原因：

| 原因 | 说明 |
|---|---|
| 覆盖主要热区 | 覆盖 `c_bands/cegterg` 主体和 `sum_band` 前半段 |
| 保留 k 点流水特征 | 同一 SCF 轮内多个 k 点基本独立，适合任务流水 |
| 保留 FPGA 友好结构 | 点积、复数 MAC、归约树、向量流水线 |
| 避开第一阶段高风险通用化 | 不先做 PCIe shell、任意 FFT planner、全尺寸 eigensolver 和所有 QE 分支 |
| 能和 GPU 做子图对比 | 可定义明确输入输出和 correctness |

## 5. 非目标

第一版明确不做以下事项：

| 非目标 | 原因 |
|---|---|
| 完整 QE 移植 | 工程量过大，不符合第一阶段目标 |
| 完整 full-SCF 闭环 | SCF 外层控制和势更新不属于第一版核心 |
| 从零实现 PCIe | PCIe PHY/link/DMA 应使用厂商 IP 或平台 shell |
| 生产级通用 FFT provider/runtime | final core 编码前必须确定一个 FFT provider；第一版不承诺支持任意 FFT provider、任意 grid 或生产级 planner |
| 生产级完整 `cdiaghg` | debug path 先 oracle 化；final core 必须实现固定规模 FPGA dense eigensolver，但不承诺覆盖 QE 所有尺寸和数值分支 |
| 证明 FPGA 已比 GPU 快 | 第一版只提供 fixed-case compute core 的 correctness、HLS 估计和公平 subgraph baseline |
| 做资源/频率/能耗最终声明 | 需要 HLS/RTL/板卡证据后才能声明 |

## 6. 输入与输出定义

### 6.1 输入

第一版输入采用离线提取或生成的 QE-like 数据，不依赖完整 PCIe runtime。

```text
descriptor:
  version
  mode
  num_k
  num_bands
  num_occ
  num_trial
  num_subspace
  max_subspace
  num_g
  num_projectors
  num_grid
  max_davidson_iter
  residual_threshold
  precision_mode
  complex_layout
  spsi_mode
  vloc_mode
  cdiaghg_mode
  density_mode
  newd_mode
  fft_provider_id
  fft_normalization_mode
  fft_grid_x
  fft_grid_y
  fft_grid_z
  g_to_fft_map descriptors
  fft_to_g_map descriptors
  hbm_bank_plan_id
  solver_algorithm_id
  solver_precision_mode
  state_layout_id
  k_tile
  band_tile
  subspace_tile
  proj_tile
  g_tile
  grid_tile
  ritz_tile
  occ_tile
  layout descriptors / strides / alignment
```

数组输入：

| 名称 | 含义 | 形状示意 |
|---|---|---|
| `psi_trial_g[k][trial][g]` | 当前输入 trial vectors；debug 时可退化为原 `psi_g` | `[N_k, N_trial_in, N_G]` complex |
| `psi_subspace_g[k][i][g]` | Davidson persistent subspace basis，可为 HBM inout 或 core internal state buffer | `[N_k, N_sub_max, N_G]` complex |
| `hpsi_subspace_g[k][i][g]` | 与 `psi_subspace_g` 对齐的 HΨ subspace state | `[N_k, N_sub_max, N_G]` complex |
| `spsi_subspace_g[k][i][g]` | 与 `psi_subspace_g` 对齐的 SΨ subspace state | `[N_k, N_sub_max, N_G]` complex |
| `davidson_state_in[k]` | 当前 subspace / active band / restart 状态 | `state_t` |
| `active_mask_in[k][band]` | 当前 active band mask | `[N_k, N_band]` mask |
| `g2kin[k][g]` | 动能系数 `1/2 |k+G|²` | `[N_k, N_G]` real |
| `vlocpsi_g_ref[k][band][g]` | debug_no_fft 可预计算的局域势作用结果；final core 仅作为 correctness reference / compare input | `[N_k, N_band, N_G]` complex |
| `vloc_r[k_or_scf][r]` | final core FFT/vloc 路径使用的 real-space local potential | `[N_k or 1, N_grid]` real |
| `g_to_fft_map[k][g]` | 将 compact G-space wavefunction scatter 到 FFT grid 的索引映射 | `[N_k, N_G]` int |
| `fft_to_g_map[k][g]` | 从 FFT grid gather 回 compact G-space 的索引映射 | `[N_k, N_G]` int |
| `beta_g[k][proj][g]` | 非局域 projector | `[N_k, N_proj, N_G]` complex |
| `d_lm[proj][proj]` | 非局域势系数 | `[N_proj, N_proj]` complex/real |
| `spsi_params_or_ref` | final core 使用的 Sψ operator 参数；debug path 可退化为 `spsi_in` reference | 取决于 S 路径实现 |
| `psi_r_ref_or_density_input[k][band][r]` | debug_external_psi_r 路径输入，来自 CPU/QE 预转换的 `ψ(r)` 或等价 density 输入；final core 仅作为 correctness reference / compare input | `[N_k, N_band, N_grid]` complex 或约定格式 |
| `augmentation_params` | final_fixed_case_core_plus_newd 所需的 fixed-demo augmentation 表、投影密度参数和索引 | 固定 demo layout |
| `weights[k]` | k 点权重 | `[N_k]` real |
| `occupations[k][band]` | 占据数 | `[N_k, N_band]` real |
| `epsilon_ref[k][band]` | debug/reference 用本征值；final core 的主路径必须来自 FPGA dense solver | `[N_k, N_band]` real |
| `c_matrix_ref[k][i][j]` | debug/reference 用 Ritz / subspace rotation 系数；final core 的主路径必须来自 FPGA dense solver | `[N_k, N_sub, N_sub]` complex |

说明：

- `psi_trial_g` 是新 trial 输入，`psi_subspace_g / hpsi_subspace_g / spsi_subspace_g` 是 fixed-size Davidson inner loop 的持久状态；若实现选择 internal HBM/URAM state buffer，也必须在文档和报告中定义所有权、更新点和下一轮读取规则；
- debug_no_fft 可先用 `vlocpsi_g_ref` 作为输入，快速验证 Hψ 数据骨架；
- final core 必须接入可综合 FFT 实现，把 `vlocpsi_g_ref` 替换为 `ψ_subspace(G) → IFFT → V_loc(r)ψ(r) → FFT` 的真实计算路径；
- `spsi` debug path 可以使用参考输入，但 final core 至少使用 mode 1 的简化 operator，目标 mode 2 的 QE-extracted operator / parameters。
- debug_external_psi_r 默认输入 `ψ(r)` 或预计算 density 所需数据；final core 应复用 Hψ FFT/IFFT 路径或接入可综合 IFFT 实现，在 FPGA 内生成 `ψ(r)`；
- `epsilon_ref / c_matrix_ref` 只用于 debug/reference；final core 的 `epsilon/C` 必须由 FPGA fixed-size `cdiaghg` block 产生；
- `num_trial` 表示 Davidson 当前 trial 向量数量，`num_subspace` 表示 Gram / fixed-size `cdiaghg` 使用的子空间维度；二者在小 demo 中可以相同，但 descriptor 中必须分开。

### 6.2 输出

| 名称 | 含义 | 形状示意 |
|---|---|---|
| `hpsi_out[k][band][g]` | `Hψ` 结果 | `[N_k, N_band, N_G]` complex |
| `proj_p[k][band][proj]` | projector 投影 `p_l=<β_l|ψ>` | `[N_k, N_band, N_proj]` complex |
| `hij[k][i][j]` | `H_ij=<ψ_i|Hψ_j>` | `[N_k, N_sub, N_sub]` complex |
| `sij[k][i][j]` | `S_ij=<ψ_i|Sψ_j>` | `[N_k, N_sub, N_sub]` complex |
| `epsilon_out[k][band]` | FPGA fixed-size `cdiaghg` 输出本征值 | `[N_k, N_sub]` real |
| `c_matrix_out[k][i][j]` | FPGA fixed-size `cdiaghg` 输出系数矩阵 | `[N_k, N_sub, N_sub]` complex |
| `psi_ritz_out[k][band][g]` | `Ψ_Ritz = Ψ_sub C` 的 Ritz vectors | `[N_k, N_band, N_G]` complex |
| `hpsi_ritz_out[k][band][g]` | `HΨ_Ritz = HΨ_sub C` | `[N_k, N_band, N_G]` complex |
| `spsi_ritz_out[k][band][g]` | `SΨ_Ritz = SΨ_sub C` | `[N_k, N_band, N_G]` complex |
| `psi_occ_g_out[k][occ][g]` | density path 使用的 occupied Ritz wavefunctions | `[N_k, N_occ, N_G]` complex |
| `residual_vec_out[k][band][g]` | final update 路径的 Ritz-basis residual vector，可按 tile 输出或只保留内部 buffer | `[N_k, N_band, N_G]` complex |
| `residual_norm_out[k][band]` | residual norm / convergence summary | `[N_k, N_band]` real |
| `trial_append_out[k][trial][g]` | fixed-size Davidson update 产生的新 trial vectors，可按实现选择外部输出或内部 subspace buffer | `[N_k, N_trial_new, N_G]` complex |
| `davidson_state_out[k]` | 更新后的 subspace / active / restart 状态 | `state_t` |
| `active_mask_out[k][band]` | 更新后的 active band mask | `[N_k, N_band]` mask |
| `converged_mask_out[k][band]` | FPGA convergence check 输出 | `[N_k, N_band]` mask |
| `num_trial_next_out[k]` | append/restart 后下一轮 trial 数 | `[N_k]` int |
| `rho_k[k][r]` | 每个 k 点 partial density | `[N_k, N_grid]` real |
| `rho_out[r]` | 跨 k 点密度归约 | `[N_grid]` real |
| `rho_total[r]` | final_fixed_case_core_plus_newd 的 total density | `[N_grid]` real |

## 7. HLS 顶层接口草案

第一版顶层函数建议采用“数组 + descriptor”的 core-only 接口：

```cpp
void qe_w1_fixed_case_core_v1(
    const descriptor_t* desc,
    const complex_t* psi_trial_g,
    complex_t* psi_subspace_g,
    complex_t* hpsi_subspace_g,
    complex_t* spsi_subspace_g,
    state_t* davidson_state,
    const mask_t* active_mask_in,
    const real_t* g2kin,
    const complex_t* vlocpsi_g_ref,
    const real_t* vloc_r,
    const index_t* g_to_fft_map,
    const index_t* fft_to_g_map,
    const complex_t* beta_g,
    const complex_t* d_lm,
    const complex_t* spsi_params_or_ref,
    const complex_t* psi_r_ref_or_density_input,
    const augmentation_t* augmentation_params,
    const real_t* weights,
    const real_t* occupations,
    const real_t* epsilon_ref,
    const complex_t* c_matrix_ref,
    complex_t* hpsi_out,
    complex_t* proj_p_out,
    complex_t* hij_out,
    complex_t* sij_out,
    real_t* epsilon_out,
    complex_t* c_matrix_out,
    complex_t* psi_ritz_out,
    complex_t* hpsi_ritz_out,
    complex_t* spsi_ritz_out,
    complex_t* psi_occ_g_out,
    complex_t* residual_vec_out,
    real_t* residual_norm_out,
    complex_t* trial_append_out,
    state_t* davidson_state_out,
    mask_t* active_mask_out,
    mask_t* converged_mask_out,
    int* num_trial_next_out,
    real_t* rho_k_out,
    real_t* rho_out,
    real_t* rho_total_out
);
```

若某些 large state buffers 选择 internal HBM/URAM 而非外部指针，接口仍应保留等价的 state ownership 描述：

```text
subspace read point:
  Hψ/Sψ/Gram 读取 psi_subspace_g 的版本。

append write point:
  residual/update 生成 trial_append 后写入 psi_subspace_g 的 next slot。

state commit:
  davidson_state_out、active_mask_out、converged_mask_out、num_trial_next_out
  定义下一轮 inner-loop 的读取范围和 active bands。

one-step mode:
  若只输出 trial_append_out 而不 commit state，只能声明 one-step Davidson update，
  不能声明 fixed-size Davidson inner-loop 闭合。
```

接口原则：

```text
第一版：模拟 HBM/DDR 数组接口
后续：映射到 AXI m_axi / AXI stream / HBM banks
不在第一版实现 PCIe 协议
```

complex layout 约束：

```text
V1 functional:
  可以使用 AoS complex_t {real, imag}，优先降低 C-sim 和 reference 对接风险。

V1 performance:
  必须记录是否使用 AoS、SoA 或 packed vector type。
  所有大数组按 AXI bus width 对齐。
  G 维度和 grid 维度必须 contiguous，便于 burst。
```

HLS 参数应在 descriptor 或编译期配置中显式化：

```text
K_INFLIGHT
BAND_TILE
PROJ_TILE
G_TILE
GRID_TILE
G_LANES
ACCUM_TREE_RADIX
REAL_TYPE
```

## 8. Memory layout and HBM banking plan

第一版即使不接真实板卡，也必须给出内存布局和 bank plan 草案。原因是 HLS 的 II、burst、并发 k 点和 reduction lane 数量都受 memory system 限制。

| Buffer | 访问模式 | 建议 layout | HBM / AXI 建议 |
|---|---|---|---|
| `psi_subspace_g` | subspace × G 连续读，Hψ / Sψ / Gram / Ritz rotation 多模块复用 | `k-major, subspace-tile, g-contiguous` | persistent state，多读 port，按 k 或 subspace tile 分 bank |
| `psi_trial_g` | 新 trial vector 输入，append 前载入 | `k-major, trial-tile, g-contiguous` | 可复用 `psi_subspace_g` bank 或独立 staging bank |
| `psi_ritz / psi_occ_g` | Ritz rotation 输出，density IFFT 消费 | `k-major, band/occ-tile, g-contiguous` | 与 density IFFT 近邻 bank，避免和 projector 争端口 |
| `beta_g` | projector × G 点积读 | `k-major, proj-tile, g-contiguous` | projector engine 独立 bank，避免与 `psi_subspace_g` 争端口 |
| `vlocpsi_g_ref` | debug_no_fft 与 Hψ sum 同步读；final core 仅作为 reference compare | 与 `psi_subspace_g` 同 tile | 独立 bank；debug path 标记为预计算输入 |
| `vloc_r` | final core real-space pointwise multiply 读 | `k/scf-major, grid-contiguous` | FFT/vloc engine 独立 bank 或只读 cache |
| `g_to_fft_map / fft_to_g_map` | compact G 与 FFT grid 间 scatter/gather | `k-major, g-contiguous` | 小索引表可 BRAM/URAM cache，较大 case 放 HBM |
| `fft_grid_buffer` | final core FFT input/output 工作区 | grid-tile contiguous | BRAM/URAM ping-pong；大 grid 时 HBM spill |
| `hpsi_subspace_g` | 写后给 Gram / Ritz rotation 读 | ping-pong tile buffer 或 persistent state | HBM + BRAM/URAM tile cache |
| `spsi_subspace_g` | 写后给 Gram / Ritz rotation 读 | 与 `hpsi_subspace_g` 对齐 | 独立 bank 或复用 ping-pong |
| `hpsi_ritz / spsi_ritz` | Ritz residual 输入 | 与 `psi_ritz` 对齐 | on-chip tile 优先，必要时 HBM spill |
| `proj_p_out` | projector 输出，小于 G 向量 | `k-major, band, proj` | on-chip partial sum 后 batch flush |
| `hij/sij` | 小矩阵写 | `k-major, i, j` | BRAM/URAM 优先，完成后 flush |
| `psi_r_ref_or_density_input` | debug_external_psi_r grid 连续读；final core 仅作 reference compare | `k-major, band-tile, grid-contiguous` | density reference / debug 独立 bank |
| `rho_k/rho_out` | grid 归约读写 | grid tile contiguous | 多 bank 分片 + reduction merge |

debug path 可采用保守的 HBM 多次读或写回再读策略；final core 应评估 tile cache / fanout，减少 `psi` 在 Hψ、Sψ、Gram、density 之间的重复搬运。

final report 必须给出最小 traffic model。第一版可先用 symbolic formula，编码前用 V1 基线配置中的 fixed case 参数代入：

```text
bytes_psi_subspace_read_hpsi   = N_k * N_sub   * N_G    * sizeof(complex)
bytes_beta_g_read_project      = N_k * N_proj  * N_G    * sizeof(complex)
bytes_proj_p_write             = N_k * N_sub   * N_proj * sizeof(complex)
bytes_hpsi_write               = N_k * N_sub   * N_G    * sizeof(complex)
bytes_spsi_write               = N_k * N_sub   * N_G    * sizeof(complex)
bytes_gram_read                = N_k * N_sub^2 * N_G    * 2 * sizeof(complex)
bytes_hij_sij_write            = N_k * N_sub^2          * 2 * sizeof(complex)
bytes_ritz_rotation            = N_k * N_occ * N_sub * N_G * 3 * sizeof(complex)
bytes_fft_grid_rw              = N_k * N_band_tile * N_grid * FFT_passes * sizeof(complex)
bytes_rho_write                = N_k * N_grid * sizeof(real)
bytes_rho_reduce               = N_k * N_grid * sizeof(real)
bytes_newd                     = fixed_demo_aug_contrib_count * contribution_size
```

bank assignment 也必须在编码前确定。示例绑定如下，实际 bank 数按目标板卡调整：

| HBM bank / pseudo-channel | 绑定 buffer | 冲突控制 |
|---|---|---|
| `HBM[0:3]` | `psi_subspace_g`, `psi_trial_g` | Hψ/Sψ/Gram 读按 tile 仲裁 |
| `HBM[4:7]` | `beta_g` | projector engine 独占优先 |
| `HBM[8:9]` | `vloc_r`, `g_to_fft_map`, `fft_to_g_map` | FFT/vloc 只读 cache |
| `HBM[10:13]` | `fft_grid_buffer` ping-pong | scatter/gather 和 FFT transpose 分时 |
| `HBM[14:17]` | `hpsi_subspace_g`, `spsi_subspace_g` | Gram / Ritz rotation 读写分 tile |
| `HBM[18:19]` | `psi_ritz`, `psi_occ_g`, `rho_k`, `rho_out` | density IFFT 与 rho reduction 分阶段 |
| `HBM[20]` | augmentation tables / contribution streams | newd engine 只读表 + 私有累加 |
| `HBM[21]` | reference / compare buffers | 不进入 final performance path |

性能报告必须包含 per-module read/write byte count、required effective bandwidth、HBM pseudo-channel assignment、AXI master count、expected burst length、crossbar conflict analysis，以及 cosim / synth 中的 stall 和 FIFO backpressure。

## 9. 模块划分

### 9.1 k 点调度器

职责：

```text
读取 descriptor
遍历 k_point_list
发射 k 点任务
记录每个 k 点状态
等待 partial density 完成
触发 cross-k reduction
```

第一版可以是 HLS FSM，也可以是 host testbench 循环驱动多个 HLS 模块。若目标是体现 FPGA 本地控制，应保留独立 scheduler 模块。

### 9.2 Hψ engine

数学：

```text
(Tψ)_G = 1/2 |k+G|² ψ_G
p_l = <β_l | ψ>
V_NLψ = Σ_l D_l β_l p_l
Hψ = Tψ + V_locψ + V_NLψ
```

子模块：

| 子模块 | 数据模式 |
|---|---|
| kinetic pipeline | one-to-one vector map |
| local potential FFT pipeline | scatter to FFT grid + IFFT + pointwise multiply + FFT + gather |
| projector dot product | many-to-one reduction |
| nonlocal writeback | one-to-many + reduction |
| hpsi sum | vector add |

debug_no_fft 中 `V_locψ` 输入来自 `vlocpsi_g_ref`，不从 FFT 计算。final core 中 `V_locψ` 必须由 FPGA 数据面真实计算：

```text
compact ψ(G)
  → scatter to FFT grid
  → IFFT to ψ(r)
  → pointwise multiply V_loc(r)ψ(r)
  → FFT to V_locψ(G_grid)
  → gather compact V_locψ(G)
```

FFT 实现来源在探索阶段不预先限定，可以评估 vendor FFT/IP、开源 FFT、自研 HLS FFT、Vitis DSP FFT、平台 FFT block 或项目已有 FFT block。但进入编码前必须确定一个 final provider，否则 latency、II、resource、stream width、normalization、3D transpose、HBM spill 和 scatter/gather map 都无法定量。

固定 FFT spec：

| 项 | final V1 必须确定 |
|---|---|
| FFT provider | 例如 Vitis DSP SSR FFT / vendor FFT IP / existing project FFT / in-house HLS FFT 中选一个 |
| FFT grid | `Nx × Ny × Nz`，来自主 demo case |
| transform type | complex-to-complex |
| 3D 实现 | `1D FFT × 3 + transpose` 或 `2D FFT + 1D FFT`，必须写清 |
| normalization | forward / inverse scale 与 QE / NumPy reference 一致 |
| compact G mapping | `g_to_fft_map / fft_to_g_map` 的冲突、padding 和 missing-G 规则 |
| transpose buffer | BRAM/URAM ping-pong 或 HBM spill |
| batch 粒度 | per band / band tile / k tile |
| precision | fp64 / fp32 / mixed，final report 必须标注 |
| pass criteria | `V_locψ(G)` per-band L2 relative error |

final core 必须报告 FFT provider、license / 复用约束、FFT grid shape、normalization convention、scatter/gather 映射、HBM traffic、latency、II、资源和 correctness。

注意：由于 `vloc_psi` 是实测 `h_psi` 内部最大子项，debug_no_fft 性能报告必须标记为 `Hψ_without_vloc_compute`。final core 必须标记为 `Hψ_with_vloc_fft_compute`，才能讨论完整 `h_psi` 子图的代表性。

final core 的 FFT/vloc 仍不是“完整 QE FFT 子系统”。它只要求覆盖固定 demo case 的 FFT grid、G-vector layout 和 local potential 路径；任意网格、完整 QE FFT planner、MPI/并行 transpose、所有数据布局适配留到后续阶段。

Hψ 完整性评价：

| 模式 | Hψ 完整性 | 评分 | 可以声明什么 |
|---|---|---|---|
| `debug_no_fft / Hψ_without_vloc_compute` | 数据骨架完整，计算不完整 | `B-` | FPGA 实现 kinetic + projector + nonlocal + Hψ sum，但 `vloc_psi/FFT` 由外部预计算，只用于 bring-up |
| `final_fixed_case_core / Hψ_with_vloc_fft_compute` | fixed-case Hψ 计算完整 | `A-` | FPGA 通过可综合 FFT 实现真实计算 demo-size `vloc_psi`，可讨论完整 Hψ 子图的代表性和瓶颈 |
| 生产级通用 Hψ | 尚未达到 | N/A | 需要覆盖完整 QE FFT 子系统、任意 grid/layout、多配置数据路径和板卡级数据驻留 |

因此，本设计对 Hψ 的准确表述应为：debug_no_fft 的 Hψ 计算完整性不足；final core 通过真实 FFT/vloc 后具备 workload1 子图代表性，但仍不等价于完整 QE Hψ 实现。

projector engine 建议采用参数化微架构：

```text
for k
  for band_tile
    for proj_tile
      for g_tile
        parallel complex MAC lanes
        local partial sum
      reduction tree over lanes
      write p_l
```

关键风险：

```text
N_G 大，dot product 受 memory bandwidth 和 reduction tree 双重限制；
beta_g 与 psi_subspace_g 若 bank 冲突，会直接拉高 II；
fp64 complex MAC 消耗 DSP 多，V1 应先参数化 lane 数；
projector / band 过度展开会导致资源不可收敛。
```

### 9.3 Sψ engine

第一版定义三种 `spsi_mode`：

| mode | 方案 | 说明 | 可声明范围 |
|---|---|---|---|
| `0` | `spsi_in` reference only | 最低风险，先验证 overlap / Gram 数据流 | 只能声明 Gram 数据流，不声明 FPGA 覆盖 Sψ |
| `1` | simplified `Sψ = ψ + projector_overlap_correction` | 固定 USPP-like layout，保留 projector 相关结构 | 可声明简化 Sψ 路径 |
| `2` | QE-extracted Sψ operator / parameters | 使用 QE 提取的 Sψ 参数或等价 reference operator | 用于 final correctness report |

无论采用哪种，`S_ij=<ψ_i|Sψ_j>` 的输出接口必须存在。

如果最终报告仍使用 `spsi_mode=0`，则只能声明 overlap / Gram reduction 被验证，不能声明 Sψ 路径被 FPGA core 覆盖。

Sψ 完整性评价：

| mode | 含义 | 完整性 | 评分 | 可声明范围 |
|---|---|---|---|---|
| `0` | `spsi_in` reference only | 只验证接口和 Gram 数据流 | `C` | 不算 FPGA 覆盖 Sψ |
| `1` | simplified `Sψ = ψ + projector_overlap_correction` | 简化计算路径成立 | `B` | 可声明简化 Sψ 路径 |
| `2` | QE-extracted Sψ operator / parameters | 对 demo case 具备更强数值代表性 | `A-` | 可用于 final correctness report |

debug path 中 Sψ 可以只是接口完整，不要求计算完整。final core 至少应达到 `spsi_mode=1`，目标是 `spsi_mode=2`；否则 `H_ij/S_ij` 中的 S 分支代表性偏弱，只能作为 Gram 数据流验证。

### 9.4 overlap / Gram engine

数学：

```text
H_ij = <ψ_i | Hψ_j>
S_ij = <ψ_i | Sψ_j>
```

数据模式：

```text
for i in subspace:
  for j in subspace:
    reduction over G:
      conj(ψ_i[G]) * Hψ_j[G]
      conj(ψ_i[G]) * Sψ_j[G]
```

这是第一版最重要的 FPGA 友好模块之一：大量复数 MAC 和规整归约。

应明确是否利用 Hermitian 结构：

```text
H_ij = conj(H_ji)
S_ij = conj(S_ji)
```

debug path 可以为实现简单计算 full matrix；final core 建议只计算上三角或下三角并补齐。性能报告必须标注 `full matrix compute` 或 `Hermitian half matrix compute`。

建议误差检查：

```text
matrix Frobenius relative error
max |H_ij - conj(H_ji)|
max |S_ij - conj(S_ji)|
eigmin(S) > tolerance
```

Gram / overlap 完整性评价：

| 维度 | 评价 |
|---|---|
| 输入输出 | `ψ_i`、`Hψ_j`、`Sψ_j` 到 `H_ij/S_ij` 定义清楚 |
| 数学语义 | 直接对应子空间投影矩阵构造 |
| FPGA 适配性 | 大量复数 MAC + 规整 reduction tree，适合 HLS 参数化展开 |
| correctness | 可用 CPU complex dot-product、Hermitian error、Frobenius relative error 和 `eigmin(S)` 独立验证 |
| 下游接口 | 与 `cdiaghg_oracle` 自然衔接 |
| workload 对应 | 直接对应 `cegterg:over` 热点 |

该模块是当前设计中完整性较强的核心亮点。fixed-case functional completeness 可评为 `A`；若 final core 利用 Hermitian half matrix compute 并给出误差和性能报告，则 fixed-case performance relevance 可评为 `A-`。debug path 允许 `full matrix compute`，功能正确但性能偏保守。

性能报告必须明确：

```text
Gram mode:
  full_matrix_compute
  hermitian_half_matrix_compute

reported metrics:
  complex MAC count
  reduction tree structure
  matrix tile size
  accumulator precision
  achieved II / latency
  effective bandwidth
```

### 9.5 cdiaghg / Davidson dense solver

`cdiaghg` 是完整性中最容易被质疑的环节。若长期只使用 oracle/callback，则本设计只能称为 Davidson debug dataflow bring-up，不能称为 fixed-case Davidson solver core。

因此本设计采用分层策略：

| 档位 | cdiaghg 实现 | 可声明范围 |
|---|---|---|
| `debug_oracle_cdiaghg` | `cdiaghg_oracle` / callback | 只声明 Davidson 主要数据面 bring-up，不声明 FPGA eigensolver |
| `final_fixed_case_core` | 固定规模 FPGA dense eigensolver block，覆盖 demo case 的 `H C = S C ε` | 可声明固定规模 `cdiaghg` 子块在 FPGA 上实现 |
| `final_fixed_case_core` with update | 将 Hψ/Sψ/Gram/FPGA `cdiaghg`/residual/update 组成固定规模完整 Davidson 内循环 | 可声明 demo-size Davidson solver 流程在 FPGA 上闭合 |

debug oracle/callback 契约仍需保留，用于 bring-up、reference checker 和 FPGA dense solver 对照：

```text
cdiaghg_oracle input:
  H_ij[k][nsub][nsub]
  S_ij[k][nsub][nsub]

cdiaghg_oracle output:
  epsilon[k][nsub]
  C[k][nsub][nsub]
  converged_mask[k][nsub] or selected band range

numerical checks:
  H Hermitian check
  S Hermitian positive-definite check
  ||H C - S C epsilon|| residual check

allowed reference implementation:
  CPU LAPACK
  GPU cuSOLVER
  QE extracted reference

debug-only implementation:
  diagonal estimate
```

final core FPGA dense eigensolver 的最低要求：

```text
input:
  Hermitian H[nsub][nsub]
  Hermitian positive-definite S[nsub][nsub]

output:
  eigenvalues epsilon[nsub]
  eigenvectors / coefficients C[nsub][nsub]

minimum supported size:
  fixed demo nsub chosen from target case

preferred final algorithm:
  1. Check S Hermitian positive-definite.
  2. Cholesky: S = L L^H.
  3. Transform H C = S C epsilon into standard Hermitian A y = epsilon y.
  4. Solve A y = epsilon y with fixed-size Jacobi or QR-style Hermitian eigensolver.
  5. Back-transform C = L^{-H} y.
  6. Validate ||H C - S C epsilon|| and C^H S C ≈ I.

allowed implementation route:
  combinational use of library/IP building blocks + fixed-size wrapper,
  or in-house HLS blocks with the same numerical contract.

required reports:
  ||H C - S C epsilon||
  C^H S C ≈ I
  eigenvalue relative error vs oracle
  resource / latency / II
  supported nsub and precision
```

必须在编码前确定：

| 项 | 确定要求 |
|---|---|
| `nsub_final` | `16` / `32` / target case exact value 之一 |
| `precision_final` | fp64 functional first；mixed precision 只能作为附加探索 |
| matrix storage | BRAM/URAM on-chip，若 spill 到 HBM 必须报告 |
| solver concurrency | one k at a time 或 one solver CU per k tile |
| solver failure behavior | `S` not SPD、eigensolver not converged、NaN/Inf 的 mask 和 report |
| reference checker | CPU LAPACK / GPU cuSOLVER / QE extracted reference |

diagonal-only estimate 只能用于 debug，不允许进入 final core 结论。

Davidson 完整性评价：

| 维度 | 评价 | 评分 |
|---|---|---|
| Davidson 数据面 | Hψ / Sψ / H_ij / S_ij / residual/update 数据路径已覆盖 | `A-` fixed-case |
| debug cdiaghg | 由 oracle/callback 提供，不是 FPGA eigensolver | `C` |
| final cdiaghg | 固定规模 FPGA dense solver，覆盖 demo case | `A-` fixed-case |
| final Davidson 内循环 | 固定规模完整数据面 + dense solver + residual/update 控制闭合 | `A-` fixed-case，仍非完整 QE production Davidson |

报告措辞必须避免：

```text
FPGA 部署了完整 Davidson eigensolver。  # 禁止，除非限定为 fixed-case demo-size inner loop
```

推荐措辞：

```text
debug_oracle_cdiaghg 打通 Davidson 主要数据面，cdiaghg 由 oracle/callback 提供，仅作 bring-up。
final_fixed_case_core 部署了固定规模 FPGA cdiaghg dense solver。
final_fixed_case_core 部署了固定规模 demo-size Davidson inner-loop compute core。
```

### 9.6 Ritz rotation engine

final_fixed_case_core 中，`cdiaghg` 输出的 `C` 不是可选调试量，而是 residual、density 和 trial update 的核心输入。子空间对角化后，物理 residual 应在 Ritz basis 中计算。

给定 subspace basis `Ψ_sub`、`HΨ_sub`、`SΨ_sub` 和 `cdiaghg` 输出 `C`：

```text
Ψ_Ritz  = Ψ_sub C
HΨ_Ritz = HΨ_sub C
SΨ_Ritz = SΨ_sub C
```

逐元素形式：

```text
psi_ritz[k][n][G]  = Σ_i psi_subspace[k][i][G]  * C[k][i][n]
hpsi_ritz[k][n][G] = Σ_i hpsi_subspace[k][i][G] * C[k][i][n]
spsi_ritz[k][n][G] = Σ_i spsi_subspace[k][i][G] * C[k][i][n]
```

该模块可用 GEMV/GEMM/AXPY 风格实现。HLS 微架构应参数化 `N_SUB_TILE`、`N_BAND_TILE`、`G_LANES` 和 accumulator precision。

Ritz rotation pass criteria：

```text
Ritz rotation L2 error vs CPU reference;
residual vector error after Ritz rotation;
residual norm error;
accumulator precision;
traffic and latency.
```

除非 `C` 明确为单位矩阵，final core 禁止把 `Hψ_i - ε_i Sψ_i` 当作 Davidson residual。

### 9.7 update / residual engine

debug path 不实现完整 Davidson update，只保留 residual summary；final core 使用 FPGA dense solver 输出驱动 residual，并必须实现固定规模完整 update 路径。

```text
debug-only:
  r_i = Hψ_i - ε_i Sψ_i

final:
  r_n = HΨ_Ritz,n - ε_n SΨ_Ritz,n
  norm_r,n = ||r_n||
```

`ε/C` 可以来自：

| 来源 | 说明 |
|---|---|
| QE reference | 最低风险，用真实 reference 驱动 residual |
| CPU/GPU callback | debug path 中由外部 dense solver 提供 |
| FPGA dense solver | final core 使用固定规模 `cdiaghg` block 提供 |
| 简化 diagonal estimate | 只用于数据通路 debug，不用于严肃数值判断 |

debug residual/update 可以使用 `cdiaghg_oracle` 的 `epsilon/C` 或 QE extracted reference。final core residual/update 应使用 FPGA dense solver 输出的 `epsilon/C`，先经过 Ritz rotation engine 生成 `Ψ_Ritz/HΨ_Ritz/SΨ_Ritz`，再计算 residual，并与 oracle 对照。debug path 可以只计算 trial-basis residual 和 `norm_r` 的 bring-up output。

完整 update 不应只停在 `norm_r`。固定规模 Davidson update 至少包含：

```text
for each unconverged band:
  compute or read psi_ritz_n, hpsi_ritz_n, spsi_ritz_n
  residual r_n = HΨ_Ritz,n - ε_n SΨ_Ritz,n
  residual norm ||r_n||
  convergence check ||r_n|| < threshold
  precondition z_n = P^{-1} r_n
  orthogonalize z_n against current subspace under S-inner-product
  normalize z_n
  append z_n to trial / subspace if selected
  update active mask / converged mask / next num_trial
```

final update engine 最低要求：

| 功能 | debug path | final core |
|---|---|---|
| Ritz rotation `ΨC / HΨC / SΨC` | 不要求 | 必须 |
| residual vector `r` | 可选 / summary | 必须，且来自 Ritz basis |
| residual norm | 必须 | 必须 |
| convergence mask | 可由 oracle 提供 | FPGA 计算 |
| preconditioning | 不要求 | 固定公式 FPGA 实现 |
| S-inner-product orthogonalization | 不要求 | FPGA 实现固定规模 Gram-Schmidt / equivalent |
| trial vector append | 不要求 | FPGA 更新 trial/subspace buffer |
| next-iteration control | 不要求 | 固定规模 FSM |

允许的 final fixed-case 简化：

```text
固定 max_subspace / max_trial
固定 preconditioner 公式
固定 band batch
固定正交化顺序
不覆盖 QE 所有 restart / locking / exceptional paths
```

residual / update 完整性评价：

| 维度 | 评价 | 评分 |
|---|---|---|
| debug residual summary | 只形成 `Hψ/Sψ/ε` 的数值闭环 | `B` |
| debug 完整 update | 未覆盖子空间扩展、预条件、trial 更新 | `C` |
| final fixed-size update | 覆盖 Ritz rotation、Ritz residual、precondition、orthogonalization、trial append、convergence control | `A-` fixed-case，仍非 QE production update |

报告措辞必须避免：

```text
debug path 实现了完整 Davidson update。  # 禁止
```

推荐措辞：

```text
debug path 提供 residual summary。
final core 使用 FPGA cdiaghg 输出驱动 Ritz rotation 和 residual vector / norm。
final core 实现固定规模 demo-size Davidson update path。
```

### 9.8 partial density engine

数学：

```text
ψ_occ_g[k][n][G] = selected occupied Ψ_Ritz vectors
ψ_occ_r[k][n][r] = IFFT(ψ_occ_g[k][n][G])
ρ_k(r) = Σ_n w_k occ_n,k |ψ_occ_r[k][n][r]|²
ρ_out(r) = Σ_k ρ_k(r)
```

第一版 density 路径分三档：

| 档位 | 实现范围 | 可声明范围 |
|---|---|---|
| `debug_external_psi_r` | 输入 `ψ(r)` 或预计算 density 数据，计算 `ρ_k` 和 `ρ_out` | 覆盖 `sum_band:loo` 主循环和 cross-k reduction |
| `final_fixed_case_core` | FPGA 内部通过可综合 IFFT / 复用 Hψ FFT path 从 occupied Ritz vectors `ψ_occ_g` 生成 `ψ_occ_r`，再计算 `ρ_k/ρ_out` | 覆盖 band-solve 后 `C_IFFT → sum_band:loo → cross-k reduction` |
| `final_fixed_case_core_plus_newd` | 在 final core 基础上加入固定 demo 的 augmentation / `addusdens` / `newd` 路径 | 覆盖固定 demo 的完整 density update 子图 |

debug path 可以先输入 `ψ(r)` 或预计算 density 所需数据。final core 不能长期依赖外部 `ψ(r)` reference，也不能直接使用 raw input `psi_trial_g` 做 density，除非 fixed test 明确规定输入就是 already-converged occupied states。

Density debug pass criteria：

```text
input psi_r is generated by CPU/QE reference;
rho_k and rho_out match CPU reference;
report covers sum_band:loo only;
no claim for addusdens/newd before final_fixed_case_core_plus_newd.
```

Density final core pass criteria：

```text
input ψ_occ_g comes from selected occupied Ritz vectors;
ψ_occ_g is transformed to ψ_occ_r on FPGA;
IFFT normalization and grid layout match CPU/QE reference;
rho_k and rho_out match CPU reference;
report covers density-from-Ritz IFFT + sum_band:loo + cross-k reduction.
```

Density final_plus_newd pass criteria：

```text
augmentation_params are fixed for the demo case;
addusdens/newd contribution is computed on FPGA;
rho_total = rho_out + augmentation density matches CPU/QE reference;
total charge error is reported;
report scope is fixed-demo full density update, not production-generic newd.
```

fixed-demo newd / addusdens data contract：

```text
input:
  becsum or projector density contribution
  augmentation_params
  atom/projector offsets
  grid index table
  q_ij(r) / augmentation coefficients

compute:
  private tile accumulation
  deterministic reduction
  rho_aug(r)
  rho_total(r) = rho_out(r) + rho_aug(r)

output:
  rho_aug
  rho_total
  total_charge
```

写冲突处理必须在 final_plus_newd 中确定一种方案：

| 方案 | 说明 | final 建议 |
|---|---|---|
| grid-tile privatized accumulation | 每个 PE / atom tile 写私有 buffer，最后 merge | 推荐 |
| atom/projector privatized buffer | 按 atom / projector 分块规避写冲突 | 可选 |
| sorted contribution stream | 先按 grid index 排序，再 streaming reduction | 可选，排序成本需报告 |
| direct HBM scatter | 直接向 rho grid scatter add | 只作保守 baseline，不建议作为 final 性能路径 |

若主 demo case 是 `tin_hfo2_interface_scf`，`final_fixed_case_core_plus_newd` 应作为主 completion target；否则 interface/balanced case 的 density completeness 不应声明为 final。

partial density / density update 完整性评价：

| 维度 | 评价 | 评分 |
|---|---|---|
| debug partial density | `sum_band:loo` 主循环和 cross-k reduction 完整 | `A-` |
| debug 完整 density update | 不覆盖 IFFT、augmentation、`addusdens/newd` | `C+` |
| final density path | FPGA 内生成 `ψ(r)` 并完成 density reduction | `A-` |
| final_plus_newd fixed-demo density update | 加入固定 demo augmentation / `addusdens/newd` | `A-`，但仍非生产级通用 density update |

## 10. 数据流时序

同一个 SCF 轮内：

```text
V_eff 固定
Host/testbench 提交 k_batch
FPGA scheduler 发射 k 任务
```

每个 k 点：

```text
init / load ψ, β, D
  → Hψ engine
      → scatter / IFFT / V_loc(r) multiply / FFT / gather
  → Sψ engine
  → overlap / Gram
  → FPGA fixed-size cdiaghg dense solver
  → Ritz rotation ΨC / HΨC / SΨC
  → Ritz residual / precondition / orthogonalization / trial append
  → partial density ρ_k
      → select occupied Ritz vectors ψ_occ_g
      → IFFT ψ_occ_g → ψ_occ_r
  → fixed-demo augmentation / newd, when enabled
```

跨 k 点：

```text
ρ_out(r) = Σ_k ρ_k(r)
```

最终输出：

```text
Hψ
H_ij / S_ij
epsilon / C
psi_ritz / psi_occ_g
Ritz residual vector / norm / convergence mask
trial append / updated subspace state
ρ_k
ρ_out
ρ_total, when final_fixed_case_core_plus_newd is enabled
```

### 10.1 数据流完整性评价

从数据面角度，第一版 core 已经形成闭合子图：

```text
ψ(G), β(G), D, V_loc(r), FFT maps, Sψ params, weights, occupations, augmentation params
  → Hψ engine
      → scatter compact ψ(G) to FFT grid
      → IFFT ψ(G) → ψ(r)
      → pointwise V_loc(r)ψ(r)
      → FFT / gather V_locψ(G)
      → kinetic
      → projector p_l=<β_l|ψ>
      → nonlocal writeback V_NLψ
      → Hψ = Tψ + V_locψ + V_NLψ
  → Sψ engine
  → overlap / Gram
      → H_ij=<ψ_i|Hψ_j>
      → S_ij=<ψ_i|Sψ_j>
  → FPGA fixed-size cdiaghg dense solver
  → Ritz rotation ΨC / HΨC / SΨC
  → Ritz residual / precondition / orthogonalization / trial append
  → select occupied Ritz vectors ψ_occ_g
  → IFFT ψ_occ_g → ψ_occ_r
  → partial density ρ_k
  → cross-k reduction ρ_out
  → fixed-demo augmentation / newd → ρ_total, when enabled
```

这意味着第一版不只是单个 projector kernel 或单个 Gram kernel，而是把 workload1 中多个相关算子串成了有物理语义的数据面。按 final mode 定义，数据流完整性可评为 `A-`：功能链条较完整，关键计算不再依赖 debug reference 路径。

debug path 允许把 `V_locψ`、`ψ(r)`、`epsilon/C` 作为 reference 输入来做单元 bring-up，但这些旁路不属于 final_fixed_case_core 的最终性能路径。

final core 内部不应实现成单个巨型函数体。顶层 API 可以是 `qe_w1_fixed_case_core_v1(...)`，但 HLS 内部建议采用 dataflow submodules：

```text
load_psi_beta_D
  → fft_vloc_engine
  → projector_engine
  → nonlocal_writeback
  → hpsi_sum
  → spsi_engine
  → gram_engine
  → cdiaghg_solver
  → ritz_rotation_engine
  → residual_update_engine
  → density_ifft_engine
  → density_reduce_engine
  → newd_engine
  → rho_merge
```

每条边必须标注数据承载方式：

```text
stream
BRAM/URAM tile buffer
HBM ping-pong buffer
persistent HBM state
```

### 10.2 数据流仍需优化的点

后续实现时需要重点收紧以下数据流细节：

| 优化点 | 当前状态 | V1 实现要求 |
|---|---|---|
| `ψ` fanout | `psi_subspace/psi_ritz/psi_occ` 同时被 Hψ、Sψ、Gram、density 使用 | 明确采用 HBM 多次读、写回再读，还是 BRAM/URAM tile cache fanout |
| Hψ 到 Gram 的中间数据 | `hpsi_out` 既是输出也是 Gram 输入 | 定义 ping-pong buffer 或 tile flush / reload 规则 |
| FFT/vloc 数据路径 | final core 需要真实计算 `vloc_psi` | 明确 scatter/gather、FFT normalization、grid buffer 和 HBM spill 策略 |
| Sψ 来源 | debug 可为 reference input；final core 至少 mode 1，目标 mode 2 | `spsi_mode` 必须进入 descriptor 和报告 |
| Ritz rotation | residual 和 density 必须使用 Ritz basis | 定义 `ΨC/HΨC/SΨC` 的 tile、accumulator、HBM traffic 和 correctness |
| density 输入 | debug path 使用 `ψ(r)` 或预计算数据，final core 从 occupied Ritz vectors 生成 `ψ_occ_r` | 顶层接口保留 `psi_r_ref_or_density_input` 作为 reference；报告标注是否覆盖 density-from-Ritz IFFT |
| augmentation / newd | debug path 不覆盖，final_plus_newd 固定 demo 覆盖 | 明确 augmentation 表、索引、累加顺序和 total charge error |
| cross-k reduction barrier | ρ_k 完成后才能得到 ρ_out | scheduler 必须记录 k 点完成状态和 reduction 触发条件 |
| `cdiaghg` / update 时序 | debug path 使用 oracle/callback + residual summary，final core 使用 FPGA dense solver + Ritz rotation + full update | 明确 oracle、host callback、仿真期 reference、FPGA dense solver、Ritz rotation 和 update FSM 的切换条件 |
| Davidson state commit | `trial_append` 后下一轮读取哪版 subspace | 定义 `psi_subspace_inout`、state commit、active/converged mask 和 `num_trial_next` |
| backpressure | 多 engine dataflow 可能因 FIFO / buffer 深度不足停顿 | C-synth / cosim 报告中记录 II、stall 和 FIFO 深度 |
| deterministic reduction | FPGA 归约顺序和 CPU/GPU 不同 | 报告中记录归约树结构、accumulator precision 和 tolerance |

## 11. 验证计划

### 11.1 Correctness

必须先做 correctness，再谈性能。

| 检查项 | 对比对象 |
|---|---|
| `Tψ` | Python/NumPy 或 QE reference |
| projector `p_l` | QE / CPU reference |
| `V_NLψ` | QE / CPU reference |
| `Hψ` | QE extracted reference |
| `H_ij/S_ij` | CPU complex dot-product reference |
| Ritz rotation `ΨC/HΨC/SΨC` | CPU BLAS / NumPy reference |
| Ritz residual vector / norm | QE / CPU reference |
| Davidson state commit | CPU state-machine reference |
| density from occupied Ritz `ρ_k/ρ_out` | CPU reference |
| fixed-demo `newd/addusdens` | QE / CPU extracted reference |
| `cdiaghg_oracle / FPGA dense solver` | CPU LAPACK / GPU cuSOLVER / QE extracted reference |

误差记录：

```text
max_abs_error
max_relative_error
L2_relative_error
per-k / per-band error
```

注意：复数归约顺序会导致浮点差异，必须区分数值误差和实现错误。

模块级误差指标建议：

| 模块 | 推荐误差指标 |
|---|---|
| `Tψ` | max abs, L2 relative |
| projector `p_l` | per-projector max relative, L2 relative |
| `V_NLψ` | per-band L2 relative |
| `Hψ` | per-k / per-band L2 relative |
| `H_ij/S_ij` | matrix Frobenius relative, Hermitian error |
| Ritz rotation | per-band L2 relative for `ψ_ritz/Hψ_ritz/Sψ_ritz` |
| Ritz residual | vector L2 relative, norm relative error, convergence mask match |
| density from Ritz | total charge error, grid L2 relative, max abs |
| fixed-demo newd | `rho_aug` grid L2 relative, `rho_total` total charge error, deterministic merge check |
| cross-k reduction | deterministic CPU reduction and tolerance-aware reduction |

必须记录 reduction order 和 accumulator precision。

### 11.2 性能测量

第一版性能只测 core/subgraph，不声明 full-QE speedup。

| 测量对象 | 说明 |
|---|---|
| HLS C-sim | 功能正确性 |
| HLS C-synth latency estimate | 初步 pipeline / loop latency |
| HLS cosim / RTL sim | 若工具可用，验证接口和周期行为 |
| CPU reference time | baseline 之一 |
| GPU subgraph baseline | 用 CUDA/cuBLAS/cuFFT 或 QE/GPU extraction 对比 |

测量分两类：

```text
compute-only:
  不计 host/PCIe，只看 core 数据通路

data-resident:
  假设 ψ/β/D/V_eff 已在 HBM，计 HBM 访问与 kernel 流水
```

GPU baseline 必须拆成以下口径：

| baseline | 是否计 PCIe / host | 是否含 FFT / vloc | 目的 |
|---|---|---|---|
| CPU NumPy / LAPACK reference | 不计 | 可选 | correctness 和慢速基线 |
| GPU debug subgraph no-FFT | 不计 | 不含 | 只用于 debug_no_fft 对照，不作为最终结论 |
| GPU final subgraph with FFT + dense solver + density | 不计 | 含 | 与 final_fixed_case_core 公平比较 |
| QE/GPU time report | 含 QE 原始调度 | 含 | 只做热点定位，不直接作为 speedup baseline |

GPU final baseline 必须允许与 FPGA final core 同等合理的优化条件：

```text
data-resident execution;
k-point batching;
band/subspace batching;
cuFFT / cuBLAS / cuSOLVER or equivalent optimized libraries;
same coverage: FFT/vloc + Sψ + Gram + dense solver + Ritz rotation + update + density-from-Ritz + optional newd.
```

性能报告必须同时给出：

```text
HLS compute-only latency / II
HBM traffic model and effective bandwidth requirement
data-resident estimate
GPU debug no-FFT baseline, if used
GPU final same-coverage subgraph baseline
full-QE speedup exclusion statement
```

第一版不声称：

```text
PCIe included end-to-end speedup
full SCF speedup
full QE speedup
```

### 11.3 推荐 demo case

第一版不要一开始覆盖所有 production motif。final complete-core claim 建议只绑定一个主 case，另一个 case 用作压力测试：

| case | 用途 |
|---|---|
| `tin_hfo2_interface_scf` | balanced/interface 型，Hψ、overlap、update、density/newd 都明显，作为 final_fixed_case_core_plus_newd 主 demo case |
| `strained_sige_ge_channel_scf` | k 点数 10、states 较小，用作 k-point batch / lightweight 并发 stress test，不与主 case 共享完整性 claim |

`si_sio2_interface_scf` 未收敛，适合 workload 形态观察，不建议作为最终 correctness demo。`hfo2_oxygen_vacancy_scf` 可作为第二阶段 states-heavy case。

## 12. 实施顺序

### Step 1：确定输入 case 与 reference

产物：

- 固定 `tin_hfo2_interface_scf` 和 `strained_sige_ge_channel_scf` 作为优先 demo case；
- 提取或生成 `ψ, β, D, V_locψ, weights, occupations`；
- 提取或生成 `V_loc(r)`、FFT grid shape、`g_to_fft_map`、`fft_to_g_map`；
- 生成 `ψ(r)` 或 density 路径 reference 输入；
- 提取或生成固定 demo 的 `augmentation_params` / `addusdens` / `newd` reference；
- 明确 `spsi_mode`、`vloc_mode`、`cdiaghg_mode`；
- 定义 `cdiaghg_oracle` 的 CPU/GPU/QE reference 实现；
- 选择 final core FPGA dense eigensolver 的固定 `nsub`、算法候选和 precision；
- Python/NumPy reference；
- 明确 shape 和 layout；
- 明确 HBM bank / AXI port 草案；
- correctness tolerance 草案。

编码前必须确定 fixed-size 参数：

| 参数 | 必须确定 |
|---|---|
| 主 demo case | 建议 `tin_hfo2_interface_scf` 作为 complete core claim |
| `N_k_final` | 从提取数据确定 |
| `N_occ / N_band_tile` | 明确 occupied bands 和 tile |
| `N_trial / N_sub` | 明确 trial/subspace 关系 |
| `N_G` | compact G-vector 数 |
| FFT grid | `Nx × Ny × Nz` |
| `N_proj` | projector 数及 block offset |
| `nsub_final` | `16` / `32` / target case exact value |
| precision | fp64 functional first；mixed precision 只作附加探索 |
| `Sψ mode` | final 至少 mode 1，目标 mode 2 |
| `cdiaghg algorithm` | Cholesky + fixed-size Jacobi/QR 或其他选定路线 |
| `newd mode` | 若主 case 是 interface，建议 `final_fixed_case_core_plus_newd` |

### Step 2：bring-up Hψ / projector core

产物：

- HLS kinetic pipeline；
- HLS projector reduction；
- HLS nonlocal writeback；
- HLS Hψ sum；
- `debug_no_fft` 只作为调试模式；
- C-sim correctness。

### Step 3：bring-up overlap / Gram + oracle trial-basis residual

产物：

- HLS `H_ij/S_ij` Gram 构造；
- Hermitian error report；
- `cdiaghg_oracle` callback 对接；
- trial-basis residual summary, debug only；
- per-k/per-band correctness；
- 初步 latency estimate。

### Step 4：实现固定规模 FPGA cdiaghg dense solver

产物：

- 固定 `nsub` 的 generalized Hermitian eigensolver block；
- `epsilon/C` 输出；
- `||H C - S C epsilon||` 报告；
- `C^H S C ≈ I` 报告；
- 与 CPU LAPACK / GPU cuSOLVER / QE reference 的 eigenvalue 对比；
- resource / latency / II 报告。

### Step 5：实现 density bring-up + final density-from-Ritz path

产物：

- debug `ρ_k` partial density with external `ψ(r)`；
- `ρ_out=Σ_kρ_k`；
- 多 k 点 batch 数据流；
- k 点队列 / scheduler block；
- final core 从 `psi_occ_g` / occupied Ritz vectors 生成 `ψ_occ_r` 后计算 density；
- final_plus_newd 固定 demo augmentation / `addusdens` / `newd` contribution。

### Step 6：组装 final fixed-case compute core

产物：

- `Sψ` 至少达到 mode 1，目标 mode 2；若仍为 mode 0，则不能声明 final_fixed_case_core；
- 接入可综合 FFT 实现，真实计算 demo-size `vloc_psi`；
- 记录 FFT provider、license / 复用约束、资源和吞吐；
- 给出 FFT normalization、scatter/gather correctness 和 with-FFT latency；
- 使用 FPGA dense solver 输出驱动 residual/update；
- 串接 Hψ/Sψ/Gram/FPGA `cdiaghg`/Ritz rotation/Ritz residual/full update 内循环；
- update path 覆盖 Ritz rotation、precondition、orthogonalization、trial append、state commit 和 convergence mask；
- density path 消费 `psi_occ_g` / occupied Ritz vectors，不直接消费 raw trial input；
- density path 覆盖 fixed-demo augmentation / `addusdens` / `newd`；
- persistent Davidson state buffer 和 `num_trial_next` 更新规则明确；
- final_fixed_case_core 路径不依赖 `debug_no_fft`、`debug_oracle_cdiaghg` 或 `debug_external_psi_r`；
- HBM traffic model 与 bank / pseudo-channel assignment；
- data-resident estimate。

### Step 7：运行 HLS synthesis / cosim

产物：

- C-synth 报告；
- 若工具可用，cosim 或 RTL sim；
- 记录 latency / initiation / bottleneck。

### Step 8：进行 GPU/CPU subgraph 对比与报告整理

产物：

- CPU reference timing；
- GPU debug no-FFT baseline, if used；
- GPU final same-coverage subgraph baseline；
- HLS estimate / sim timing；
- correctness + performance report；
- 下一阶段是否扩展 FFT / cdiaghg / board shell 的决策依据。

## 13. 主要风险

| 风险 | 影响 | 缓解 |
|---|---|---|
| QE 数据提取困难 | reference 不稳定 | 先用小固定 case + Python generator，再接 QE extracted data |
| FFT/vloc 接入复杂 | `vloc_psi` 是 Hψ 最大子项，若仍用 reference 会削弱代表性 | final core 必须接入可综合 FFT 实现，真实计算固定 demo case 的 `vloc_psi` |
| FFT layout / normalization 不一致 | Hψ correctness 可能系统性偏差 | 明确 grid shape、scatter/gather map、FFT normalization，并与 CPU/QE reference 对比 |
| FPGA `cdiaghg` dense solver 复杂 | 若只停留在 oracle，则不能代表完整 Davidson solver | oracle 只用于 bring-up；final core 必须实现固定规模 dense solver |
| residual/update 只停在 summary | 不能代表完整 Davidson trial update | summary 只用于 bring-up；final core 必须实现 precondition、orthogonalization、trial append 和 convergence control |
| residual 语义停在 trial basis | 会混淆 trial residual 和 Ritz eigenvector residual | final core 必须先做 `ΨC/HΨC/SΨC` Ritz rotation，再计算 Ritz residual |
| density 只覆盖 raw `ψ` 的 `sum_band:loo` | 不能代表 band-solve 后 charge density update | partial density 只作 bring-up；final core density 必须来自 occupied Ritz vectors；final_plus_newd 加 FPGA IFFT 和 fixed-demo augmentation / `addusdens/newd` |
| `Sψ` 长期只用 reference input | 只能验证 Gram，不能覆盖 Sψ 路径 | final core 至少做到 mode 1，目标 mode 2 |
| Davidson state 所有权不清 | trial append 后下一轮 Gram/Hψ 不知道读哪版数据 | 定义 persistent subspace buffer、state commit、active/converged mask 和 `num_trial_next` |
| projector layout 复杂 | HLS 数据通路不稳定 | 第一版固定 layout，后续做 layout adapter |
| HBM / AXI 规划不足 | II、burst 和多 lane 并发无法达到预期 | 编码前确定 bank/layout、traffic model、pseudo-channel assignment 和 conflict strategy |
| 浮点归约误差 | correctness 判断复杂 | 使用多级 tolerance 和误差报告 |
| GPU baseline 过强 | FPGA compute-only 不占优 | 明确比较 data-resident / sync-reduction 场景 |
| HLS 估计不等于板卡性能 | 不能做最终 speedup claim | 只作为第一阶段趋势和设计筛选证据 |

## 14. 第一版完成标准

第一版完成标准不是 smoke path 通过，而是 fixed-case complete compute core 通过。必须满足：

```text
1. 固定 demo case 数据提取完成：
   psi_trial/subspace, β(G), D, V_loc(r), Sψ parameters,
   occupations, weights, FFT maps, augmentation params,
   Davidson state reference。

2. FPGA Hψ 完整 fixed-case path 通过：
   kinetic + projector + nonlocal + FFT/vloc + Hψ sum。

3. FPGA Sψ 至少达到 mode 1：
   不允许最终报告仅使用 spsi_mode=0 声明代表性；
   目标为 mode 2，即 QE-extracted Sψ operator / parameters。

4. FPGA Gram / overlap 通过：
   H_ij/S_ij 与 CPU/QE reference 对齐；
   性能报告必须标注 full matrix compute 或 Hermitian half matrix compute。

5. FPGA fixed-size cdiaghg 通过：
   输出 ε/C；
   报告 ||H C - S C ε|| 和 C^H S C ≈ I；
   oracle 只作为 correctness reference，不作为最终性能路径。

6. FPGA Ritz rotation + residual / update path 通过：
   Ψ_Ritz = Ψ_sub C；
   HΨ_Ritz = HΨ_sub C；
   SΨ_Ritz = SΨ_sub C；
   residual r_n = HΨ_Ritz,n - ε_n SΨ_Ritz,n；
   residual vector、norm、convergence mask、
   precondition、S-inner-product orthogonalization、
   trial/subspace append、state commit 至少覆盖 fixed-size demo。

7. FPGA density path 通过：
   density 消费 selected occupied Ritz wavefunctions；
   FPGA IFFT 生成 ψ_occ_r，完成 ρ_k 和 ρ_out；
   除非 fixed test 明确输入已是 converged occupied states，
   不允许用 raw trial input 直接声明 final density correctness。

8. 若主 case 是 interface / balanced case：
   fixed-demo augmentation / newd 必须进入 ρ_total，
   并报告 total charge error。

9. Oracle/reference 只用于 correctness comparison，
   不作为最终性能路径的一部分。

10. 性能对比必须使用同等覆盖范围：
    FPGA final_fixed_case_core
    vs
    GPU subgraph with FFT + dense solver + density path。

11. 有 C-sim / C-synth 或等价 HLS 报告；
    若工具可用，有 cosim / RTL sim；
    报告 latency、II、resource、HBM traffic、bank assignment 和 bottleneck。

12. 明确说明：
    哪些结论已验证；
    哪些只适用于 fixed case；
    哪些仍不等价于生产级 QE 通用实现。

13. fixed-case compute completeness 评价门槛：
    Hψ with FFT/vloc、Sψ mode >= 1、Gram、fixed-size cdiaghg、
    Ritz rotation、Ritz residual/update、density-from-Ritz IFFT + reduction
    均应达到 A- 或更高；
    final_fixed_case_core_plus_newd 若用于 interface case claim，
    fixed-demo augmentation/newd 也应达到 A- 或更高。
```

debug modes 的通过条件可以作为实现里程碑，但不能作为最终 V1 完成条件。

## 15. v1.0-final 实现基线

`v1.0-rc` 可以作为设计手册主体提交审核。`v1.0-final` 进入核心编码前，需要在本节补齐可执行的实现基线。

### 15.1 V1 Baseline Configuration

| 项 | v1.0-final 需要明确 |
|---|---|
| 主 demo case | `tin_hfo2_interface_scf` 或其他单一 complete-core claim case |
| secondary case | `strained_sige_ge_channel_scf` 仅作 k-point batch stress test，除非完整跑通同等路径 |
| `N_k_final` | 从 extracted data 写入具体数值 |
| `N_occ / N_band_tile` | 写明 occupied band 数和 tile 大小 |
| `N_trial / N_sub / max_subspace` | 写明 Davidson state 容量和本轮初始值 |
| `N_G / N_grid` | compact G-vector 数与 FFT grid 点数 |
| `N_proj` | projector 总数、atom/projector block offset |
| `nsub_final` | `16` / `32` / target case exact value |
| precision | fp64 functional baseline；mixed precision 只作为附加实验 |
| `Sψ mode` | final 至少 mode 1，目标 mode 2 |
| density mode | density-from-occupied-Ritz |
| newd mode | 主 case 为 interface 时采用 `final_fixed_case_core_plus_newd` |
| HBM plan | bank / pseudo-channel assignment、AXI master count、burst length |

### 15.2 FFT Implementation Choice

`v1.0-final` 必须确定一个 FFT 实现选型，并给出以下条目：

| 项 | 内容 |
|---|---|
| FFT provider | Vitis DSP SSR FFT / vendor FFT IP / existing project FFT / in-house HLS FFT 中选一个 |
| transform type | complex-to-complex |
| 3D decomposition | `1D FFT × 3 + transpose` 或 `2D FFT + 1D FFT` |
| grid shape | `Nx × Ny × Nz` |
| stream width | complex lanes / AXI width |
| normalization | forward / inverse scale，与 QE / NumPy reference 对齐 |
| scatter/gather | `g_to_fft_map / fft_to_g_map` padding、missing-G、duplicate handling |
| transpose storage | BRAM/URAM ping-pong 或 HBM spill |
| batch granularity | per band / band tile / k tile |
| pass criteria | `V_locψ(G)` per-band L2 relative error |

### 15.3 cdiaghg Solver Route

`v1.0-final` 的默认 solver route：

```text
1. Check S Hermitian positive-definite.
2. Cholesky: S = L L^H.
3. Transform H C = S C epsilon into A y = epsilon y.
4. Solve A y = epsilon y with fixed-size Hermitian Jacobi / QR-style block.
5. Back-transform C = L^{-H} y.
6. Validate ||H C - S C epsilon|| and C^H S C ≈ I.
```

需要明确 `nsub_final`、precision、matrix storage、solver concurrency、failure behavior 和 reference checker。

### 15.4 Descriptor Fields

`descriptor_t` 至少包含：

```text
version
mode
num_k
num_bands
num_occ
num_trial
num_subspace
max_subspace
num_g
num_projectors
num_grid
max_davidson_iter
residual_threshold
precision_mode
complex_layout
spsi_mode
vloc_mode
cdiaghg_mode
density_mode
newd_mode
fft_provider_id
fft_normalization_mode
fft_grid_x / fft_grid_y / fft_grid_z
g_to_fft_map descriptor
fft_to_g_map descriptor
hbm_bank_plan_id
solver_algorithm_id
solver_precision_mode
state_layout_id
k_tile / band_tile / subspace_tile / proj_tile / g_tile / grid_tile
ritz_tile / occ_tile
layout strides / alignment
```

### 15.5 augmentation / newd Interface

`augmentation_t` 建议拆成以下逻辑表：

| 表 | 内容 |
|---|---|
| `atom_table` | atom id、species id、atom offset、local grid box |
| `projector_table` | projector id、atom id、channel id、projector offset |
| `qij_table` | `q_ij(r)` / augmentation coefficient block |
| `grid_index_table` | augmentation contribution 到 FFT / rho grid 的 index |
| `becsum_table` | becsum 或 projector density contribution |
| `contrib_stream_desc` | contribution stream 起止、排序方式、tile id |
| `merge_desc` | private accumulation buffer、merge order、deterministic reduction mode |

newd engine 输出：

```text
rho_aug[r]
rho_total[r] = rho_out[r] + rho_aug[r]
total_charge
conflict_report / deterministic_merge_report
```

### 15.6 Sign-off Checklist

`v1.0-final` 进入核心编码前必须完成：

```text
[ ] 主 demo case 和 secondary stress case 已明确。
[ ] FFT implementation choice 已确定，grid / normalization / transpose / maps 已写清。
[ ] cdiaghg solver route 已确定，nsub / precision / failure behavior 已写清。
[ ] descriptor_t 字段和 layout descriptor 已补齐。
[ ] Davidson persistent state ownership 和 state commit 规则已写清。
[ ] Ritz rotation correctness reference 已准备。
[ ] density-from-occupied-Ritz reference 已准备。
[ ] augmentation/newd interface、conflict strategy 和 total charge check 已写清。
[ ] HBM bank plan、traffic formula、AXI master count 和 burst length 已写清。
[ ] GPU final baseline 覆盖范围与 FPGA final core 一致。
[ ] 每个 debug path 都标明不进入 final performance claim。
```

## 16. 后续阶段

第二阶段候选：

```text
扩展 FFT / vloc_psi 到更多 grid、layout 和生产 case
扩展 Sψ 到更多 QE-extracted operator / pseudopotential 分支
扩展固定规模 cdiaghg dense block 的尺寸、精度和算法稳定性
扩展 fixed-size Davidson update 到更多 restart / locking / convergence 分支
扩展 fixed-demo newd / addusdens 到生产级通用 augmentation 路径
映射 HBM bank
接平台 PCIe / XRT / XDMA shell
```

第三阶段候选：

```text
接入完整 SCF accounting
full-SCF 子路径回放
端到端 GPU/FPGA 公平对比
Vivado / board-level evidence
```

## 17. 推荐审核问题

导师审核时建议重点看：

```text
1. 这个 fixed-case complete core 是否覆盖了足够大的 workload1 热点？
2. 固定 case / fixed grid / fixed nsub / fixed augmentation table 的通用性取舍是否合理？
3. 多 k 点流水是否是 FPGA 相对 GPU 的合理切入点？
4. correctness reference 是否可获得？
5. GPU baseline 应该如何定义才公平？
6. 8-12 周范围是否足够产出可信结论？
7. debug modes 和 final mode 的边界是否在报告中被严格区分？
8. `vloc_psi` 是否在 final core 中真实计算，`Sψ` 是否至少达到 mode 1？
9. `cdiaghg` 是否已经从 oracle 推进到固定规模 FPGA dense solver？如果没有，是否只声明 debug dataflow？
10. residual/update 是否仍停在 summary？final core 是否达到 fixed-size update path？
11. density 是否只覆盖 `sum_band:loo`？若声明完整 density update，是否达到 fixed-demo augmentation / newd path？
```

