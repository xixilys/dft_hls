# 负载 1：QE ground-state SCF 计算图到组合式 FPGA 架构映射

## 1. 结论先行

`workload 1` 不能用一个单一 FPGA 计算结构覆盖。根据已画出的 QE 计算流图和本地 GPU QE 计时，完整架构应采用：

```text
系统级：PCIe FPGA + HBM + Batch Kernel
内部：Memory-centric Dataflow + 多类专用计算引擎
```

内部不是一个大 kernel，而是一组围绕 SCF 数据流组织的子结构：

```text
SCF / k 点 / band 调度 FSM
  → Hψ 作用引擎
      → FFT / 局域势流式管线
      → 动能 spectral SIMD 管线
      → 非局域 projector 归约与回写引擎
  → overlap / Gram 矩阵归约引擎
  → cdiaghg 子空间稠密线性代数引擎
  → Ritz 向量 / 残差更新向量引擎
  → sum_band 电荷密度归约引擎
  → newd / augmentation gather-scatter 归约引擎
  → v_of_rho 势更新引擎
  → mix_rho 轻量向量混合与收敛归约
```

这是一种“组合式 FPGA 架构”，对应 `docs/fpga_arch.md` 中的多种常见结构：`Batch Kernel`、`HBM + 多 PE + Memory Banking`、`Memory-centric`、`Dataflow`、`Pipeline`、`SIMD / Vector-like`、`Tiled`、`Systolic Array`、`Reduction Tree`、`Gather / Scatter` 和 `FSM`。

本文只做架构映射分析。它不是 RTL/HLS 已闭环证据，也不是已经验证的加速声明。

## 2. 证据来源

本分析依赖以下本地材料：

| 材料 | 路径 |
|---|---|
| FPGA 架构分类参考 | `docs/fpga_arch.md` |
| workload 1 骨架计算图 | `docs/architecture/qe_compute_graphs/workload_1_ground_state_band_overview_readable.dot` |
| workload 1 `c_bands` 展开图 | `docs/architecture/qe_compute_graphs/workload_1_c_bands_expanded.dot` |
| TiN / HfO2 代表性热点 | `docs/architecture/qe_compute_graphs/workload_1_ic_representative_hotspot_analysis.md` |
| 生产 IC motif 热点 | `docs/architecture/qe_compute_graphs/workload_1_ic_production_motif_hotspot_analysis.md` |
| 生产 motif 汇总 JSON | `runs/qe_ic_workload1_production_motifs_repeats_20260610T085729Z/production_motif_hotspot_summary.json` |

QE 计时树的共同结构为：

```text
electrons
  ├─ c_bands
  │   ├─ init_us_2
  │   └─ cegterg / *egterg
  │       ├─ h_psi
  │       │   ├─ vloc_psi
  │       │   ├─ add_vuspsi
  │       │   └─ h_psi:calbec
  │       ├─ cdiaghg
  │       ├─ cegterg:over
  │       ├─ s_psi
  │       ├─ cegterg:upda
  │       └─ cegterg:last
  ├─ sum_band
  ├─ newd
  ├─ v_of_rho
  └─ mix_rho
```

注意：`c_bands` 包含 `cegterg`，`cegterg` 包含 `h_psi / cdiaghg / overlap / s_psi / update`。这些父子计时项不能互相加总。

## 3. 为什么不能只选一种 FPGA 结构

`workload 1` 的主计算路径同时包含以下数据依赖模式：

| 计算图区域 | 数学形式 | 数据依赖模式 | 单一结构是否足够 |
|---|---|---|---|
| 动能项 | `(Tψ)_G = 1/2 |k+G|^2 ψ_G` | one-to-one / vector map | 适合 SIMD 或循环流水线 |
| 局域势 | `V_loc ψ`，通常伴随 G/r 空间变换 | transform + pointwise map | 需要 FFT/transpose + 流式管线 |
| 非局域投影 | `p_l = <β_l | ψ>` | many-to-one reduction | 需要多 PE + reduction tree |
| 非局域回写 | `V_NLψ = Σ_l D_l β_l p_l` | one-to-many + reduction | 需要 projector 回写和累加 |
| overlap | `H_ij=<ψ_i|H|ψ_j>`, `S_ij=<ψ_i|S|ψ_j>` | many-to-many / Gram | 需要 tiled dense reduction |
| cdiaghg | `H C = S C ε` | 小/中型稠密线性代数 | 需要 tiled dense block / systolic-like block |
| sum_band | `ρ(r)=Σ_{k,n} w_k occ_{n,k}|ψ_{n,k}(r)|^2` | many-to-one density reduction | 需要 density accumulator |
| newd / augmentation | projector 相关密度修正 | gather/scatter + reduction | 需要不规则访问与累加 |
| v_of_rho | `ρ → V_H + V_xc` | FFT + scalar map | 需要 FFT/map 共享结构 |
| mix_rho | `ρ_mix = Mix(ρ_t,ρ_out)` | vector map + norm reduction | 轻量 vector + reduction |

