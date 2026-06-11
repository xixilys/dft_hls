# QE 负载 1 计算图与实测热点

本目录当前只保留负载 1：QE 基态 SCF / 能带类型计算的计算图、IC 代表性输入和 GPU QE 实测热点分析。

## 保留文件

| 文件 | 作用 |
|---|---|
| `workload_1_ground_state_band_summary.md` | 负载 1 的计算流程、节点和依赖说明 |
| `workload_1_ground_state_band_overview_readable.dot` | 负载 1 骨架计算图，推荐用 VS Code Graphviz Interactive Preview 查看 |
| `workload_1_ground_state_band_overview_readable.svg` | 骨架图的 SVG 渲染结果 |
| `workload_1_c_bands_expanded.dot` | `c_bands` 热点展开图，按 `electrons → c_bands → cegterg → h_psi` 计时父子层级显示计算图节点 |
| `workload_1_c_bands_expanded.svg` | `c_bands` 展开图的 SVG 渲染结果 |
| `workload_1_ic_representative_hotspot_analysis.md` | TiN 金属栅和 HfO2 high-k 两个 IC 代表性负载的 GPU QE 实测热点分析 |
| `workload_1_ic_production_motif_hotspot_analysis.md` | Si/SiO2、Si/HfO2、HfO2 氧空位、TiN/HfO2、strained SiGe/Ge 五类生产 IC motif 缩小实测热点分析 |
| `workload_1_fpga_architecture_mapping.md` | 基于计算图和实测热点的 workload 1 组合式 FPGA 架构映射分析 |
| `workload_1_fpga_architecture_mapping.dot` | workload 1 组合式 FPGA 架构映射图，推荐用 VS Code Graphviz Interactive Preview 查看 |
| `workload_1_fpga_architecture_mapping.svg` | 架构映射图的 SVG 渲染结果 |
| `workload_1_fpga_full_architecture_dataflow.md` | workload 1 的 CPU/PCIe/FPGA/HBM 完整架构与数据流设计，包含 HLS 使用边界 |
| `workload_1_fpga_full_architecture.dot` | CPU + PCIe + FPGA/HBM 的完整架构图 |
| `workload_1_fpga_full_architecture.svg` | 完整架构图的 SVG 渲染结果 |
| `workload_1_kpoint_pipeline_dataflow.dot` | 同一 SCF 轮内多 k 点流水线和跨 k 点归约图 |
| `workload_1_kpoint_pipeline_dataflow.svg` | k 点流水线图的 SVG 渲染结果 |
| `ic_workload_inputs/tin_metal_gate_scf.in` | TiN 金属栅 SCF 输入 deck |
| `ic_workload_inputs/hfo2_highk_fluorite_scf.in` | HfO2 high-k SCF 输入 deck |
| `ic_workload_inputs/si_sio2_interface_scf.in` | Si/SiO2 界面缩小 SCF 输入 deck |
| `ic_workload_inputs/si_hfo2_interface_scf.in` | Si/HfO2 界面缩小 SCF 输入 deck |
| `ic_workload_inputs/hfo2_oxygen_vacancy_scf.in` | HfO2 氧空位缺陷缩小 SCF 输入 deck |
| `ic_workload_inputs/tin_hfo2_interface_scf.in` | TiN/HfO2 金属栅界面缩小 SCF 输入 deck |
| `ic_workload_inputs/strained_sige_ge_channel_scf.in` | strained SiGe/Ge 沟道缩小 SCF 输入 deck |

## 图查看方式

在 VS Code Remote SSH 中打开 `.dot` 文件，然后执行：

```text
Graphviz: Open Preview to the Side
```

推荐阅读顺序：

1. `workload_1_ground_state_band_overview_readable.dot`
2. `workload_1_c_bands_expanded.dot`
3. `workload_1_fpga_architecture_mapping.dot`
4. `workload_1_fpga_full_architecture.dot`
5. `workload_1_kpoint_pipeline_dataflow.dot`
6. `workload_1_ic_representative_hotspot_analysis.md`
7. `workload_1_ic_production_motif_hotspot_analysis.md`
8. `workload_1_fpga_architecture_mapping.md`
9. `workload_1_fpga_full_architecture_dataflow.md`

注意：QE time report 中 `c_bands`、`cegterg`、`cdiaghg`、`h_psi` 等不是同级互斥计时项。热点分析文档按 stdout 的 `Called by ...` 父子层级组织，父子项不能相加。

## 实测数据位置

代表性 IC 负载的 3 次重复 GPU QE 运行结果位于：

```text
runs/qe_ic_workload1_representative_20260610T071804Z
```

其中汇总 JSON 为：

```text
runs/qe_ic_workload1_representative_20260610T071804Z/representative_hotspot_summary.json
```

生产 IC motif 缩小实测的 3 次重复 GPU QE 运行结果位于：

```text
runs/qe_ic_workload1_production_motifs_repeats_20260610T085729Z
```

其中汇总 JSON 为：

```text
runs/qe_ic_workload1_production_motifs_repeats_20260610T085729Z/production_motif_hotspot_summary.json
```
