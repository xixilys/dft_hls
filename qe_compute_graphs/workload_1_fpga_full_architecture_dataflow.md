# 负载 1：QE ground-state SCF 的完整 FPGA 架构与数据流设计

## 1. 结论

这个负载非常复杂，不适合把完整 QE 或完整 `pw.x` 控制流直接搬到 FPGA。合理架构应是：

```text
Host CPU / QE 全局控制
  + PCIe 批量提交
  + FPGA 本地控制核 / 微调度器
  + FPGA HBM 驻留数据
  + 多 k 点流水线
  + Hψ / projector / overlap / density 专用数据通路
```

HLS 可以用，但不应该写成一个巨大的单体 HLS kernel。更合理的是：

```text
HLS：规则、重复、可流水的数据通路
RTL / vendor IP：PCIe、HBM、FFT、必要的基础互连
soft core / microsequencer / FSM：FPGA 内部局部控制
Host CPU：QE 全局流程、I/O、SCF 策略、最终收敛判定
```

因此答案是：

```text
第一版应该用 HLS 做数据通路原型；
但完整系统必须是 HLS + IP/RTL + FPGA 本地控制 + Host CPU 的混合架构。
```

本文只做架构与数据流设计，不声明 FPGA 已经比 GPU 快，也不声明资源、频率、能耗或端到端加速。

## 2. 为什么 workload 1 复杂

QE workload 1 的大计算图骨架稳定：

```text
SCF loop
  → c_bands / cegterg
      → h_psi
      → s_psi
      → overlap / Gram
      → cdiaghg
      → update / residual
  → sum_band
  → newd / augmentation
  → v_of_rho
  → mix_rho
```

复杂性来自四类边界：

| 边界 | 说明 | 架构影响 |
|---|---|---|
| SCF 轮次反馈 | 第 `t+1` 轮依赖第 `t` 轮的 `ρ_mix` / `V_eff` | 外层不能完全流水，只能做每轮内部加速 |
| Davidson 迭代反馈 | 每个 k 点内部 residual 决定是否继续 | 需要本地状态机或控制核，避免 host 频繁介入 |
| 跨 k 点密度归约 | `ρ_out(r)=Σ_k ρ_k(r)` | k 点前半段独立，`sum_band` 处存在 barrier |
| 多种计算形态混合 | FFT、向量、projector、Gram、dense eigensolver、scatter/reduction | 不能用单一 FPGA 结构覆盖 |

所以完整 FPGA 设计要表达的是：

```text
外层：串行控制和 barrier
内层：多 k 点并发、数据流、归约树、向量流水线
```

## 3. 系统级架构

推荐系统形态：

```text
Host CPU / QE
    |
  PCIe
    |
FPGA Card + HBM
    |
FPGA local control + dataflow engines
```

### 3.1 Host CPU 负责

| Host CPU 职责 | 原因 |
|---|---|
| QE 输入解析、赝势读取、初始化 | 控制复杂、变化多 |
| SCF 外层策略 | 需要和 QE 原有流程一致 |
| 高层收敛判断和异常处理 | 分支复杂、调用频率低 |
| 提交 batch descriptor | 以 SCF 轮或 k-point batch 为粒度 |
| 接收 `ρ_out / ρ_mix / ε_n,k / residual` | 用于下一轮 SCF 或记录输出 |

### 3.2 FPGA 本地控制核 / 微调度器负责

这里的控制核不是为了跑 DFT 数值计算，而是为了减少 host 细粒度 PCIe 往返。

| FPGA 本地控制职责 | 说明 |
|---|---|
| k 点任务队列 | 管理 `k0, k1, ...` 的状态 |
| Davidson 局部状态 | 管理每个 k 点的 inner iteration |
| engine 启停顺序 | `init_us_2 → h_psi → overlap → cdiaghg → update` |
| buffer ping-pong | 管理 `ψ_trial / Hψ / Sψ / ψ_new` |
| 局部 residual 判断 | 判断继续 Davidson 还是输出该 k 点 |
| partial density flush | 把 `ρ_k` 送入跨 k 点归约 |
| barrier 状态 | 等所有 k 点完成后启动 `sum_band/newd/v_of_rho` |

### 3.3 FPGA 数据通路负责

| 数据通路 | 对应 QE 节点 | FPGA 结构 |
|---|---|---|
| k-point pipeline | `L_K`, `c_bands` | work queue + multi-lane / shared engine |
| `Hψ` engine | `h_psi` | dataflow + SIMD + reduction |
| 动能管线 | `(Tψ)_G = 1/2|k+G|^2ψ_G` | vector pipeline |
| 局域势管线 | `V_locψ` | FFT IP + pointwise multiply |
| projector engine | `calbec`, `add_vuspsi` | multi-PE dot product + reduction tree |
| overlap engine | `H_ij=<ψ_i|Hψ_j>`, `S_ij=<ψ_i|Sψ_j>` | Gram reduction array |
| dense block | `cdiaghg` | tiled small/medium dense linear algebra block |
| update engine | `r=Hψ-εSψ` | vector pipeline + norm reduction |
| density accumulator | `sum_band` | cross-k / cross-band reduction |
| augmentation engine | `newd`, `addusdens` | gather/scatter + reduction |
| potential update | `v_of_rho` | FFT + scalar map |

## 4. 完整数据流

### 4.1 一个 SCF 轮的输入

Host 提交一个 batch descriptor：

```text
descriptor {
  scf_iter_id
  k_point_list
  band_range
  fft_grid_shape
  G_vector_layout
  ψ_t(G) buffer address
  V_eff(r/G) buffer address
  β_l(k+G) / D_lm buffer address
  occupation / weight
  residual_threshold
}
```

