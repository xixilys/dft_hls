# 负载 1：QE 基态 SCF / 能带计算图汇总

## 图文件

主图：

- `workload_1_ground_state_band_overview_readable.dot`（推荐预览）
- `workload_1_c_bands_expanded.dot`（`c_bands` 热点展开图）

在 VS Code Remote SSH 中打开该 `.dot` 文件，然后执行：

```text
Graphviz: Open Preview to the Side
```

该图使用中文节点名和公式标注。节点 ID 只作为文件内部标识，图上显示以“中文动作 + 数学公式 + 索引范围”为主。

推荐先看 `workload_1_ground_state_band_overview_readable.dot`。它是主干图，按“输入与静态准备 → 势函数构造 → Hψ → 本征求解 → 电荷归约 → 收敛输出 → bands 分支”的顺序从上到下阅读。随后看 `workload_1_c_bands_expanded.dot`，它把实测热点 `c_bands` 展开为 `cegterg`、`h_psi_gpu`、`cdiaghg`、`vloc_psi`、`add_vuspsi` 等子路径。

## 1. 负载定义

该负载描述 Quantum ESPRESSO 中典型的基态自洽场计算，并包含收敛后固定势的能带路径计算。计算图只表达算法数据流、循环、归约和中间变量依赖。

| 类别 | 数据 | 形状 / 索引 | 数据类型 | 含义 |
|---|---|---|---|---|
| 输入 | 原子结构 `R_I, cell` | `I = 1..N_atom`, `cell: [3,3]` | `fp64` | 原子坐标和晶胞 |
| 输入 | 赝势 `pseudo` | 按元素种类组织 | mixed | 局域势、非局域投影子、系数矩阵 |
| 输入 | SCF k 点 `k_i, w_i` | `i = 1..N_k` | `fp64` | k 点和权重 |
| 输入 | 初始电荷密度 `ρ_0(r)` | `r ∈ FFT 网格` | `fp64` | SCF 初始密度 |
| 输入 | 初始波函数 `ψ_{n,k}(G)` | `k=1..N_k`, `n=1..N_b`, `G ∈ G_set(k)` | `complex128` | 平面波基下的初始波函数 |
| 输入 | 能带路径点 `q_j` | `j = 1..N_path` | `fp64` | NSCF / bands 路径 k 点 |
| 输出 | 收敛电荷密度 `ρ*(r)` | `r ∈ FFT 网格` | `fp64` | SCF 收敛后的电荷密度 |
| 输出 | SCF 本征值 `ε_{n,k}` | `[N_k, N_b]` | `fp64` | SCF k 点上的本征值 |
| 输出 | 收敛波函数 `ψ*_{n,k}(G)` | ragged `[N_k, N_b, N_pw(k)]` | `complex128` | SCF 收敛后的波函数 |
| 输出 | 能带路径本征值 `ε_band(q_j,n)` | `[N_path, N_b]` | `fp64` | 固定收敛势后的路径本征值 |

## 2. 计算流程拆解

### 步骤 1：倒空间基与离子势准备

- 输入：`R_I, cell, pseudo, k_i`
- 操作：
  - 构造平面波倒空间集合：
    `G_set(k_i) = {G | |k_i+G|^2 / 2 < E_cut}`
  - 构造结构因子：
    `S_I(G)=exp(-iG·R_I)`
  - 构造离子局域势：
    `V_ion(G)=Σ_I S_I(G)V_loc^I(G)`
- 输出：`G_set(k_i), S_I(G), V_ion(G)`

### 步骤 2：进入 SCF 外层循环

- 输入：`ρ_t(r), ψ_t`
- 循环变量：`t = 0..N_scf-1`
- 操作：每轮从当前电荷密度和波函数开始，重新构造势、求解本征态、生成新电荷密度并判断收敛。
- 输出：当前轮上下文 `ρ_t(r), ψ_t`

### 步骤 3：由电荷密度构造有效势

