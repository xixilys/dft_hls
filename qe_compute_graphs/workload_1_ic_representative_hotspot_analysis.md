# 负载 1：IC 设计相关代表性 QE/GPU 实测热点分析

## 1. 目标

前一个单原子 Si case 只用于验证流程，不足以代表集成电路设计中实际会遇到的 DFT 负载。本轮选择更贴近 CMOS / HKMG 工艺材料的 ground-state SCF 负载，并在本机 GPU QE 上实测 time report。

本轮实测的两个代表性负载：

| case | IC 相关性 | 物理对象 | QE 负载类型 |
|---|---|---|---|
| `tin_metal_gate_scf` | 金属栅 / 电极材料 | rocksalt TiN 常规胞 | 金属性 ground-state SCF |
| `hfo2_highk_fluorite_scf` | high-k 栅介质 | fluorite HfO2 常规胞 | 绝缘体 ground-state SCF |

它们仍不是完整生产级界面/缺陷超胞，但比单原子 Si 更接近 IC 材料计算中的负载 1 类型。

## 2. 输入与运行证据

| 项目 | 内容 |
|---|---|
| GPU QE 程序 | `/home/xixilys/project/qe_gpu_build/q-e/build_gpu_serial_nvhpc_cuda_no_gomp/bin/pw.x` |
| QE 版本 | `PWSCF v.7.5` |
| GPU | NVIDIA GeForce RTX 3070 |
| TiN 输入 | `docs/architecture/qe_compute_graphs/ic_workload_inputs/tin_metal_gate_scf.in` |
| HfO2 输入 | `docs/architecture/qe_compute_graphs/ic_workload_inputs/hfo2_highk_fluorite_scf.in` |
| 运行目录 | `runs/qe_ic_workload1_representative_20260610T071804Z` |
| 重复次数 | 每个 case 3 次 fresh run |
| 汇总 JSON | `runs/qe_ic_workload1_representative_20260610T071804Z/representative_hotspot_summary.json` |

所有 6 次运行均在 QE stdout 中出现：

```text
GPU acceleration is ACTIVE.  1 visible GPUs per MPI rank
JOB DONE.
```

## 3. 输入规模

| case | 原子数 | 电子数 | Kohn-Sham states | k 点数 | Dense grid G-vectors | FFT 网格 | SCF 迭代 |
|---|---:|---:|---:|---:|---:|---|---:|
| TiN metal gate | 8 | 68 | 41 | 10 | 69,599 | `54 x 54 x 54` | 12 |
| HfO2 high-k | 12 | 96 | 48 | 4 | 156,843 | `72 x 72 x 72` | 10 |

## 4. 顶层时间分解

3 次运行的平均 wall time：

| case | `PWSCF` | `init_run` | `electrons` | `/usr/bin/time real` |
|---|---:|---:|---:|---:|
| TiN metal gate | `9.373 s` | `0.640 s` | `8.560 s` | `9.980 s` |
| HfO2 high-k | `5.290 s` | `0.530 s` | `4.653 s` | `5.577 s` |

结论：这两个 IC 相关 case 中，主时间都在 `electrons`，也就是计算图中的 SCF 电子迭代主体。

## 5. 计时层级解释

QE 的 time report 不是一张扁平热点表。下面这些项存在父子包含关系：

```text
electrons
  ├─ c_bands
  │   ├─ init_us_2
  │   └─ cegterg / *egterg
  │       ├─ cdiaghg
  │       ├─ cegterg:over
  │       ├─ cegterg:upda
  │       ├─ cegterg:last
  │       ├─ h_psi
  │       │   ├─ h_psi:calbec
  │       │   ├─ vloc_psi
  │       │   └─ add_vuspsi
  │       ├─ s_psi
  │       └─ g_psi
  ├─ sum_band
  │   ├─ sum_band:loo
  │   ├─ sum_band:buf
  │   ├─ sum_band:ini
  │   ├─ sum_band:bec
  │   └─ addusdens
  ├─ v_of_rho
  │   ├─ v_h
  │   └─ v_xc
  ├─ newd
  └─ mix_rho
```

说明：

