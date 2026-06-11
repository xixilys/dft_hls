# 负载 1：生产级 IC DFT motif 缩小实测热点分析

## 1. 目标与边界

本文件扩展负载 1 的 IC 代表性 workload 集合，从 bulk TiN / HfO2 扩展到更接近生产 IC DFT 的结构 motif：

- `Si / SiO2` 界面超胞；
- `Si / HfO2` high-k 界面超胞；
- `HfO2` 氧空位缺陷；
- `TiN / HfO2` 金属栅界面；
- strained `SiGe / Ge` 沟道。

这些输入是“生产级 motif 的缩小实测 deck”，用于计算图和 QE time report 热点分析。它们不是已弛豫、已验证物理结构；因此本文不做材料性质判断，不做器件结论，只分析负载 1 的计算流程和时间分布。

## 2. 运行证据

| 项目 | 内容 |
|---|---|
| GPU QE 程序 | `/home/xixilys/project/qe_gpu_build/q-e/build_gpu_serial_nvhpc_cuda_no_gomp/bin/pw.x` |
| QE 版本 | `PWSCF v.7.5` |
| GPU | NVIDIA GeForce RTX 3070 |
| 运行目录 | `runs/qe_ic_workload1_production_motifs_repeats_20260610T085729Z` |
| 汇总 JSON | `runs/qe_ic_workload1_production_motifs_repeats_20260610T085729Z/production_motif_hotspot_summary.json` |
| 输入 deck 目录 | `docs/architecture/qe_compute_graphs/ic_workload_inputs/` |
| 重复次数 | 每个 case 3 次 fresh run |

所有 15 次运行均满足：

- stdout 中出现 `GPU acceleration is ACTIVE.  1 visible GPUs per MPI rank`；
- stdout 中出现 `JOB DONE.`；
- 4 个 case 的 12 次运行 SCF 收敛；
- `si_sio2_interface_scf` 的 3 次运行均跑满 60 个 SCF 迭代但未收敛，因此只作为“计算负载形态和热点路径”样本，不作为收敛物理结果样本。

## 3. 输入规模与收敛状态

| case | 物理 motif | 原子数 | 电子数 | states | k 点 | dense G | FFT 网格 | SCF 状态 | 迭代数 |
|---|---|---:|---:|---:|---:|---:|---|---|---|
| `si_sio2_interface_scf` | Si/SiO2 界面超胞 | 20 | 96 | 48 | 4 | 430,437 | `72 x 72 x 200` | `not_achieved: 3` | `60, 60, 60` |
| `si_hfo2_interface_scf` | Si/HfO2 界面超胞 | 20 | 128 | 64 | 4 | 636,029 | `72 x 72 x 240` | `achieved: 3` | `24, 24, 24` |
| `hfo2_oxygen_vacancy_scf` | HfO2 氧空位缺陷 | 23 | 186 | 112 | 4 | 314,141 | `135 x 72 x 72` | `achieved: 3` | `12, 12, 12` |
| `tin_hfo2_interface_scf` | TiN/HfO2 金属栅界面 | 20 | 164 | 98 | 4 | 434,209 | `72 x 72 x 216` | `achieved: 3` | `38, 38, 38` |
| `strained_sige_ge_channel_scf` | strained SiGe/Ge 沟道 | 16 | 64 | 32 | 10 | 275,783 | `64 x 64 x 135` | `achieved: 3` | `9, 9, 9` |

## 4. QE 计时层级

QE time report 仍然必须按父子层级解释，不能把父子项加总：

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
  │   ├─ sum_band:loo
  │   ├─ sum_band:bec
  │   └─ addusdens
  ├─ newd
  ├─ v_of_rho
  │   ├─ v_h
  │   └─ v_xc
  └─ mix_rho