- 输入：`ρ_t(r), V_ion(G)`
- 操作：
  - 电荷密度 FFT：`ρ_t(G)=FFT[ρ_t(r)]`
  - Hartree 势：`V_H(G)=4πρ_t(G)/|G|^2, G≠0`
  - 交换相关势：`V_xc(r)=δE_xc[ρ]/δρ(r)`
  - 组合有效势：`V_eff = V_ion + V_H + V_xc`
- 输出：`V_eff`

### 步骤 4：进入 k 点循环

- 输入：`k_i, w_i, G_set(k_i), V_eff, ψ_t`
- 循环变量：`i = 1..N_k`
- 操作：对每个 SCF k 点和每个能带 trial vector 施加 Hamiltonian。
- 输出：当前 `k_i` 上的 `Hψ`

### 步骤 5：Hamiltonian 作用到波函数

- 输入：`ψ_{n,k_i}(G), V_eff, pseudo, G_set(k_i)`
- 操作：
  - 动能项：
    `(Tψ)_G = 1/2 |k_i+G|^2 ψ_G`
  - 局域势卷积归约：
    `(V_locψ)_G = Σ_{G'} V_eff(G-G') ψ_{G'}`
  - 非局域投影归约：
    `p_{I,lm} = Σ_G β^*_{I,lm}(k_i+G) ψ_G`
  - 非局域势回写归约：
    `(V_nlψ)_G = Σ_{I,lm} D^I_lm β_{I,lm}(G) p_{I,lm}`
  - 合成：
    `Hψ = Tψ + V_locψ + V_nlψ`
- 输出：`Hψ_{n,k_i}`

### 步骤 6：子空间本征求解与正交化

- 输入：`Hψ_{n,k_i}, ψ_{n,k_i}`
- 操作：构造子空间矩阵并求解广义本征问题：
  `H C = S C ε`
- 归约：对 trial vector / band 子空间做 overlap、正交化和 Rayleigh-Ritz 归约。
- 输出：`ε_{n,k_i}, ψ'_{n,k_i}(G)`

### 步骤 7：占据数计算

- 输入：`ε_{n,k_i}`
- 条件：是否使用展宽 / 金属占据分支。
- 操作：计算
  `occ_{n,k_i}=f(ε_{n,k_i}, μ, σ)`
- 输出：`occ_{n,k_i}`

### 步骤 8：波函数变换到实空间

- 输入：`ψ'_{n,k_i}(G)`
- 操作：`ψ'_{n,k_i}(r)=IFFT[ψ'_{n,k_i}(G)]`
- 输出：`ψ'_{n,k_i}(r)`

### 步骤 9：电荷密度归约

- 输入：`ψ'_{n,k_i}(r), occ_{n,k_i}, w_i`
- 归约变量：`k_i, n`
- 操作：
  `ρ_out(r)=Σ_{k_i,n} w_i occ_{n,k_i}|ψ'_{n,k_i}(r)|^2`
- 输出：`ρ_out(r)`

### 步骤 10：电荷混合与收敛判断

- 输入：`ρ_t(r), ρ_out(r)`
- 操作：
  - 电荷混合：`ρ_mix(r)=Mix(ρ_t(r), ρ_out(r))`
  - 收敛判断：`||ρ_out - ρ_t|| < ε_scf`
- 输出：
  - 若未收敛：`ρ_{t+1}(r)=ρ_mix(r)`，返回步骤 2。
  - 若收敛：输出 `ρ*(r), ε_{n,k}, ψ*_{n,k}(G)`。

### 步骤 11：固定势能带路径计算

- 输入：`ρ*(r), V_eff[ρ*], q_j`
- 循环变量：`j = 1..N_path`
- 操作：在固定收敛势下，对路径点 `q_j` 重复 Hamiltonian 作用和本征求解：
  `H[ρ*]C = S C ε_band(q_j,n)`
- 输出：`ε_band(q_j,n)`

## 3. 主要节点列表