- `c_bands` 是 `electrons` 下的同级阶段之一。
- `cegterg` 是 `c_bands` 内部的 Davidson 迭代求解区间。
- `cdiaghg`、`h_psi`、`s_psi` 等是 `cegterg / *egterg` 内部子项。
- `vloc_psi`、`add_vuspsi`、`h_psi:calbec` 是 `h_psi` 内部子项。
- `sum_band`、`newd`、`v_of_rho`、`mix_rho` 与 `c_bands` 是 `electrons` 下的同级阶段。
- 父子计时项不能相加；下表百分比只是统一除以 `electrons` 后用于定位热点，不表示这些项是互斥同级时间。

## 6. TiN 金属栅 case 热点

TiN 的 `electrons` 平均 `8.560 s WALL`。

`electrons` 下的同级阶段：

| 层级路径 | QE 计时项 | 平均 WALL | 占 `electrons` | 调用次数 | 计算图对应 |
|---|---|---:|---:|---:|---|
| `electrons → c_bands` | `c_bands` | `6.830 s` | `79.8%` | 12 | `L_K → R_DIAG`，每轮 SCF 的 k 点 / band 求解主阶段 |
| `electrons → sum_band` | `sum_band` | `1.157 s` | `13.5%` | 12 | `ρ_out(r)=Σ_{k,n}w_k occ_{n,k}|ψ_{n,k}(r)|²` |
| `electrons → newd` | `newd` | `0.450 s` | `5.3%` | 13 | USPP / augmentation 密度更新 |
| `electrons → mix_rho` | `mix_rho` | `0.087 s` | `1.0%` | 12 | 电荷混合与收敛判断 |
| `electrons → v_of_rho` | `v_of_rho` | `0.083 s` | `1.0%` | 13 | `ρ_t → V_eff`，有效势构造 |

`c_bands` 内部子树：

| 层级路径 | QE 计时项 | 平均 WALL | 占父节点 | 调用次数 | 计算图对应 |
|---|---|---:|---:|---:|---|
| `c_bands → cegterg` | `cegterg` | `6.513 s` | `c_bands` 的 `95.4%` | 120 | Davidson 迭代本征求解，计算图中的 `R_DIAG` 内部 |
| `c_bands → init_us_2` | `init_us_2` | `0.203 s` | `c_bands` 的 `3.0%` | 250 | 为当前 k 点准备非局域投影 `β(k+G)` |

`cegterg / *egterg` 内部子树：

| 层级路径 | QE 计时项 | 平均 WALL | 占父节点 | 调用次数 | 计算图对应 |
|---|---|---:|---:|---:|---|
| `cegterg → cdiaghg` | `cdiaghg` | `2.647 s` | `cegterg` 的 `40.6%` | 544 | 子空间广义本征问题 `H C = S C ε` |
| `cegterg → h_psi` | `h_psi` | `1.753 s` | `cegterg` 的 `26.9%` | 554 | `Hψ = Tψ + V_locψ + V_NLψ` |
| `cegterg → cegterg:over` | `cegterg:over` | `0.640 s` | `cegterg` 的 `9.8%` | 424 | 构造 `H_ij=<ψ_i|H|ψ_j>` 与 `S_ij=<ψ_i|S|ψ_j>` |
| `cegterg → s_psi` | `s_psi` | `0.583 s` | `cegterg` 的 `9.0%` | 554 | 计算 overlap 作用 `Sψ` |
| `cegterg → cegterg:upda` | `cegterg:upda` | `0.470 s` | `cegterg` 的 `7.2%` | 424 | 更新 Ritz 向量与残差 |
| `cegterg → cegterg:last` | `cegterg:last` | `0.257 s` | `cegterg` 的 `3.9%` | 242 | 最后一轮旋转与收敛波函数整理 |
| `cegterg → g_psi` | `g_psi` | `0.030 s` | `cegterg` 的 `0.5%` | 424 | 残差预条件 / 新搜索方向 |

`h_psi` 内部：

