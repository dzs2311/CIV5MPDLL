# R4.1 统一最终几何报告

日期：2026-12-28  
代码基线：`07472e2b` + 本阶段工作区改动  
最终回归运行目录：`BuildTemp/R4-runs/20261228-R4.1/`  
服务端构建目录：`BuildTemp/R4-runs/20261228-R4.1-server/`

## 1. 本阶段改动

### 1.1 单一 RiverPlan

`srv_greatriver.h` 新增：

- `RiverPlan`：保存排序后的 `paths`、stock docks、每个 path 的冻结
  `sections`、汇流岸权重、connectors、main stations、stems 与 ribbon 起点。
- `BuildRiverPlan`：一次调用 `BuildPaths`，随后一次性生成所有
  `BankSection` 与 `JunctionBankWeights`。水位 `surfaceZ` 和路径中心线来自
  **塑形前地形**。
- `BuildMeshFromPlan`：由 plan 构建水面网格，并填写 ribbon/stem 范围。
- `SyncPlanSectionsFromMesh`：在统一模式完成
  `AppendStockThinRiverMesh` 平面缝合 + `ClipWideJoins` 后，从冻结的最终
  水面 mesh 回写各截面中心、法线、宽度和左右岸端点（沿程坐标、水位、
  bend 和路径标志保持不变），再把回写后的 plan 交给贴花、河床和快照。

`BuildBankDecals`、`CarveChannel`、`WriteRiverSnapshot` 都新增接收
`const RiverPlan&` 的入口；旧的“内部再 BuildPaths”签名保留为兼容包装，
离线旧工具仍可调用。生产路径 `srv_render_scene.cpp` 只求解一次 plan。

快照 JSON 的每个截面向量在原有 6 个字段后追加
`normal.x, normal.y, leftHalf, rightHalf`，并写入
`planStage=frozenPreCarve`；现有按索引读取的脚本保持兼容。

### 1.2 原版细河的平面缝合与高度修正拆分

- `AppendStockThinRiverMesh` 新增 `StockLift*` 和 `liftHeights`：
  - 平面阶段完成 cap/tail 匹配、XY、UV、索引、叉口重接、耳切补洞和
    cap 收窄；
  - `liftHeights=false` 时只冻结平面/UV/索引，不读取当前地面高度；
- 新增 `LiftStockVertices`：塑形完成并 `applyField` 后，只对带有 dock fade
  的原版顶点做 Z 抬升；
- 运行时统一模式顺序：
  1. `BuildRiverPlan` → `BuildMeshFromPlan`；
  2. `AppendStockThinRiverMesh(..., liftHeights=false)` + `ClipWideJoins`；
  3. `SyncPlanSectionsFromMesh`；
  4. 写预塑形快照；
  5. `BuildBankDecals(plan)` → `CarveChannel(plan)` → `applyField`；
  6. `LiftStockVertices`；
  7. `WriteFinalRiverMesh(meshTag)` → `setGreatRiverMesh`。
- `SP_UNIFIED_RIVERS=0` 的回退路径仍走 `BuildWeldedRiverMesh`，两局均通过
  mode 0 回放；它的 weld 仍保留旧实现，未强行并入本次平面拆分。

### 1.3 测试与工具

- `stock_replay.h`：R4.1 的 lab 回放改为与运行时相同的
  plan → 平面缝合/裁剪 → carve → lift 顺序；新增“平面冻结”断言：
  lift 前后顶点数、索引缓冲以及非 stock 顶点的全部属性必须逐字节相等，
  stock 顶点只允许 Z 变化。
- `stock_replay.h` 输出 `river-meta.txt`（base/stock/stem + 每路径标志）、
  `river-decals.json`（世界坐标贴花三角形）和
  `river-terrain-final.bin`（全样本分辨率塑形后地面），供 R4.1 验证。
- 新增 `r4_verify.py`：检查水面拓扑、plan 岸端与最终 mesh 的共享 XY、
  生成顶点水位、水面三角形中心是否被地面穿出、贴花三角形是否进入水面/
  靠近任意中心线。
- 新增 `r4_overlay.py`：输出同一区域的水面、原版细河、接缝、贴花、plan
  中心线和六边形格线叠图。

## 2. 运行时构建

增量构建 `server.exe` 成功（VS 2022 17.5.1 + 仓库现有 deps，17 s）：