| 节点 ID | 节点类型 | 图中名称 | 输入 | 输出 | 说明 |
|---|---|---|---|---|---|
| `IN_STRUCT` | Input | 输入：原子结构 | `R_I, cell` | `R_I, cell` | 原子坐标和晶胞 |
| `IN_PSEUDO` | Input | 输入：赝势 | `pseudo` | `V_loc, β, D` | 局域势与非局域投影数据 |
| `IN_KPTS` | Input | 输入：SCF k 点 | `k_i,w_i` | `k_i,w_i` | SCF k 点和权重 |
| `IN_RHO` | Input | 输入：初始电荷密度 | `ρ_0(r)` | `ρ_0(r)` | 初始 SCF 密度 |
| `IN_PSI` | Input | 输入：初始波函数 | `ψ_{n,k}(G)` | `ψ_0` | 初始波函数 |
| `IN_BAND_PATH` | Input | 输入：能带路径 k 点 | `q_j` | `q_j` | bands 路径点 |
| `C_GSET` | Compute | 构造倒空间基 | `cell,k_i` | `G_set(k_i)` | 平面波基集合 |
| `C_ION` | Compute | 构造离子势与结构因子 | `R_I,pseudo,G` | `V_ion(G)` | 离子势准备 |
| `L_SCF` | Loop | SCF 外层循环 | `ρ_t,ψ_t` | 当前迭代上下文 | 自洽循环 |
| `C_RHO_FFT` | Compute | 电荷密度 FFT | `ρ_t(r)` | `ρ_t(G)` | 实空间到倒空间 |
| `C_HARTREE` | Compute | Hartree 势 | `ρ_t(G)` | `V_H(G)` | Poisson 势 |
| `C_XC` | Compute | 交换相关势 | `ρ_t(r)` | `V_xc(r)` | XC 势 |
| `C_VEFF` | Compute | 组合有效势 | `V_ion,V_H,V_xc` | `V_eff` | Hamiltonian 势项 |
| `L_K` | Loop | k 点循环 | `k_i,w_i,V_eff` | 当前 k 点上下文 | 遍历 SCF k 点 |
| `RD_PSI` | MemoryRead | 读取当前波函数 | `ψ_t` | `ψ_{n,k_i}(G)` | 当前 k/band 波函数 |
| `C_KINETIC` | Compute | 动能项 | `ψ_G,k_i,G` | `Tψ` | 平面波动能项 |
| `R_LOCAL` | Reduction | 局域势卷积归约 | `V_eff,ψ` | `V_locψ` | 对 `G'` 求和 |
| `R_PROJECT` | Reduction | 非局域投影归约 | `β,ψ` | `p_{I,lm}` | 对 `G` 求投影 |
| `R_NONLOCAL` | Reduction | 非局域势回写归约 | `D,β,p` | `V_nlψ` | 对投影通道求和 |
| `C_HPSI` | Compute | Hamiltonian 作用 | `Tψ,V_locψ,V_nlψ` | `Hψ` | 合成 Hamiltonian 结果 |
| `R_DIAG` | Reduction | 子空间本征求解 / 正交化 | `Hψ,ψ` | `ε,ψ'` | 子空间归约和本征求解 |
| `COND_SMEARING` | Condition | 占据分支 | `ε` | 占据规则 | 判断是否使用展宽 |
| `C_OCC` | Compute | 计算占据数 | `ε,μ,σ` | `occ` | 占据数 |
| `C_IFFT` | Compute | 波函数 IFFT | `ψ'(G)` | `ψ'(r)` | 倒空间到实空间 |
| `R_RHO` | Reduction | 电荷密度归约 | `ψ'(r),occ,w_i` | `ρ_out(r)` | 对 `k_i,n` 求和 |
| `C_MIX` | Compute | 电荷混合 | `ρ_t,ρ_out` | `ρ_mix` | 生成下一轮密度候选 |
| `COND_CONV` | Condition | SCF 收敛判断 | `ρ_t,ρ_out` | 收敛布尔值 | 控制是否继续 SCF |
| `WR_STATE` | MemoryWrite | 写入下一轮状态 | `ρ_mix,ψ',ε` | `ρ_{t+1},ψ_t` | 未收敛时回写状态 |
| `L_BAND` | Loop | 能带路径循环 | `q_j,V_eff[ρ*]` | 当前路径点上下文 | 遍历路径 k 点 |
| `C_BAND_HPSI` | Compute | 固定势 Hamiltonian 作用 | `V_eff[ρ*],ψ_{q_j}` | `H[ρ*]ψ` | bands 阶段 Hψ |
| `R_BAND_DIAG` | Reduction | 路径点本征求解 | `H[ρ*]ψ` | `ε_band` | 路径点本征值 |
| `OUT_RHO` | Output | 输出：收敛电荷密度 | `ρ*` | `ρ*(r)` | 最终密度 |
| `OUT_EPS` | Output | 输出：SCF 本征值 | `ε` | `ε_{n,k}` | SCF 本征值 |
| `OUT_PSI` | Output | 输出：收敛波函数 | `ψ*` | `ψ*_{n,k}(G)` | 最终波函数 |
| `OUT_BAND` | Output | 输出：能带路径本征值 | `ε_band` | `ε_band(q_j,n)` | bands 输出 |