| 层级路径 | QE 子项 | 平均 WALL | 占父节点 | 调用次数 | 计算图对应 |
|---|---|---:|---:|---:|---|
| `h_psi → vloc_psi` | `vloc_psi` | `1.100 s` | `h_psi` 的 `62.7%` | 554 | 局域势作用 `V_locψ` |
| `h_psi → add_vuspsi` | `add_vuspsi` | `0.577 s` | `h_psi` 的 `32.9%` | 554 | 非局域势回写 `V_NLψ=Σ_l D_l β_l p_l` |
| `h_psi → h_psi:calbec` | `h_psi:calbec` | `0.050 s` | `h_psi` 的 `2.9%` | 554 | 非局域投影 `p_l=<β_l|ψ>` |

`sum_band` 内部：

| 层级路径 | QE 子项 | 平均 WALL | 占父节点 | 调用次数 | 计算图对应 |
|---|---|---:|---:|---:|---|
| `sum_band → sum_band:loo` | `sum_band:loo` | `0.747 s` | `sum_band` 的 `64.6%` | 12 | 主循环，累加 `w_k occ |ψ(r)|²` |
| `sum_band → addusdens` | `addusdens` | `0.367 s` | `sum_band` 的 `31.7%` | 12 | augmentation 密度项 |
| `sum_band → sum_band:bec` | `sum_band:bec` | `0.233 s` | `sum_band` 的 `20.1%` | 120 | 计算投影相关密度贡献 |
| `sum_band → sum_band:ini` | `sum_band:ini` | `0.093 s` | `sum_band` 的 `8.1%` | 120 | 初始化局部累加缓冲 |
| `sum_band → sum_band:buf` | `sum_band:buf` | `0.040 s` | `sum_band` 的 `3.5%` | 120 | 缓冲区处理 |

注意：`sum_band` 子项也可能有重叠或包含关系，不能简单求和后要求等于父项。

`v_of_rho` 内部：

| 层级路径 | QE 子项 | 平均 WALL | 占父节点 | 调用次数 | 计算图对应 |
|---|---|---:|---:|---:|---|
| `v_of_rho → v_xc` | `v_xc` | `0.067 s` | `v_of_rho` 的 `80.0%` | 13 | 交换相关势 `V_xc[ρ]` |
| `v_of_rho → v_h` | `v_h` | `0.020 s` | `v_of_rho` 的 `24.0%` | 13 | Hartree 势 `V_H(G)=4πρ(G)/|G|²` |

FFT 相关：

| QE 子项 | 平均 WALL | 调用次数 | 说明 |
|---|---:|---:|---|
| `fftw` | `0.833 s` | 2594 | 多次小/工作区 FFT 路径 |
| `fft` | `0.057 s` | 167 | 通用 FFT |

TiN 结论：在 `electrons` 的同级阶段中，最大阶段是 `c_bands`，其次是 `sum_band`。在 `c_bands` 内部，主要时间落在 `cegterg`；在 `cegterg` 内部，`cdiaghg` 和 `h_psi` 是两个主要子区间；在 `h_psi` 内部，`vloc_psi` 和 `add_vuspsi` 是主要子区间。

## 7. HfO2 high-k case 热点

HfO2 的 `electrons` 平均 `4.653 s WALL`。

`electrons` 下的同级阶段：

| 层级路径 | QE 计时项 | 平均 WALL | 占 `electrons` | 调用次数 | 计算图对应 |
|---|---|---:|---:|---:|---|
| `electrons → c_bands` | `c_bands` | `3.703 s` | `79.6%` | 10 | `L_K → R_DIAG`，每轮 SCF 的 k 点 / band 求解主阶段 |
| `electrons → sum_band` | `sum_band` | `0.550 s` | `11.8%` | 10 | 电荷密度归约 |
| `electrons → newd` | `newd` | `0.150 s` | `3.2%` | 11 | augmentation 密度更新 |
| `electrons → v_of_rho` | `v_of_rho` | `0.127 s` | `2.7%` | 11 | `ρ_t → V_eff` |
| `electrons → mix_rho` | `mix_rho` | `0.093 s` | `2.0%` | 10 | 电荷混合与收敛判断 |

`c_bands` 内部子树：