```

说明：

- `c_bands`、`sum_band`、`newd`、`v_of_rho`、`mix_rho` 是 `electrons` 下的同级阶段。
- `cegterg` 是 `c_bands` 内部子区间。
- `h_psi`、`cdiaghg`、`cegterg:over`、`s_psi` 是 `cegterg / *egterg` 内部子区间。
- `vloc_psi`、`add_vuspsi`、`h_psi:calbec` 是 `h_psi` 内部子区间。
- 表中百分比只在同一个父节点范围内比较；父子计时项不能相加。

## 5. `electrons` 下的同级阶段

3 次运行平均 wall time：

| case | `electrons` | `c_bands` | `c_bands/electrons` | `sum_band` | `newd` | `v_of_rho` | `mix_rho` | `/usr/bin/time real` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `si_sio2_interface_scf` | `97.567 s` | `74.837 s` | `76.7%` | `12.160 s` | `6.433 s` | `1.507 s` | `1.563 s` | `98.905 s` |
| `si_hfo2_interface_scf` | `63.803 s` | `50.177 s` | `78.6%` | `7.960 s` | `3.737 s` | `0.783 s` | `0.780 s` | `66.447 s` |
| `hfo2_oxygen_vacancy_scf` | `23.400 s` | `20.240 s` | `86.5%` | `2.327 s` | `0.303 s` | `0.247 s` | `0.200 s` | `24.810 s` |
| `tin_hfo2_interface_scf` | `99.967 s` | `81.333 s` | `81.4%` | `11.467 s` | `5.003 s` | `0.820 s` | `0.980 s` | `101.743 s` |
| `strained_sige_ge_channel_scf` | `13.277 s` | `9.353 s` | `70.4%` | `1.873 s` | `0.757 s` | `0.153 s` | `0.117 s` | `14.860 s` |

直接观察：

- 所有 motif 中，`electrons` 的最大同级阶段都是 `c_bands`。
- `c_bands/electrons` 范围为 `70.4%` 到 `86.5%`。
- `sum_band` 是稳定的第二层同级阶段。
- `newd` 在界面或 USPP/augmentation 相关 case 中更明显，尤其是 `Si/SiO2`、`Si/HfO2`、`TiN/HfO2`。
- `v_of_rho` 和 `mix_rho` 在这些 case 中都不是主时间项。

## 6. `c_bands` 内部

| case | `c_bands` | `cegterg` | `cegterg/c_bands` | `init_us_2` | `c_bands/cegterg` 调用 |
|---|---:|---:|---:|---:|---|
| `si_sio2_interface_scf` | `74.837 s` | `72.017 s` | `96.2%` | `1.213 s` | `60 / 240` |
| `si_hfo2_interface_scf` | `50.177 s` | `48.077 s` | `95.8%` | `0.680 s` | `24 / 96` |
| `hfo2_oxygen_vacancy_scf` | `20.240 s` | `19.443 s` | `96.1%` | `0.267 s` | `12 / 48` |
| `tin_hfo2_interface_scf` | `81.333 s` | `78.543 s` | `96.6%` | `0.877 s` | `38 / 152` |
| `strained_sige_ge_channel_scf` | `9.353 s` | `8.703 s` | `93.1%` | `0.347 s` | `10 / 100` |

计算图对应：

```text
L_K
  → RD_PSI
  → R_DIAG / cegterg
      → h_psi
      → cdiaghg
      → overlap / s_psi / update
  → ε_n,k, ψ'_n,k(G)