## 4. 主要数据依赖

| 源节点 | 目标节点 | 传递数据 | 依赖类型 |
|---|---|---|---|
| `IN_STRUCT` | `C_GSET` | `R_I, cell` | DataDependency |
| `IN_KPTS` | `C_GSET` | `k_i` | DataDependency |
| `IN_STRUCT` | `C_ION` | `R_I` | DataDependency |
| `IN_PSEUDO` | `C_ION` | `V_loc, β, D` | DataDependency |
| `C_GSET` | `C_ION` | `G` | DataDependency |
| `IN_RHO` | `L_SCF` | `ρ_0(r)` | DataDependency |
| `IN_PSI` | `L_SCF` | `ψ_0` | DataDependency |
| `L_SCF` | `C_RHO_FFT` | `ρ_t(r)` | LoopDependency |
| `L_SCF` | `C_XC` | `ρ_t(r)` | LoopDependency |
| `C_RHO_FFT` | `C_HARTREE` | `ρ_t(G)` | DataDependency |
| `C_ION` | `C_VEFF` | `V_ion(G)` | DataDependency |
| `C_HARTREE` | `C_VEFF` | `V_H(G)` | DataDependency |
| `C_XC` | `C_VEFF` | `V_xc(r)` | DataDependency |
| `IN_KPTS` | `L_K` | `k_i,w_i` | DataDependency |
| `C_GSET` | `L_K` | `G_set(k_i)` | DataDependency |
| `C_VEFF` | `L_K` | `V_eff` | DataDependency |
| `L_K` | `RD_PSI` | `k_i,n` | LoopDependency |
| `L_SCF` | `RD_PSI` | `ψ_t` | MemoryDependency |
| `RD_PSI` | `C_KINETIC` | `ψ_G` | DataDependency |
| `C_GSET` | `C_KINETIC` | `k_i+G` | DataDependency |
| `RD_PSI` | `R_LOCAL` | `ψ_G` | ReductionDependency |
| `C_VEFF` | `R_LOCAL` | `V_eff` | DataDependency |
| `RD_PSI` | `R_PROJECT` | `ψ_G` | ReductionDependency |
| `IN_PSEUDO` | `R_PROJECT` | `β` | DataDependency |
| `R_PROJECT` | `R_NONLOCAL` | `p_{I,lm}` | ReductionDependency |
| `IN_PSEUDO` | `R_NONLOCAL` | `D,β` | DataDependency |
| `C_KINETIC` | `C_HPSI` | `Tψ` | DataDependency |
| `R_LOCAL` | `C_HPSI` | `V_locψ` | DataDependency |
| `R_NONLOCAL` | `C_HPSI` | `V_nlψ` | DataDependency |
| `C_HPSI` | `R_DIAG` | `Hψ` | ReductionDependency |
| `RD_PSI` | `R_DIAG` | `ψ` | DataDependency |
| `R_DIAG` | `COND_SMEARING` | `ε_{n,k_i}` | ControlDependency |
| `COND_SMEARING` | `C_OCC` | 占据规则 | ControlDependency |
| `R_DIAG` | `C_IFFT` | `ψ'_{n,k_i}(G)` | DataDependency |
| `C_IFFT` | `R_RHO` | `ψ'_{n,k_i}(r)` | ReductionDependency |
| `C_OCC` | `R_RHO` | `occ_{n,k_i}` | DataDependency |
| `IN_KPTS` | `R_RHO` | `w_i` | DataDependency |
| `R_RHO` | `C_MIX` | `ρ_out(r)` | DataDependency |
| `L_SCF` | `C_MIX` | `ρ_t(r)` | LoopDependency |
| `R_RHO` | `COND_CONV` | `ρ_out(r)` | DataDependency |
| `L_SCF` | `COND_CONV` | `ρ_t(r)` | LoopDependency |
| `C_MIX` | `WR_STATE` | `ρ_mix(r)` | MemoryDependency |
| `R_DIAG` | `WR_STATE` | `ψ', ε` | MemoryDependency |
| `WR_STATE` | `L_SCF` | 未收敛时的下一轮状态 | ControlDependency |
| `COND_CONV` | `OUT_RHO` | `ρ*(r)` | ControlDependency |
| `R_DIAG` | `OUT_EPS` | `ε_{n,k}` | DataDependency |
| `R_DIAG` | `OUT_PSI` | `ψ*_{n,k}(G)` | DataDependency |
| `OUT_RHO` | `L_BAND` | `ρ*(r)` | DataDependency |
| `C_VEFF` | `L_BAND` | `V_eff[ρ*]` | DataDependency |
| `IN_BAND_PATH` | `L_BAND` | `q_j` | DataDependency |
| `L_BAND` | `RD_BAND_PSI` | `q_j,n` | LoopDependency |
| `RD_BAND_PSI` | `C_BAND_HPSI` | `ψ_{n,q_j}` | MemoryDependency |
| `C_BAND_HPSI` | `R_BAND_DIAG` | `H[ρ*]ψ` | ReductionDependency |
| `R_BAND_DIAG` | `OUT_BAND` | `ε_band(q_j,n)` | DataDependency |