| 层级路径 | QE 计时项 | 平均 WALL | 占父节点 | 调用次数 | 计算图对应 |
|---|---|---:|---:|---:|---|
| `c_bands → cegterg` | `cegterg` | `3.483 s` | `c_bands` 的 `94.1%` | 40 | Davidson 迭代本征求解，计算图中的 `R_DIAG` 内部 |
| `c_bands → init_us_2` | `init_us_2` | `0.103 s` | `c_bands` 的 `2.8%` | 84 | 为当前 k 点准备非局域投影 `β(k+G)` |

`cegterg / *egterg` 内部子树：

| 层级路径 | QE 计时项 | 平均 WALL | 占父节点 | 调用次数 | 计算图对应 |
|---|---|---:|---:|---:|---|
| `cegterg → h_psi` | `h_psi` | `1.350 s` | `cegterg` 的 `38.8%` | 181 | `Hψ = Tψ + V_locψ + V_NLψ` |
| `cegterg → cdiaghg` | `cdiaghg` | `1.030 s` | `cegterg` 的 `29.6%` | 177 | 子空间广义本征问题 `H C = S C ε` |
| `cegterg → cegterg:over` | `cegterg:over` | `0.460 s` | `cegterg` 的 `13.2%` | 137 | 构造 `H_ij=<ψ_i|H|ψ_j>` 与 `S_ij=<ψ_i|S|ψ_j>` |
| `cegterg → s_psi` | `s_psi` | `0.380 s` | `cegterg` 的 `10.9%` | 181 | 计算 overlap 作用 `Sψ` |
| `cegterg → cegterg:upda` | `cegterg:upda` | `0.235 s` | `cegterg` 的 `6.7%` | 137 | 更新 Ritz 向量与残差 |
| `cegterg → cegterg:last` | `cegterg:last` | `0.210 s` | `cegterg` 的 `6.0%` | 93 | 最后一轮旋转与收敛波函数整理 |
| `cegterg → g_psi` | `g_psi` | `0.010 s` | `cegterg` 的 `0.3%` | 137 | 残差预条件 / 新搜索方向 |

`h_psi` 内部：

| 层级路径 | QE 子项 | 平均 WALL | 占父节点 | 调用次数 | 计算图对应 |
|---|---|---:|---:|---:|---|
| `h_psi → vloc_psi` | `vloc_psi` | `0.917 s` | `h_psi` 的 `67.9%` | 181 | 局域势作用 `V_locψ` |
| `h_psi → add_vuspsi` | `add_vuspsi` | `0.380 s` | `h_psi` 的 `28.1%` | 181 | 非局域势回写 `V_NLψ=Σ_l D_l β_l p_l` |
| `h_psi → h_psi:calbec` | `h_psi:calbec` | `0.033 s` | `h_psi` 的 `2.5%` | 181 | 非局域投影 `p_l=<β_l|ψ>` |

`sum_band` 内部：

| 层级路径 | QE 子项 | 平均 WALL | 占父节点 | 调用次数 | 计算图对应 |
|---|---|---:|---:|---:|---|
| `sum_band → sum_band:loo` | `sum_band:loo` | `0.387 s` | `sum_band` 的 `70.3%` | 10 | 主循环，累加 `w_k occ |ψ(r)|²` |
| `sum_band → sum_band:bec` | `sum_band:bec` | `0.117 s` | `sum_band` 的 `21.2%` | 40 | 计算投影相关密度贡献 |
| `sum_band → addusdens` | `addusdens` | `0.097 s` | `sum_band` 的 `17.6%` | 10 | augmentation 密度项 |
| `sum_band → sum_band:ini` | `sum_band:ini` | `0.050 s` | `sum_band` 的 `9.1%` | 40 | 初始化局部累加缓冲 |
| `sum_band → sum_band:buf` | `sum_band:buf` | `0.030 s` | `sum_band` 的 `5.5%` | 40 | 缓冲区处理 |

注意：`sum_band` 子项也可能有重叠或包含关系，不能简单求和后要求等于父项。

`v_of_rho` 内部：