因此，合理的 FPGA 计算结构必须是组合式，而不是“一个 systolic array”或“一个 streaming pipeline”。

## 4. 推荐的完整组合式架构

### 4.1 系统级架构

推荐以 `PCIe FPGA + HBM + Batch Kernel` 作为 workload 1 的基线系统形态：

```text
Host / QE 控制侧
  → 批量提交 SCF 当前轮所需 ψ、V_eff、β、D、occupations、k 点描述
  → FPGA HBM 中保存大数组和中间波函数
  → FPGA 多引擎执行 c_bands / sum_band / newd / v_of_rho / mix_rho 对应计算流
  → 返回 ε_n,k、ψ'_n,k、ρ_out、ρ_mix、收敛相关标量
```

选择原因只来自计算流图特征：

- `ψ(G)`、`Hψ`、`Sψ`、`ρ(r/G)`、projector 系数和 FFT 网格都是大数组；
- k 点、band、Davidson trial 向量和 SCF 轮次天然形成 batch；
- `sum_band`、`overlap`、`newd` 都有大规模归约；
- `vloc_psi` 和 `v_of_rho` 反复使用 FFT / transform-like 路径；
- 不同 motif 需要调整的是内部引擎配比，而不是替换整个系统形态。

`Cache-Coherent FPGA` 可作为细粒度耦合的备选系统形态，但 workload 1 的主要计算阶段更像批量数值计算，基线先采用 batch + HBM 更直接。

### 4.2 FPGA 内部数据流

```text
输入：ρ_t, V_eff, ψ_t(G), β_l(k+G), D_lm, k_i, weights, occupations

SCF 控制 / k 点调度
  → c_bands / cegterg Davidson 循环
      → Hψ 作用引擎
      → Sψ / overlap 构造
      → cdiaghg 子空间求解
      → Ritz 向量和残差更新
  → sum_band 密度归约
  → newd / augmentation
  → v_of_rho
  → mix_rho

输出：ε_n,k, ψ'_n,k(G), ρ_out, ρ_mix, residual / convergence scalar
```

### 4.3 子结构清单