FPGA HBM 中驻留：

```text
ψ_t(G), ψ_trial(G), Hψ(G), Sψ(G), ψ_new(G)
V_eff(r/G)
β_l(k+G), D_lm
ρ_k(r), ρ_out(r), augmentation density
small dense matrices H_ij, S_ij, C, ε
```

### 4.2 k 点流水线

同一个 SCF 轮内，`V_eff` 固定，不同 k 点在 band 求解阶段基本独立：

```text
for k in k_batch:
  init_us_2(k)
  Davidson(k)
  partial_density(k)
```

但它们最后必须汇总：

```text
ρ_out(r) = Σ_k ρ_k(r)
```

所以 FPGA 数据流应设计为：

```text
k 点前半段：并行 / 流水
跨 k 点密度：barrier + reduction
SCF 下一轮：等待 mix_rho 后反馈
```

## 5. HLS 应该怎么用

### 5.1 适合 HLS 的部分

| 模块 | 是否适合 HLS | 原因 |
|---|---|---|
| 动能向量管线 | 适合 | 规则 one-to-one map |
| `Hψ` 合成 | 适合 | 复数向量加法，规则访存 |
| projector dot product | 适合 | 重复点积 + reduction tree |
| overlap / Gram 构造 | 适合 | 大量复数 MAC 和规整归约 |
| update / residual | 适合 | vector update + norm reduction |
| `sum_band` | 适合 | 高重复密度归约 |
| `newd` 子路径 | 部分适合 | 有 gather/scatter，需要先限制索引模式 |
| k 点调度 FSM | 可用 HLS 或 RTL | 控制不重，但状态多 |

### 5.2 不建议第一版纯 HLS 硬写的部分

| 模块 | 建议 |
|---|---|
| PCIe / DMA / HBM controller | 用平台 IP |
| 大 FFT | 优先用 vendor FFT IP 或已有 FFT block |
| 完整 `cdiaghg` eigensolver | 第一版先定义接口，逐步实现 dense block |
| 完整 SCF / QE 控制 | 留在 Host CPU |
| 复杂异常路径 / I/O | 留在 Host CPU |

### 5.3 推荐实现方式

```text
不要写：
  one_big_qe_scf_kernel()

应该写：
  hls_hpsi_vector_engine()
  hls_projector_reduction_engine()
  hls_overlap_gram_engine()
  hls_residual_update_engine()
  hls_sum_band_density_engine()
  hls_kpoint_scheduler_or_fsm()

再通过：
  HBM buffers
  streaming interfaces
  descriptor queues
  barrier/status registers

组成完整数据流。
```

## 6. 第一版原型范围

为了回答“FPGA 到底有没有机会比 GPU 快”，第一版不应试图跑完整 QE。更合理的原型是：

```text
固定一个 SCF 轮的 V_eff、β、D、ψ_t
提交多个 k 点
FPGA 执行：
  k 点队列
  Hψ
  projector
  overlap
  update / residual
  partial density
  cross-k density reduction
输出：
  residual summary
  ρ_out 或 partial ρ_out
```

第一版可以把 `cdiaghg` 做成以下之一：

| 方案 | 说明 |
|---|---|
| 接口占位 + CPU/GPU 回调 | 最快验证 k 点流水和数据驻留 |
| 小矩阵 dense block | 只覆盖固定小规模子空间 |
| HLS dense eigensolver 原型 | 风险较高，适合第二阶段 |

第一版必须保留的特征是：

```text
多 k 点任务队列
FPGA/HBM 中间数据驻留
Hψ / overlap / density 的连续数据流
跨 k 点 density reduction barrier
```

否则就无法体现 FPGA 相对 GPU 的潜在差异。

## 7. 不同负载需要调整的结构旋钮

| 负载类型 | 主要变化 | 需要调整的 FPGA 结构 |
|---|---|---|
| strained SiGe/Ge | k 点多、states 小 | 增加 k 点队列并发，减小单 k dense block |
| bulk TiN | k 点多，`cdiaghg` 明显 | k 点流水 + dense block 更强 |
| HfO2 氧空位 | states 多，`c_bands` 占比高 | overlap / cdiaghg / Davidson 容量更强 |
| Si/HfO2 | FFT 网格大，Hf/O projector 明显 | Vloc FFT 通道 + projector/newd 通道更强 |
| TiN/HfO2 | Hψ、overlap、update、density/newd 都重 | 均衡型完整配置 |
| Si/SiO2 | SCF 轮数放大，density/newd 明显 | 强化 density/newd，但未收敛样本只作负载形态 |

这些负载不需要换掉整张计算图。它们需要改变的是：

```text
k 点队列深度
Hψ engine 数量
FFT / Vloc 通道数
projector reduction lane 数
overlap / Gram 矩阵容量
cdiaghg dense block 容量
density accumulator 数量
HBM bank 分配
局部控制核的任务调度策略
```

## 8. 架构边界

已明确：

- workload1 的大计算图基本稳定；
- k 点在同一 SCF 轮的 band 求解阶段基本独立；
- k 点最终必须在 `sum_band` 汇总成全局 `ρ_out`；
- FPGA 上可以放小控制核或 FSM 来管理局部复杂流程；
- HLS 适合做规则数据通路和第一版原型。

未证明：

- FPGA 比 GPU 快；
- 哪个模块能达到最终频率；
- 哪个配置能满足资源；
- 完整 full-SCF 端到端收益；
- `cdiaghg` 是否应完整搬到 FPGA。