| 层级路径 | QE 子项 | 平均 WALL | 占父节点 | 调用次数 | 计算图对应 |
|---|---|---:|---:|---:|---|
| `v_of_rho → v_xc` | `v_xc` | `0.093 s` | `v_of_rho` 的 `73.7%` | 11 | 交换相关势 `V_xc[ρ]` |
| `v_of_rho → v_h` | `v_h` | `0.030 s` | `v_of_rho` 的 `23.7%` | 11 | Hartree 势 `V_H(G)=4πρ(G)/|G|²` |

FFT 相关：

| QE 子项 | 平均 WALL | 调用次数 | 说明 |
|---|---:|---:|---|
| `fftw` | `0.810 s` | 914 | 多次 FFT 路径 |
| `fft` | `0.070 s` | 141 | 通用 FFT |

HfO2 结论：在 `electrons` 的同级阶段中，最大阶段仍是 `c_bands`，其次是 `sum_band`。在 `c_bands` 内部，主要时间落在 `cegterg`；在 `cegterg` 内部，`h_psi` 和 `cdiaghg` 是两个主要子区间；在 `h_psi` 内部，`vloc_psi` 是最大子区间。

## 8. 与单原子 Si case 的差异

单原子 Si 小输入中，`electrons` 同级阶段里 `sum_band/newd` 相对更显眼，`c_bands` 内部的 `h_psi` 等子项没有充分放大。这不是代表性结构，原因是输入太小：

- `N_k = 1`
- band 数很少
- 平面波数少
- 固定开销、密度归约和 USPP 更新占比被放大

在 TiN 和 HfO2 这两个更接近 IC 材料计算的 case 中，计时层级更清楚地表现为：

```text
electrons
  ├─ c_bands
  │   └─ cegterg
  │       ├─ cdiaghg
  │       ├─ h_psi
  │       │   ├─ vloc_psi
  │       │   └─ add_vuspsi
  │       └─ s_psi / overlap / update
  ├─ sum_band
  ├─ newd
  ├─ v_of_rho
  └─ mix_rho
```

## 9. 对计算图的热点标注

负载 1 计算图中应重点标注的热点区域：

| 计时层级 | 图中节点 / 路径 | 对应 QE 计时项 | 说明 |
|---|---|---|---|
| `electrons` 同级最大阶段 | `L_K → RD_PSI → R_DIAG` | `c_bands` | 每轮 SCF 的 k 点 / band 求解外壳 |
| `c_bands` 内部主体 | `R_DIAG` 的 Davidson 迭代 | `cegterg` | 反复构造子空间、调用 `Hψ/Sψ`、更新残差 |
| `cegterg` 内部子项 | `R_DIAG` 内部本征求解 | `cdiaghg` | 解 `H C = S C ε` |
| `cegterg` 内部子项 | `C_KINETIC/R_LOCAL/R_PROJECT/R_NONLOCAL → C_HPSI` | `h_psi` | Hamiltonian 作用 |
| `h_psi` 内部子项 | `R_LOCAL` | `vloc_psi` | 局域势作用 |
| `h_psi` 内部子项 | `R_NONLOCAL` | `add_vuspsi` | 非局域势回写 |
| `electrons` 同级次要阶段 | `C_IFFT → R_RHO` | `sum_band` | 电荷密度归约 |
| `sum_band/newd` 相关 | USPP / augmentation 密度更新 | `addusdens`, `newd` | augmentation 密度相关路径 |
| `electrons` 同级低占比阶段 | `C_RHO_FFT → C_HARTREE → C_XC → C_VEFF` | `v_of_rho` | 由密度构造有效势 |
| `electrons` 同级低占比阶段 | `C_MIX → COND_CONV` | `mix_rho` | 电荷混合与收敛判断 |

## 10. `c_bands` 展开到计算图

`c_bands` 不能理解成一个单独计算算子。它是 QE 的上层计时区间，包住了当前 SCF 轮里对 k 点和 band 子空间求解 Kohn-Sham 本征态的流程。

展开后的图文件：

- `docs/architecture/qe_compute_graphs/workload_1_c_bands_expanded.dot`

在 VS Code 中用 Graphviz Interactive Preview 打开该 DOT，可以看到 `c_bands` 与计算图节点的对应关系。

