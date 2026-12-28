# R4.0 回放与基线报告

日期：2026-12-28  
稳定基线：`07472e2b`（feat/great-river-network）  
R4.0 运行目录：`BuildTemp/R4-runs/20261228-R4.0/`

本次 R4.0 没有改动任何 `BuildTemp` 原有资料；A/B 原始输入、R3 图册和
`BuildTemp/R4lab` 都保持原样，并把 A/B 输入复制到运行目录的 `inputs/` 下。
输入、lab.exe、日志与关键产物的 SHA-256 均在运行目录 `manifest.json`。

## 1. 编译与回放方式

- 工具链：VS 2022 Community 17.5.1，x64 开发者环境；`/std:c++17 /EHsc /O2 /utf-8`。
- 编译命令日志：`logs/build_lab.log`；lab.exe SHA-256：
  `948191b65b9b810874d68e02458d8c9aa00ec101640ed3ecf8353f8c3d1a6fc9`。
- 两局真实输入来自 `BuildTemp/river-network-20261228-152724`（A）和
  `BuildTemp/river-network-20261228-173657`（B）；每组包含
  `river-snapshot-latest.json/.bin` 和 `stock-river-3.txt`。
- `replay_stock.py` 已改为每个模式在独立目录运行 lab 副本，避免
  `WriteRiverSnapshot` 按 exe 路径写文件时 mode 0/1 互相覆盖；两模式均保存
  独立日志与 `river-snapshot-latest.*`。
- 所有输出都在新目录 `BuildTemp/R4-runs/20261228-R4.0/`，没有写入旧的
  `BuildTemp/R4lab`。

## 2. R3 基线复现

下表为本轮实际回放结果（`runs/<id>/mode1` 为统一模式；mode0 为
`SP_UNIFIED_RIVERS=0` 回退模式）：

| 指标 | 文档 R3 基线 A/B | 本轮 A (`152724`) | 本轮 B (`173657`) |
|---|---:|---:|---:|
| 大河格附近有水面顶点 | 29/29、43/43 | 29/29 | 43/43 |
| 原版细河实际共享边接点 | 8/8、9/9 | 8/8 | 9/9 |
| 湖海接口 | 5、4 | 5（front 1 + back 4） | 4（front 0 + back 4） |
| 主干与支流共享边 | 45、36 | 45 | 36 |
| 最大生成三角形面积 | 18.73、19.31 | 18.73 | 19.31 |
| 模式 0 退出码 | 0 | 0 | 0 |
| 模式 1 退出码 | 0 | 0 | 0 |

两局统一模式的核心日志：

```text
A: unified=1 docks=8 front=8 back=0 tails=1 flips=7 forks=0 patches=5
   shared edges=8 / 8 docks
   shared bank edges=45 max generated area=18.73
B: unified=1 docks=9 front=9 back=0 tails=0 flips=9 forks=0 patches=4
   shared edges=9 / 9 docks
   shared bank edges=36 max generated area=19.31
```

17 个细河接点通过 `shared edges` 与逐 dock 统计核对；`network_report.py`
通过附近顶点初筛，两局均报告 `missing: []`。它不能证明水面完整覆盖，后续
R4.1/R4.9 仍以网格与叠图检查为准。

时序（同机、本轮）：

| 项目 | A | B |
|---|---:|---:|
| plan+mesh | 1.4 ms | 1.7 ms |
| carve | 44.2 ms | 82.1 ms |
| 其余阶段（含 stock 平面/合并） | 合计约 1 ms 级 | 合计约 1 ms 级 |

文档给出的离线雕刻同机参考为 40～80 ms，本轮结果落在该范围。

## 3. 合成场景

场景均在新目录运行、退出码全部为 0：

`isthmus`、`singlelake`、`twolakes`、`trough`、`network`、`lake`、
`all`、`source`、`none`、`two`、`mid1`、`mid2`。

每次运行的 stdout/stderr、场景 JSON、网格/地形/元数据导出都在
`BuildTemp/R4-runs/20261228-R4.0/scenarios/`；`network` 场景的快照为
`meshStage=final`，其余场景输出也含 `_mesh.bin/_meta.txt` 等图册元数据。

## 4. 数据依赖与 R3 的问题定位

以下为 `07472e2b` 基线（R3）的调用关系，R4.1 的改造以此为依据：

```mermaid
flowchart TD
  IN["inputs: plot table + bankTerrain + stock river + pre-carve height grid"] --> BP["BuildPaths (topology, centreline, water Z)"]
  BP --> BM["BuildMesh (generated water ribbon)"]
  BP --> BD["BuildBankDecals (before carve)"]
  BP --> CC["CarveChannel (mutates terrain + materials)"]
  BP --> WS["WriteRiverSnapshot (repeats BuildPaths)"]
  BP --> SP["PaintLakeShore (lab usage)"]
  BM --> AS["AppendStockThinRiverMesh (AFTER carve: XY + UV + index + height)"]
  CC --> AS
  AS --> CW["ClipWideJoins (after stock stitch)"]
  CW --> FM["final mesh -> setGreatRiverMesh"]
  WS --> FM
  CC --> OR["m_riverOriginal keeps pre-carve heights/materials for live edits"]
```

关键问题（R4.1 的输入）：

1. `BuildPaths` 在 `BuildMesh`、`BuildBankDecals`、`CarveChannel`、
   `WriteRiverSnapshot` 中分别重算；水位、中心线、汇流权重、贴花范围和
   河床范围没有一份共享快照。
2. 水面先生成，贴花和河床随后各自计算；之后
   `AppendStockThinRiverMesh` 还会改变局部顶点、索引、UV 和连接轮廓，
   使“水面 / 贴花 / 河床”可能引用不同的局部几何。
3. `AppendStockThinRiverMesh` 把平面缝合（XY/UV/索引/耳切）与最终高度
   修正混在一起；雕刻前无法冻结最终 XY/拓扑。
4. 快照在 R3 已改为最终 mesh 用 `meshTag` 单独发布，但计划路径仍会在
   `WriteRiverSnapshot` 里重新 `BuildPaths`；R4.1 改为直接写同一个 plan。

## 5. R4.0 工具与产物

- `r4_0_baseline.py`：输入冻结/哈希、lab 编译、两局回放、合成场景、
  manifest 与日志。
- `replay_stock.py`：保留原用法，并新增 `--out-dir` / `--modes`，按 mode
  隔离运行和快照。
- `r4_overlay.py`：同一区域的水面三角形、原版细河、接缝、贴花、plan
  中心线和六边形格线叠图。
- 图册元数据出口：R4.0 已核对旧 `atlas.h` 需要的
  base / stock 顶点数 / stem 范围 / 每路径标志；正式 lab 运行目录出口
  （`river-meta.txt`、世界坐标 `river-decals.json`）随 R4.1 的 lab 回放
  改造落地，见 `R4_1_REPORT.md`，不再写固定路径 `BuildTemp/atlas_meta.txt`。
- `R4_VISUAL_CASES.md`：V1–V4 截图用例及当前可得的数据/待补数据。

## 6. 结论

R4.0 已复现 R3 的两局真实回放与全部合成场景，基线数值与交接文档一致。
可以进入 R4.1；任何 R4.1 改动都以本目录的 manifest 和日志作为对照。