| FPGA 子结构 | 对应计算图节点 | 对应 QE 计时项 | 适用 FPGA 架构类型 | 主要输入 | 主要输出 |
|---|---|---|---|---|---|
| SCF / k 点 / band 调度控制器 | `L_SCF`, `L_CBANDS`, `L_DAVIDSON` | `electrons`, `c_bands`, `cegterg` 外层循环 | FSM + Batch Kernel | SCF 状态、k 点、band/trial 描述 | 子任务序列、收敛状态 |
| 波函数 HBM 数据通道 | `RD_PSI`, `WR_PSI`, 中间 `ψ_trial/Hψ/Sψ` | 多项共享 | Memory-centric + HBM banking | `ψ(G)`, `Hψ`, `Sψ` | 对各引擎供数与回写 |
| 动能 spectral SIMD 管线 | `C_KINETIC` | `h_psi` 内部 | SIMD / Vector-like + Loop Pipeline | `ψ_G`, `|k+G|^2` | `(Tψ)_G` |
| FFT / 局域势数据流引擎 | `R_LOCAL`, `V_locψ` | `vloc_psi`, `fftw/fft` | Streaming + Pipeline + Dataflow | `ψ(G)`, `V_loc(r)` | `V_locψ` |
| 非局域 projector 引擎 | `R_PROJECT`, `R_NONLOCAL`, `init_us_2` | `h_psi:calbec`, `add_vuspsi`, `init_us_2` | Multi-PE + Reduction Tree + Gather/Scatter | `β_l(k+G)`, `ψ(G)`, `D_lm` | `p_l`, `V_NLψ` |
| Hψ 合成向量引擎 | `C_HPSI`, `T_HPSI` | `h_psi` | SIMD + Loop Pipeline | `Tψ`, `V_locψ`, `V_NLψ` | `Hψ` |
| Sψ / overlap 作用引擎 | `C_SPSI` | `s_psi` | Multi-PE + Reduction Tree | `ψ`, projector/overlap 参数 | `Sψ` |
| Gram / overlap 矩阵构造引擎 | `R_OVERLAP` | `cegterg:over` | Tiled + Reduction Tree + systolic-like MAC array | `ψ_i`, `Hψ_j`, `Sψ_j` | `H_ij`, `S_ij` |
| 子空间稠密线性代数引擎 | `R_CDIAGHG` | `cdiaghg` | Tiled + Systolic Array + FSM | `H_ij`, `S_ij` | `ε`, `C` |
| Ritz / residual 更新引擎 | `C_UPDATE`, `C_GPSI`, `C_LAST` | `cegterg:upda`, `g_psi`, `cegterg:last` | SIMD + Loop Pipeline + Reduction | `Hψ`, `Sψ`, `ε`, `C` | 新 trial、残差、收敛波函数 |
| 电荷密度归约引擎 | `R_SUM_BAND` | `sum_band`, `sum_band:loo` | Multi-PE + Reduction Tree + Memory-centric | `ψ'_n,k(r)`, `w_k`, `occ_n,k` | `ρ_out(r)` |
| augmentation / newd 引擎 | `C_NEWD`, `addusdens` | `newd`, `addusdens`, `sum_band:bec` | Gather/Scatter + Reduction Tree + Table-driven coefficients | projector 密度贡献、augmentation 表 | augmentation density |
| 势更新引擎 | `C_V_OF_RHO` | `v_of_rho`, `v_h`, `v_xc` | FFT Pipeline + scalar map pipeline + LUT/table-driven | `ρ(r/G)` | `V_H`, `V_xc`, `V_eff` |
| 电荷混合与收敛引擎 | `C_MIX_RHO` | `mix_rho` | SIMD + Reduction Tree + FSM | `ρ_t`, `ρ_out`, 历史残差 | `ρ_mix`, residual norm |

## 5. 计算热点对架构配比的含义

生产 IC motif 缩小实测中，`c_bands` 均为 `electrons` 下最大同级阶段：

| case | `electrons` | `c_bands/electrons` | `cegterg/c_bands` | 主要二级热点 |
|---|---:|---:|---:|---|
| `si_sio2_interface_scf` | `97.567 s` | `76.7%` | `96.2%` | `h_psi`, `cegterg:over`, `sum_band`, `newd` |
| `si_hfo2_interface_scf` | `63.803 s` | `78.6%` | `95.8%` | `h_psi`, `cegterg:over`, `sum_band`, `newd` |
| `hfo2_oxygen_vacancy_scf` | `23.400 s` | `86.5%` | `96.1%` | `h_psi`, `cegterg:over`, `cdiaghg` |
| `tin_hfo2_interface_scf` | `99.967 s` | `81.4%` | `96.6%` | `h_psi`, `cegterg:over`, `sum_band`, `newd`, `update/last` |
| `strained_sige_ge_channel_scf` | `13.277 s` | `70.4%` | `93.1%` | `h_psi`, `sum_band`, k 点批量 |

这说明基线架构必须优先覆盖 `c_bands → cegterg`，但不能只做 `h_psi`。在界面和缺陷 motif 中，`cegterg:over`、`s_psi`、`cdiaghg`、`sum_band` 和 `newd` 都已经足够大，需要作为独立结构出现在完整架构中。

## 6. 不同负载 motif 的结构差异

### 6.1 `Si / SiO2` 界面超胞

计时特征：

- `electrons = 97.567 s`
- `c_bands = 74.837 s`
- `h_psi = 25.277 s`
- `cegterg:over = 16.467 s`
- `sum_band = 12.160 s`
- `newd = 6.433 s`
- 3 次均跑满 60 个 SCF 迭代未收敛，因此只作为负载形态样本。