源码对应关系：

| QE 源码 / 计时项 | 作用 | 计算图节点 |
|---|---|---|
| `PW/src/c_bands.f90` 中 `c_bands` | 对每个 k 点求 band，本身是外层驱动 | `L_K → R_DIAG` 外壳 |
| `cegterg` | Davidson 迭代本征求解 | `R_DIAG` 内部循环 |
| `h_psi_gpu` | 对 trial vector 计算 `Hψ` | `C_KINETIC/R_LOCAL/R_PROJECT/R_NONLOCAL → C_HPSI` |
| `s_psi_acc` | 对 trial vector 计算 `Sψ`，USPP/PAW 时需要 overlap | `R_DIAG` 的 overlap 输入 |
| `g_psi` | 用对角预条件近似修正残差方向 | `R_DIAG` 内部残差更新 |
| `cegterg:overlap` | 构造子空间投影矩阵 `H_ij=<ψ_i|H|ψ_j>`, `S_ij=<ψ_i|S|ψ_j>` | `R_DIAG` 内部归约 |
| `cdiaghg` | 解子空间广义本征问题 `H C = S C ε` | `R_DIAG` 内部本征求解 |
| `cegterg:update` | 更新 Ritz 向量和残差 | `R_DIAG` 内部更新 |
| `cegterg:last` | 最后一轮旋转、整理收敛波函数 | `R_DIAG → ψ'` |

因此，实测中 `c_bands` 占 `electrons` 约 80% 时，真正对应到计算图上是下面这条展开链：

```text
L_K
  → RD_PSI
  → R_DIAG / cegterg 迭代
      → C_HPSI
          → C_KINETIC
          → R_LOCAL
          → R_PROJECT
          → R_NONLOCAL
      → Sψ / overlap
      → cdiaghg: H C = S C ε
      → g_psi / update
  → ε_n,k, ψ'_n,k(G)
```

也就是说，热点不是“一个叫 c_bands 的黑盒”，而是：

- 外层：`L_K → R_DIAG`
- 迭代求解：`cegterg`
- 反复 Hamiltonian 作用：`C_HPSI`
- 子空间本征问题：`cdiaghg`
- Hψ 内部：`C_KINETIC`、`R_LOCAL`、`R_PROJECT`、`R_NONLOCAL`

按本轮 TiN / HfO2 实测，`c_bands` 内部最该标出来的是下面这些子区间。它们是父节点内部的计时项，不是与父节点并列的全局阶段：

| 内部热点 | TiN 平均 WALL | HfO2 平均 WALL | 图中位置 |
|---|---:|---:|---|
| `cdiaghg` | `2.647 s` | `1.030 s` | `R_DIAG` 内部 |
| `h_psi` | `1.753 s` | `1.350 s` | `C_HPSI` |
| `vloc_psi` | `1.100 s` | `0.917 s` | `R_LOCAL` |
| `add_vuspsi` | `0.577 s` | `0.380 s` | `R_NONLOCAL` |
| `s_psi` | `0.583 s` | `0.380 s` | `R_DIAG` 的 overlap 路径 |

## 11. 限制

这两个输入仍是材料单相 bulk SCF，不是完整 IC 器件界面模型。生产级 IC DFT 可能还会包括：

- Si / SiO2 或 Si / HfO2 界面超胞；
- HfO2 氧空位、掺杂、缺陷态；
- TiN / HfO2 金属栅界面；
- strained SiGe / Ge 沟道；
- 更密 k 点、更高 cutoff、更多原子和更复杂赝势。

其中前五类 motif 已在后续缩小 deck 中完成本地 GPU QE 实测，见：

- `docs/architecture/qe_compute_graphs/workload_1_ic_production_motif_hotspot_analysis.md`
- `runs/qe_ic_workload1_production_motifs_repeats_20260610T085729Z/production_motif_hotspot_summary.json`

但从当前本地 GPU QE 实测看，负载 1 类型中更值得标为热点的主链路已经明确：`c_bands/cegterg` 主导，内部由 `cdiaghg`、`h_psi`、`vloc_psi/add_vuspsi` 构成主要时间。
