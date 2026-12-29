# R5 阶段 2 报告：最终水边净空与外侧穿出修复

日期：2026-12-29  
代码基线：`118b0349`（阶段 1）+ 本阶段水边净空后处理  
实机回放：`BuildTemp/RiverScene/stage2-clearance/replay/mode1/`  
回归目录：`BuildTemp/RiverScene/stage2-clearance/regression/`  
构建目录：`BuildTemp/RiverScene/stage2-clearance-server/`

## 1. 目标

阶段 1 中心线拉近后，实机地图的 3 个 `EDGE_ONLY_SUSPECT` 全部消失，但 `(92,40)` 仍有 3 个 0.25 世界单位细网格采样穿出，最差 `-0.1545`，位置约 `(1779, 23.25)`，属于邻格 `(91,40)` 的外侧 alpha 边缘。

阶段 2 先处理这一类最终水边穿出，不改变水面网格、中心线和共享边。

## 2. 改动

`srv_greatriver.h` 新增 `LowerWaterEdgePokes`：

- 输入是最终生成/混合水面 mesh、生成顶点数、地形高度场；
- 只处理至少包含一个生成顶点的三角形，跳过纯 stock 细河三角形；
- 在三角形内部按最终水面三角形做双线性/重心采样；
- 只对仍高于最终水面 `kCarveUnderSurface + 0.04` 的地面采样做局部降低；
- 降低后的高度不低于 `waterZ + kCarveFloorLift` 的安全下限；
- 运行时同时写入 `m_riverOriginal`，保证恢复/回滚逻辑仍能追踪原始高度；
- 不修改水面顶点、索引、UV 或共享边。

接入位置：

- lab：`stock_replay.h`，在 `CarveChannel` 之后、`LiftStockVertices` / 最终快照之前；
- 运行时：`srv_render_scene.cpp`，在 `CarveChannel` 之后、`applyField` 之前。

## 3. 结果

### 3.1 实机地图

`LowerWaterEdgePokes` 在 live 回放中降低 **240 个地面采样**。

局部 0.25 世界单位探测：

| 格 | 阶段 1 穿出 | 阶段 2 穿出 | 最小净空 |
|---|---:|---:|---:|
| `(92,40)` | 3（-0.1545） | **0** | **+0.0522** |
| `(87,55)` | 0 | 0 | +0.0879 |
| `(45,55)` | 0 | 0 | +0.0881 |
| `(87,51)` | 0 | 0 | +0.0666 |
| `(91,33)` | 0 | 0 | +0.0755 |

逐格阶段 0 指标（`r5_scene_preview.py`）：

- 当前实机地图 26 个大河格：`EDGE_ONLY_SUSPECT` 仍为 **0**；
- 三个目标格主水面占比仍为 17.57% / 17.57% / 17.60%，中心距 0；
- 无 `STOCK_NOT_MAIN`、`NO_WATER`。

### 3.2 A/B 与回归

- A/B 两局 mode 0/1 通过；
- 12 个合成场景全部 `rc=0`；
- 细河共享边：A `8/8`、B `9/9`；
- 共享岸边：A 34、B 34；最大生成面积：A 19.41、B 20.70；与阶段 1 一致；
- `r4_verify`：A/B 负面积 0、非有限值 0、混合接缝穿出 0、全图质心穿出 0；
- A/B 逐格标记仍只有 `CENTERLINE_OUTSIDE`：A `(21,50)`、B `(112,59)`，属于端点/邻格提示，留到阶段 2 的最终外岸/端点处理；
- 当前实机地图与 A/B 的 `EDGE_ONLY_SUSPECT` 均为 0。

阶段 2 图：

- `BuildTemp/RiverScene/stage2-clearance/poke_92_40_before_after.png`：`(92,40)` 原穿出点的局部放大前后对照；红圈为阶段 1 的 3 个穿出点，绿圈为阶段 2 同位置（无穿出）。
- `BuildTemp/RiverScene/stage2-clearance/out/scene_<case>_bed_depth.png`：左图为地面高度云图 + 0.5 世界单位等高线，右图为最终水面下的河床深度/净空云图（`waterZ - ground`）+ 0.25 等高线；带数值色标和水深中位数。`(92,40)` 的水深中位数约 0.89，`(87,55)` 也可用同图检查河床/岸坡过渡。
- `BuildTemp/RiverScene/stage2-clearance/out/scene_87_55_*`
- `BuildTemp/RiverScene/stage2-clearance/out/scene_87_51_*`
- `BuildTemp/RiverScene/stage2-clearance/out/scene_91_33_*`
- `BuildTemp/RiverScene/stage2-clearance/out/scene_92_40_*`

## 4. 边界

本阶段只做了“最终水边净空”，还没有完成完整的 bank-distance 河床/自然岸坡剖面，也没有处理：

- A `(21,50)`、B `(112,59)` 的 `CENTERLINE_OUTSIDE` 端点提示；
- 全河 bank-distance 浅滩、内外弯不对称和地貌化岸坡；
- 岸边贴花与水线的最终统一；
- 装饰/沙洲空间布局；
- 整船占用与通航走廊。

本阶段未部署，实机观感仍需后续同机位截图确认。

## 5. 生产构建

`BuildTemp/RiverScene/stage2-clearance-server/bin/server.exe` 构建成功，
SHA-256 `0EF1F2C1F30194CD25C1DEA8084EF26711B144C50DF08B4A7221FC13C03192D3`。
2026-12-29 20:07:23 游戏未运行时已部署到 v72 的 SP64 目录：

- 新 `server.exe`：`0EF1F2C1F30194CD25C1DEA8084EF26711B144C50DF08B4A7221FC13C03192D3`
- 旧版备份：`server.exe.bak_stage2_20261229_200723`
  （`97EC59949216FB11E5ED65F93E01660922419D8302F1A7404F46D49AB9CBD56F`）