架构配比：

| 结构 | 需要更强的原因 |
|---|---|
| SCF / batch 调度 FSM | SCF 轮数被放大，整条 `electrons` 链路重复执行 |
| FFT / 局域势数据流引擎 | `h_psi` 中 `vloc_psi` 仍是最大子路径 |
| Gram / overlap 引擎 | `cegterg:over` 已接近 `sum_band` 量级 |
| density accumulator | `sum_band` 是稳定第二层热点 |
| augmentation / newd 引擎 | `newd` 和 `addusdens` 明显，界面体系需要保留这条专用路径 |

不应只配置 `Hψ` 单引擎；否则 `overlap/sum_band/newd` 会成为计算图中未覆盖的主路径。

### 6.2 `Si / HfO2` high-k 界面

计时特征：

- `electrons = 63.803 s`
- `c_bands = 50.177 s`
- `h_psi = 19.733 s`
- `vloc_psi = 13.517 s`
- `cegterg:over = 10.797 s`
- `sum_band = 7.960 s`
- `newd = 3.737 s`

架构配比：

| 结构 | 需要更强的原因 |
|---|---|
| FFT / 局域势数据流引擎 | `vloc_psi/h_psi = 68.5%`，局域势作用是 Hψ 内部主项 |
| projector / 非局域回写引擎 | Hf/O 赝势相关路径使 `add_vuspsi` 稳定可见 |
| Gram / overlap 引擎 | `cegterg:over` 约为 `10.797 s`，不是附属小项 |
| density + augmentation 引擎 | `sum_band` 和 `newd` 都明显高于 bulk 小样本 |

该 motif 更像“局域势 Hψ + overlap + density/newd”均衡型，而不是纯 dense eigensolver 型。

### 6.3 `HfO2` 氧空位缺陷

计时特征：

- `electrons = 23.400 s`
- `c_bands/electrons = 86.5%`
- `cegterg/c_bands = 96.1%`
- `states = 112`
- `h_psi = 6.200 s`
- `cegterg:over = 3.917 s`
- `cdiaghg = 2.523 s`
- `sum_band = 2.327 s`
- `newd = 0.303 s`

架构配比：

| 结构 | 需要更强的原因 |
|---|---|
| Davidson / c_bands 内部调度 | `c_bands/electrons` 是本组最高，计算集中在本征求解 |
| Gram / overlap 引擎 | states 较多，`H_ij/S_ij` 构造压力上升 |
| 子空间稠密线性代数引擎 | `cdiaghg` 比 `newd/v_of_rho/mix_rho` 更重要 |
| density / newd 引擎 | 保留但不应按界面型最大配置 |

该 motif 是“band/eigensolver 集中型”。相对于界面 case，`newd` 和 `sum_band` 的结构权重可以降低，`overlap/cdiaghg` 权重更高。

### 6.4 `TiN / HfO2` 金属栅界面

计时特征：

- `electrons = 99.967 s`
- `c_bands = 81.333 s`
- `cegterg = 78.543 s`
- `h_psi = 26.540 s`
- `cegterg:over = 16.373 s`
- `sum_band = 11.467 s`
- `newd = 5.003 s`
- `update + last = 13.450 s`

架构配比：

| 结构 | 需要更强的原因 |
|---|---|
| Hψ 复合引擎 | `h_psi` 是最大内部子路径之一 |
| Gram / overlap 引擎 | `cegterg:over` 与 `h_psi` 同为核心路径 |
| update / residual 向量引擎 | `update + last` 明显，不应忽略 Ritz 旋转和残差整理 |
| density accumulator | `sum_band` 高，电荷密度归约必须纳入完整架构 |
| augmentation / newd 引擎 | 金属栅界面中 `newd/addusdens` 稳定显著 |

这是本轮收敛样本中最接近“完整组合配置”的 case：Hψ、overlap、update、sum_band、newd 都不能被视作边角计算。

### 6.5 strained `SiGe / Ge` 沟道

计时特征：

- `electrons = 13.277 s`
- `c_bands = 9.353 s`
- `k 点 = 10`
- `states = 32`
- `h_psi = 3.907 s`
- `sum_band = 1.873 s`
- `newd = 0.757 s`

架构配比：