```

结论：在更接近生产 IC motif 的负载中，`c_bands` 基本不是一个独立算子；它几乎完全由内部 Davidson 求解 `cegterg` 主导。

## 7. `cegterg / *egterg` 内部

| case | `cegterg` | `h_psi` | `h_psi/cegterg` | `cdiaghg` | `cdiaghg/cegterg` | `cegterg:over` | `s_psi` | `update + last` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `si_sio2_interface_scf` | `72.017 s` | `25.277 s` | `35.1%` | `10.293 s` | `14.3%` | `16.467 s` | `9.597 s` | `6.900 s` |
| `si_hfo2_interface_scf` | `48.077 s` | `19.733 s` | `41.0%` | `4.793 s` | `10.0%` | `10.797 s` | `5.987 s` | `4.817 s` |
| `hfo2_oxygen_vacancy_scf` | `19.443 s` | `6.200 s` | `31.9%` | `2.523 s` | `13.0%` | `3.917 s` | `2.447 s` | `3.080 s` |
| `tin_hfo2_interface_scf` | `78.543 s` | `26.540 s` | `33.8%` | `7.603 s` | `9.7%` | `16.373 s` | `8.950 s` | `13.450 s` |
| `strained_sige_ge_channel_scf` | `8.703 s` | `3.907 s` | `44.9%` | `1.353 s` | `15.5%` | `1.380 s` | `1.210 s` | `0.740 s` |

计算图对应：

- `h_psi`：`C_KINETIC/R_LOCAL/R_PROJECT/R_NONLOCAL → C_HPSI`
- `cdiaghg`：`R_DIAG` 内部子空间广义本征问题 `H C = S C ε`
- `cegterg:over`：构造 `H_ij=<ψ_i|H|ψ_j>` 和 `S_ij=<ψ_i|S|ψ_j>`
- `s_psi`：overlap 作用 `Sψ`
- `update + last`：Ritz 向量、残差、最终收敛态整理

这些 case 和前面的 bulk TiN/HfO2 相比，一个明显变化是：`cegterg:over`、`s_psi`、`update/last` 在界面和缺陷 motif 中不能忽略。`h_psi` 仍然是核心子路径，但不是唯一的内部热点。

## 8. `h_psi` 内部

| case | `h_psi` | `vloc_psi` | `vloc_psi/h_psi` | `add_vuspsi` | `add_vuspsi/h_psi` | `h_psi:calbec` |
|---|---:|---:|---:|---:|---:|---:|
| `si_sio2_interface_scf` | `25.277 s` | `15.300 s` | `60.5%` | `9.720 s` | `38.5%` | `0.097 s` |
| `si_hfo2_interface_scf` | `19.733 s` | `13.517 s` | `68.5%` | `6.057 s` | `30.7%` | `0.073 s` |
| `hfo2_oxygen_vacancy_scf` | `6.200 s` | `4.057 s` | `65.4%` | `2.300 s` | `37.1%` | `0.040 s` |
| `tin_hfo2_interface_scf` | `26.540 s` | `18.690 s` | `70.4%` | `7.650 s` | `28.8%` | `0.063 s` |
| `strained_sige_ge_channel_scf` | `3.907 s` | `2.883 s` | `73.8%` | `0.950 s` | `24.3%` | `0.040 s` |

计算图对应：

```text
ψ_trial(G)
  ├─ 动能项:      (Tψ)_G = 1/2 |k+G|² ψ_G
  ├─ 局域势:      V_locψ
  ├─ 非局域投影:  p_l=<β_l|ψ>
  └─ 非局域回写:  V_NLψ=Σ_l D_l β_l p_l
        ↓