`BuildTemp/R4-runs/20261228-R4.1-server/bin/server.exe`  
SHA-256：`995ff7030c58de94f6bd2eb16741306e537d9c08fa361db9119db9ac906e2ee0`

## 3. 回归结果

### 3.1 两局真实回放

最终 `BuildTemp/R4-runs/20261228-R4.1` 与 R4.0 基线对比：

| 指标 | A | B | 与 R4.0 是否一致 |
|---|---:|---:|---|
| mode 0 退出码 | 0 | 0 | 是 |
| mode 1 退出码 | 0 | 0 | 是 |
| 大河格附近水面顶点 | 29/29 | 43/43 | 是 |
| 原版细河共享边 | 8/8 docks | 9/9 docks | 是 |
| 主干与支流共享边 | 45 | 36 | 是 |
| 最大生成三角形面积 | 18.73 | 19.31 | 是 |
| 湖海接口 | front 1 + back 4 | front 0 + back 4 | 是 |

12 个合成场景退出码全部为 0；`network` 等场景产物未出现新失败。

分阶段耗时（同机）：

| 项目 | A | B |
|---|---:|---:|
| plan+mesh | 1.4 ms | 1.6 ms |
| planar-stock+clip | 0.8 ms | 0.7 ms |
| carve | 39.9 ms | 75.2 ms |
| lift+final | 0.1 ms | 0.1 ms |

### 3.2 平面冻结断言

两局统一模式均通过 `planar freeze OK`：

```text
A: planar freeze OK: stock z-only correction=21844
B: planar freeze OK: stock z-only correction=17834
```

即裁剪后的 XY、UV 和整个索引缓冲在塑形前后不变，只有 `influence`
覆盖的原版顶点在 Z 上被抬升。

### 3.3 几何校验（`r4_verify.py`）

| 检查 | A | B |
|---|---:|---:|
| 三角形数 | 24494 | 21412 |
| 负面积 / 非有限值 | 0 / 0 | 0 / 0 |
| 所有三角形最大面积 | 19.125 | 19.309 |
| 生成水面最大面积（由回放日志） | 18.73 | 19.31 |
| plan 岸端到最终 mesh 顶点距离（中位 / p95 / 最大） | 0.0004 / 0.0006 / 0.0008 | 0.0004 / 0.0006 / 0.0008 |
| 生成顶点水位误差（比较数 / 最大） | 7 / 0.1367 | 31 / 0.0019 |
| 生成水面三角形中心被地面穿出（阈值 -0.02） | 7 | 6 |
| 混合接缝三角形中心被穿出 | 0 | 0 |
| 贴花三角形数 | 5756 | 8022 |
| 贴花三角形中心在水面内 | 3172 | 4878 |
| 贴花三角形中心距任意中心线 < 2.5 | 371 | 350 |

说明：

- `shared_xy` 在 `SyncPlanSectionsFromMesh` 之后采样，因此数值很小是
  “由构造保证”的结果；它验证的是同步步骤确实把最终平面 mesh 的 bank
  端点写入了同一份 plan，而不是独立的几何证明。
- 贴花中心落在水面内是设计上的 inner underlap（贴花内缘压入水边以遮住
  接缝），不能单独判为缺陷；`near_centreline_2_5` 同时包含汇流处邻近其他
  支流中心线的合法贴花，仍需要 R4.5 用最终水域外轮廓/路径归属进一步筛选。
  R4.1 只把 plan/decal/bed 的数据来源统一，没有宣称已消除全部横向贴花。
- 生成水面中心仍有 7/6 个三角形中心低于地面（最大约 0.45/0.17 世界单位），
  属于需要 R4.4 进一步处理的局部台阶/外坡问题；本阶段未改河床公式。

## 4. 视觉用例进展

- **V2 (26,52)**：B 局可复现。R4.1 已让水面、贴花、河床和快照使用同一
  plan，并在平面缝合/裁剪后回写最终截面。新叠图：
  `BuildTemp/R4-runs/20261228-R4.1/overlays/V2_B_26_52_R4.1.png`。
  仍需实机确认浅色岸带和弯道衔接是否达到截图期望。
- **V1 (67,18)**、**V3 (113,59)**、**V4 (46,41)**：当前 A/B 快照与截图
  坐标/地表状态不完全一致（详见 `R4_VISUAL_CASES.md`），不能假装已修复。
  需要对应存档的 `river-snapshot-latest.json/.bin` + `stock-river-3.txt`，
  或实机调试导出；它们已登记为后续必验项，分别涉及旧谷/旧贴花清理
  （R4.4）和 biome-aware 河岸美术（R4.5）。