## 5. 图中节点类型说明

| 节点类型 | 图中形状 | 含义 |
|---|---|---|
| Input | 椭圆 | 外部输入数据 |
| Output | 双圆 | 最终输出数据 |
| Compute | 矩形 | 明确的计算变换，例如 FFT、势构造、Hamiltonian 合成 |
| Loop | 菱形 | 显式循环，例如 SCF 外层循环、k 点循环、能带路径循环 |
| Reduction | 八边形 | 求和、投影、卷积、本征子空间归约等多输入聚合操作 |
| Condition | 菱形 | 分支或判断，例如占据分支、SCF 收敛判断 |
| MemoryRead | 平行四边形 | 从当前状态或数组读取波函数 |
| MemoryWrite | 平行四边形 | 写入下一轮 SCF 状态 |

## 6. 当前第一张图的边界

这张图是“总览计算图”，用于看清负载 1 的主数据流：

- 从结构、赝势、初始电荷和初始波函数进入 SCF。
- 在每轮 SCF 中构造有效势。
- 对每个 k 点施加 Hamiltonian 并求解本征态。
- 由本征态和占据数归约得到新电荷密度。
- 通过混合和收敛判断控制下一轮或输出收敛态。
- 收敛后用固定势计算能带路径本征值。

后续若继续细化，建议拆成独立图：

- 单个 `Hψ_G` 输出元素依赖图。
- 单个 `ρ_out(r)` 输出元素依赖图。
- 多个 k 点 / band 输出之间共享 `V_eff`、`G_set`、`pseudo` 的依赖图。