| 结构 | 需要更强的原因 |
|---|---|
| k 点 batch 调度 | k 点数多，但每个 k 的 states 较少，适合增加 k 点并行任务粒度 |
| Hψ 向量/FFT 管线 | `h_psi/cegterg = 44.9%`，相对占比高 |
| 子空间稠密引擎 | states 小，不需要按最大 states case 配置 |
| density/newd 引擎 | 保留通路即可，权重低于界面 case |

该 motif 是“轻量 k 点批量型”。它需要更多独立 k 点任务并发，而不是单个大 subspace 的最大化结构。

## 7. 结构参数按负载变化的总表

| motif 类型 | 主要热点形态 | 更应增强的子结构 | 相对可降低权重的子结构 |
|---|---|---|---|
| Si/SiO2 界面 | SCF 轮数放大 + density/newd 明显 | SCF 调度、Hψ、overlap、sum_band、newd | 无；但未收敛样本不用于最终物理结论 |
| Si/HfO2 界面 | `vloc_psi` 强 + overlap/density/newd 均衡 | FFT/局域势、projector、overlap、density/newd | 单纯 cdiaghg 最大配置 |
| HfO2 氧空位 | `c_bands` 占比最高，states 多 | Davidson、overlap/Gram、cdiaghg | density/newd |
| TiN/HfO2 金属栅界面 | Hψ + overlap + update + density/newd 全部显著 | 完整组合配置，尤其 Hψ、overlap、update、density/newd | 无明显可忽略主结构 |
| strained SiGe/Ge | k 点多、states 小、单任务较轻 | k 点 batch、多 PE 分发、Hψ 管线 | 大型 cdiaghg、重型 augmentation |
| bulk TiN | k 点多，`cdiaghg` 在 `cegterg` 内部高 | cdiaghg、k 点 batch、Hψ | density/newd 中等配置 |
| bulk HfO2 | Hψ 内 `vloc_psi` 显著 | FFT/局域势、Hψ | 过大的 k 点并行配置 |

## 8. 候选架构族

基于上述差异，workload 1 至少应保留三类 FPGA 架构族，而不是一个固定结构：

| 架构族 | 面向负载 | 内部结构重点 |
|---|---|---|
| `W1-A balanced_interface` | `TiN/HfO2`, `Si/HfO2`, `Si/SiO2` | Hψ + overlap + density + newd 均衡，HBM 多 bank，完整 dataflow |
| `W1-B band_solver_heavy` | `HfO2` 氧空位、bulk TiN | Davidson / overlap / cdiaghg 权重更高，density/newd 较轻 |
| `W1-C kpoint_batch_light` | strained `SiGe/Ge` | 多 k 点 batch、多 PE 分发、较小 subspace dense block |

这些架构族仍共享同一个计算图骨架：

```text
electrons → c_bands/cegterg → h_psi/overlap/cdiaghg/update
          → sum_band → newd → v_of_rho → mix_rho
```

差别不是“换算法”，而是改变各子结构的并行粒度、矩阵容量、归约通道数量、FFT/局域势通道数量、projector 通道数量和 density/augmentation 通道数量。

## 9. 已支撑与未支撑结论

已由本地 QE time report 支撑：

- `c_bands` 是 workload 1 中所有 motif 的最大 `electrons` 同级阶段；
- `cegterg` 几乎支配 `c_bands`；
- `h_psi` 是 `cegterg` 内部核心路径，但不是唯一热点；
- `cegterg:over`、`s_psi`、`cdiaghg`、`update/last` 在界面/缺陷 motif 中不能忽略；
- `sum_band` 是稳定第二层同级阶段；
- `newd/addusdens` 在界面类负载中更明显；
- 不同材料 motif 的计算图骨架相同，但热点权重不同。

属于架构假设、后续需要 DSE / HLS / RTL / tool evidence 验证：

- 推荐 `PCIe FPGA + HBM + Batch Kernel` 作为基线系统架构；
- 各子结构之间的具体并行度；
- dense eigensolver block 覆盖 `cdiaghg` 的范围；
- FFT / transpose / local potential 引擎的具体吞吐；
- projector、density 和 augmentation 通道的具体配置；
- 任意 FPGA 加速收益、频率、资源、能耗或端到端速度声明。