## 5. 尚未完成/未验证

- 未部署到运行中的 v72，未做实机截图/过回合验收；离线结果不能替代实机。
- 未完成 R4.2/R4.3 的河型、宽度、曲率调整。
- 未完成 R4.4 的两遍河床公式细化、旧谷/绿色残留全量清理。
- 未完成 R4.5–R4.7 的河岸美术、UV、内部横向贴花最终清理。
- `SP_UNIFIED_RIVERS=0` 仅验证退出码、拓扑/共享边指标；旧 weld 的 plan
  统一程度低于统一模式，需后续专门评估。
- `SyncPlanSectionsFromMesh` 从原始 ribbon 顶点槽读取最终平面 bank 位置；
  `ClipWideJoins` 裁剪后的可见边界与原始槽位在强汇流处可能仍有差异，
  这应是 R4.5 前的重点检查项。

## 6. R4.1c 追加：旧谷绿色材质残留的定向修复

为响应用户截图中的绿色残留（V1/V3），继续定位了 `CarveChannel` 旧谷恢复
的两个明确缺口：

1. 恢复循环原先只在 `hv >> 8 < normalByte` 的样本上恢复材质；旧冲积平原/
   旧细河材质落在正常地表高度时会被完全跳过。
2. 恢复循环原先只覆盖每个大河格内缩的直方图范围，而不是完整六边形；
   靠近六边形边缘的残留不会被任何地块处理。

修复内容：

- 每个地块恢复改为覆盖完整 Great River 六边形（hex 内部互斥，每个样本仍
  只归属一个格）；
- 额外统计“同时出现在该格旧谷中的材质”；
- 对正常高度样本，只清理 `matAtValley[material] >= 8` 的旧谷材质并恢复为
  `normalMat`，不触碰正常高地材质变化；
- `offline_lab` 的 `trough` 场景新增正常高度旧谷材质样本，输出
  `restored normal-height stain samples=2/2`，退出码 0；
- 两局真实回放与 12 个场景仍全部通过，核心指标不变：
  `8/8`、`9/9`、`45`、`36`、`18.73`、`19.31`；负面积/非有限值仍为 0。

本次最终回归目录为 `BuildTemp/R4-runs/20261228-R4.1c/`；同机 carve 时间
A 48.1 ms、B 99.8 ms（较 R4.1 的 39.9/75.2 ms 增加，来自完整六边形恢复
覆盖更多样本；已把两遍材质统计合并为一遍）。
含该修复的 `server.exe` 增量构建成功，SHA-256：
`5aa1fbc856a9f03cf71eadfc675083fc2425a9b16beeea595fb636dade0da346`。

## 7. 实机材质取证快照（供 V1/V3/V4 后续定位）

当前 A/B 快照只有高度，没有材质图，无法判断截图中的绿色斑块是旧谷材质、
地表正常变化还是贴花。现在补齐：

- 预塑形：`river-snapshot-latest.mat`（每 2 个样本一个 uint8，布局同
  `river-snapshot-latest.bin`）；
- 塑形后（运行时 `WriteFinalRiverSurface`）：
  `river-snapshot-latest.post.bin` 和 `river-snapshot-latest.post.mat`；
- `replay_stock.py` / `stock_replay.h` 支持可选 `.mat` 输入；旧 A/B 没有
  `.mat` 时行为不变；
- lab 在存在材质图时写出全分辨率 `river-terrain-final.mat`（每 2 个样本）。

最终回归（含上述输出）运行于 `BuildTemp/R4-runs/20261228-R4.1e/`：两局
核心指标仍为 `8/8`、`9/9`、`45`、`36`、`18.73`、`19.31`，12 个场景全部
退出码 0，trough 场景的 `restored normal-height stain samples=2/2` 通过。
最终 `server.exe` SHA-256：
`684e85122e5c4136966810b4e836435a68db18e1e2746302a20bdb3e9e0c4b34`。

这组文件用于让用户下一次实机复现 V1/V3/V4 时同时带回材质证据；没有这些
实机数据前，不对非 Great River 格的残渣做全局清理，也不改原版细河岸线。

边界：此修复只处理 Great River 格内的旧谷材质；如果 V1/V3 的截图实际位于
非大河格（当前 A/B 快照指向该可能性），仍需要对应存档快照并进入 R4.4 的
邻格保护/旧贴花专项，不能用全局清理代替。