Hψ = Tψ + V_locψ + V_NLψ
```

观察：

- `vloc_psi` 是所有 motif 中 `h_psi` 内部最大子项。
- `add_vuspsi` 在含 O/Hf/Ti/N 等复杂赝势和 augmentation 路径时稳定可见。
- `h_psi:calbec` 在本轮 time report 中很小，但它是 `add_vuspsi` 所需投影链路的一部分。

## 9. 电荷密度与势更新路径

| case | `sum_band` | `sum_band:loo` | `addusdens` | `sum_band:bec` | `newd` | `v_of_rho` | `v_h / v_xc` |
|---|---:|---:|---:|---:|---:|---:|---|
| `si_sio2_interface_scf` | `12.160 s` | `6.270 s` | `5.533 s` | `2.260 s` | `6.433 s` | `1.507 s` | `0.357 s / 1.150 s` |
| `si_hfo2_interface_scf` | `7.960 s` | `5.020 s` | `2.753 s` | `1.617 s` | `3.737 s` | `0.783 s` | `0.203 s / 0.583 s` |
| `hfo2_oxygen_vacancy_scf` | `2.327 s` | `2.050 s` | `0.217 s` | `0.817 s` | `0.303 s` | `0.247 s` | `0.063 s / 0.183 s` |
| `tin_hfo2_interface_scf` | `11.467 s` | `7.640 s` | `3.580 s` | `2.650 s` | `5.003 s` | `0.820 s` | `0.247 s / 0.570 s` |
| `strained_sige_ge_channel_scf` | `1.873 s` | `1.227 s` | `0.607 s` | `0.420 s` | `0.757 s` | `0.153 s` | `0.040 s / 0.113 s` |

计算图对应：

```text
ψ'_n,k(G)
  → IFFT
  → ρ_out(r)=Σ_k,n w_k occ_n,k |ψ'_n,k(r)|²
  → augmentation / newd
  → ρ_mix
  → ρ_t(G), V_H, V_xc, V_eff
```

观察：

- `sum_band` 是 `electrons` 下稳定的第二层同级阶段。
- `addusdens` 和 `newd` 在界面 case 中比 bulk HfO2 氧空位更明显。
- `v_of_rho` 在这些 SCF runs 中低于 `c_bands/sum_band/newd`，但仍对应主计算图的 `ρ_t → V_eff` 路径。

## 10. 按 motif 的计算图热点解读

### `si_sio2_interface_scf`

该 case 的 3 次运行均 `JOB DONE`，但 SCF 未收敛，均为 60 轮。它可以用来观察界面超胞在负载 1 中如何放大 `c_bands`、`sum_band`、`newd`，但不能用于收敛物理结论。

计时树特征：

- `electrons = 97.567 s`
- `c_bands = 74.837 s`，占 `electrons` 的 `76.7%`
- `cegterg = 72.017 s`，占 `c_bands` 的 `96.2%`
- `h_psi = 25.277 s`
- `cegterg:over = 16.467 s`
- `sum_band = 12.160 s`
- `newd = 6.433 s`

计算图上应标注的路径：

```text
L_K → R_DIAG / cegterg
  → h_psi
  → overlap / s_psi
  → cdiaghg
R_RHO / sum_band
newd / augmentation
```

### `si_hfo2_interface_scf`

该 case 3 次均收敛，平均 24 个 SCF 迭代。它是本轮界面类中较好的收敛样本。

计时树特征：

- `electrons = 63.803 s`
- `c_bands = 50.177 s`，占 `electrons` 的 `78.6%`
- `cegterg = 48.077 s`，占 `c_bands` 的 `95.8%`
- `h_psi = 19.733 s`
- `cegterg:over = 10.797 s`
- `sum_band = 7.960 s`
- `newd = 3.737 s`

计算图上主要仍是 `L_K → R_DIAG → h_psi/overlap/cdiaghg`，同时 `R_RHO → newd` 路径比 bulk case 更明显。

### `hfo2_oxygen_vacancy_scf`

该 case 3 次均收敛，平均 12 个 SCF 迭代。虽然原子数和电子数较大，但 k 点和收敛轮数使总时间低于界面 case。

计时树特征：

- `electrons = 23.400 s`
- `c_bands = 20.240 s`，占 `electrons` 的 `86.5%`
- `cegterg = 19.443 s`，占 `c_bands` 的 `96.1%`
- `h_psi = 6.200 s`
- `cegterg:over = 3.917 s`
- `cdiaghg = 2.523 s`

计算图上热点集中在本征求解链路，电荷归约和 augmentation 路径相对较小。

### `tin_hfo2_interface_scf`

该 case 3 次均收敛，平均 38 个 SCF 迭代，是本轮总时间最高的收敛样本。

计时树特征：

- `electrons = 99.967 s`
- `c_bands = 81.333 s`，占 `electrons` 的 `81.4%`
- `cegterg = 78.543 s`，占 `c_bands` 的 `96.6%`
- `h_psi = 26.540 s`
- `cegterg:over = 16.373 s`
- `sum_band = 11.467 s`
- `newd = 5.003 s`

计算图上应同时标出三条内部热点：

```text
R_DIAG / cegterg
  ├─ h_psi → vloc_psi / add_vuspsi
  ├─ overlap / s_psi
  └─ cdiaghg / update / last
```

### `strained_sige_ge_channel_scf`

该 case 3 次均收敛，平均 9 个 SCF 迭代。虽然 k 点数为 10，但 states 和电子数较小，总时间最低。

计时树特征：

- `electrons = 13.277 s`
- `c_bands = 9.353 s`，占 `electrons` 的 `70.4%`
- `cegterg = 8.703 s`，占 `c_bands` 的 `93.1%`
- `h_psi = 3.907 s`
- `sum_band = 1.873 s`
- `newd = 0.757 s`

计算图仍是同一条负载 1 主链，但由于 states 较少，`c_bands/electrons` 比例低于 HfO2 缺陷和金属栅界面。

## 11. 与 bulk TiN/HfO2 的关系

前一轮 bulk TiN / HfO2 实测已经说明：

```text
electrons
  ├─ c_bands
  │   └─ cegterg
  │       ├─ h_psi
  │       ├─ cdiaghg
  │       └─ s_psi / overlap / update
  ├─ sum_band
  ├─ newd
  ├─ v_of_rho
  └─ mix_rho
```

本轮生产 motif 缩小实测没有改变计算图类型，但改变了热点权重：

- `c_bands` 仍是 `electrons` 下最大同级阶段。
- `cegterg` 更稳定地占据 `c_bands` 的 93% 到 97%。
- `h_psi` 仍是 `cegterg` 内部核心路径。
- `cegterg:over` 和 `s_psi` 在界面/缺陷 motif 中更值得单独标注。
- `sum_band` 和 `newd` 在界面类结构中更明显。
- `v_of_rho` 和 `mix_rho` 仍不是主要 wall time 来源。

## 12. 计算图标注建议

本节只标注负载 1 计算图中的热点节点与路径。

| 计算图位置 | QE 计时项 | 本轮观测 |
|---|---|---|
| `L_SCF → L_K → R_DIAG` | `c_bands` | 所有 motif 的最大同级阶段 |
| `R_DIAG` 内部 Davidson 循环 | `cegterg` | 占 `c_bands` 93% 到 97% |
| `C_HPSI` | `h_psi` | `cegterg` 内部核心子区间 |
| `R_LOCAL` | `vloc_psi` | `h_psi` 内部最大子项 |
| `R_NONLOCAL` | `add_vuspsi` | `h_psi` 内部第二子项 |
| `R_DIAG` 内部投影矩阵 | `cegterg:over` | 界面/缺陷 motif 中必须单独标注 |
| `R_DIAG` overlap 路径 | `s_psi` | 与 `cegterg:over` 同属 overlap 相关路径 |
| `R_DIAG` 子空间本征求解 | `cdiaghg` | 稳定可见，但不是所有 case 最大内部项 |
| `C_IFFT → R_RHO` | `sum_band` | `electrons` 下稳定第二层阶段 |
| augmentation 密度路径 | `newd`, `addusdens` | 界面类 case 中明显 |
| `ρ_t → V_eff` | `v_of_rho`, `v_h`, `v_xc` | 本轮相对低占比 |
| `C_MIX → COND_CONV` | `mix_rho` | 本轮相对低占比 |

## 13. 限制

- `Si/SiO2` case 未收敛，只能用于计算负载路径和热点形态观察。
- 这些 deck 是缩小实测输入，不是已弛豫生产结构。
- 未覆盖 relax、vc-relax、NEB、DFPT、GW、hybrid functional、EPW 等其他 DFT/后处理负载。
- 本文只讨论 QE 负载 1 的计算图与实测计时层级。
