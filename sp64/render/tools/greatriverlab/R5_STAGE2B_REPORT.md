# R5 阶段 2B 报告：连续河床与自然岸坡（bank-distance 剖面）

日期：2026-12-29  
代码基线：`04095723`（阶段 2 部署记录）+ 本阶段几何改动  
实机回放：`BuildTemp/RiverScene/stage2b-terrain/replay/mode1/`  
回归目录：`BuildTemp/RiverScene/stage2b-terrain/regression/`  
构建目录：`BuildTemp/RiverScene/stage2b-terrain-server/`  
对比基线：`BuildTemp/RiverScene/stage2-clearance/replay/mode1/`

本阶段只做**模型/几何**：河床深度、岸坡宽度与坡度剖面。没有改水面 alpha 图集、岸边贴花、装饰或任何贴图/材质层。

## 1. 改动

### 1.1 内外弯岸坡宽度（`srv_greatriver.h`）

- 新增常量 `kBankOuterBase = 15.0f`、`kBankBendSlope = 0.35f`；
- `CarveChannel` 的 `outer` 岸坡 reach 由固定 `15` 改为：

```text
reach = 15 * terrainFactor * (1 +/- 0.35 * bend)
```

- `bend > 0` 表示左岸在内弯：左岸（+normal）岸坡加宽、右岸收窄；
- `bend < 0` 表示右岸在内弯：右岸加宽、左岸收窄；
- 只在 pass 1 的外坡三角形上生效，河床核心区、共享边、水面网格不变。

### 1.2 河床深度不对称（`LowerBed`）

- 新增常量 `kBedBendAsym = 0.45f`；
- 河床中心 bump 乘上 `clamp(1 - 0.45 * across * bend, 0.35, 1.8)`：
  - 外弯（`across * bend < 0`）更深，模拟冲刷；
  - 内弯（`across * bend > 0`）更浅，模拟浅滩/沉积；
- 只影响河床中心 bump；岸线、水线、水面网格和 bank edge 不变；
- `LowerBed` 新增 `bend`/`across` 默认参数，保持兼容。

### 1.3 按地貌区分岸坡陡缓（`TerrainBankFactor`）

`TerrainTypes` 0/1/2 分别对应草原/平原/荒漠，岸坡 reach 乘数：

| 地貌 | terrain id | 乘数 | 效果 |
|---|---:|---:|---|
| 草原 | 0 | 1.15 | 更宽、更缓的岸坡 |
| 平原 | 1 | 1.00 | 中性 |
| 荒漠 | 2 | 0.82 | 更窄、更陡的岸坡 |

地貌取自 `recs[...].terrain`，在 `CarveChannel` 内按 Great River 格行主序建表，通过 `ContainingGreatTile` 匹配到河段所在格。当前实机地图 26 个大河格：草原 12、平原 8、荒漠 6。

## 2. 结果

### 2.1 实机地图

阶段 2B 最终地形与阶段 2 对比：

- 全图最终地形变化 **70,356** 个采样，delta `-1.010 .. +0.802`，均值 `+0.029` 世界单位；
- 重点格（1.0 世界单位网格、格内统计）：

| 格 | terrain | 变化采样 | delta 范围 |
|---|---:|---:|---|
| `(92,40)` | 0 草原 | 2056 / 3585 | `-0.220 .. +0.268` |
| `(87,55)` | 2 荒漠 | 1974 / 3585 | `-0.223 .. +0.334` |
| `(87,51)` | 2 荒漠 | 2336 / 3585 | `-0.205 .. +0.267` |
| `(91,33)` | 0 草原 | 1722 / 3585 | `-0.150 .. +0.074` |

`LowerWaterEdgePokes` 在 live 回放中降低 **250** 个地面采样（阶段 2 为 240）。

局部 0.25 世界单位探测：

| 格 | 穿出 | 最小净空 |
|---|---:|---:|
| `(92,40)` | 0 | +0.0522 |
| `(87,55)` | 0 | +0.0885 |
| `(87,51)` | 0 | +0.0688 |
| `(91,33)` | 0 | +0.0755 |

实机地图逐格指标（`r5_scene_preview.py`）：

- 26 个大河格：`EDGE_ONLY_SUSPECT`、`STOCK_NOT_MAIN`、`NO_WATER`、`CENTERLINE_OUTSIDE` 均为 **0**；
- 重点格主水面占比 / 中心距：`(92,40)` 17.60% / 0，`(87,55)` 17.57% / 0，`(87,51)` 31.52% / 0，`(91,33)` 39.47% / 0；
- 共享边 `7/7` docks，共享岸边 32，最大生成面积 21.19。

### 2.2 A/B 与合成场景回归

`BuildTemp/RiverScene/stage2b-terrain/regression/`：

- A `152724`：mode 0/1 通过，细河共享边 `8/8`，共享岸边 34，最大生成面积 19.41；
- B `173657`：mode 0/1 通过，细河共享边 `9/9`，共享岸边 34，最大生成面积 20.70；
- 12 个合成场景全部 `rc=0`；
- `r4_verify.py`：A/B 负面积 0、非有限值 0、全图质心穿出 0；
  - A 最小净空 +0.0734，B 最小净空 +0.0083（与阶段 2 相同）；
- 与阶段 2 相比，A/B 共享边、共享岸边和最大生成面积均无回归。

### 2.3 岸坡剖面

`scene_<case>_bank_profile.png` 取格中心附近弯道最强的一条断面，横轴为距中心线的横向距离（`+` 左岸 / `-` 右岸），纵轴为高度 z；棕线是最终地面，蓝线/蓝面是最终水面与水体。

- `(92,40)`：断面中心 `(1822.3, -0.3)`，`bend=-1.00`，半宽 L/R `4.7/4.7`，水深 min/median/max `0.04/0.89/0.89`；
  - 左岸（+normal，外弯）约 10 个世界单位内抬升约 0.6，较陡；
  - 右岸（-normal，内弯）约 25 个世界单位缓慢抬升，较缓；
- `(87,55)`：断面中心 `(1534.3, 831.1)`，`bend=-1.00`，半宽 L/R `4.7/4.7`，水深 min/median/max `0.04/0.89/0.89`；
  - 外弯侧陡、内弯侧缓，与 bend 方向一致；该格为荒漠地貌（terrain 2）。

> 说明：剖面工具的 bend 是离线按 ±10 个路径站点估算的显示值；与运行时 `BuildSections` 的固定 12 世界单位弯道度量口径接近，用于诊断，不作为运行时数值。

## 3. 图件

目录：`BuildTemp/RiverScene/stage2b-terrain/`

- 岸坡剖面：
  - `out/scene_92_40_bank_profile.png`
  - `out/scene_87_55_bank_profile.png`
  - `out/scene_87_51_bank_profile.png`
  - `out/scene_91_33_bank_profile.png`
- bank-distance 有符号距离场（蓝=水内、棕=陆地、白 0 线=最终岸线、等高线每 5 世界单位）：
  - `out/scene_92_40_bank_distance.png`
  - `out/scene_87_55_bank_distance.png`
  - `out/scene_87_51_bank_distance.png`
  - `out/scene_91_33_bank_distance.png`
- 地形高度 + 河床深度/净空云图：
  - `out/scene_92_40_bed_depth.png`
  - `out/scene_87_55_bed_depth.png`
  - `out/scene_87_51_bed_depth.png`
  - `out/scene_91_33_bed_depth.png`
- 阶段 2 → 2B 地形差异（蓝=降低/更深，橙=抬高/更浅）：
  - `diff/diff_92_40.png`
  - `diff/diff_87_55.png`
  - `diff/diff_87_51.png`
  - `diff/diff_91_33.png`
- 原有水面、地形、alpha、贴花、装饰、接触图已重新生成到 `out/`；
- 逐格指标：`out/scene_summary.json`、`out/tiles.csv`。

## 4. 边界与后续

本阶段完成的是**几何剖面**：

- 内外弯岸坡宽度不对称；
- 内外弯河床深度不对称；
- 草原/平原/荒漠岸坡陡缓差异；
- bank-distance、河床深度、岸坡剖面和地形差异图。

尚未处理：

- A `(21,50)`、B `(112,59)` 的 `CENTERLINE_OUTSIDE` 端点/邻格提示；
- 水面 alpha 图集、岸边贴花与最终水线的统一（阶段 3）；
- 装饰、沙洲空间布局（阶段 4）；
- 船舶整船占用、朝向和通航走廊（阶段 5）；
- 实机同机位截图验收。

## 5. 生产构建

`BuildTemp/RiverScene/stage2b-terrain-server/bin/server.exe` 构建成功，SHA-256 `B721B391EB742C8ACDCB269C16EC657ABE78DB3A87349C40BCA169BA43B7DA14`。

2026-12-29 20:19:28 游戏未运行时已部署到 v72 的 SP64 目录：

- 新 `server.exe`：`B721B391EB742C8ACDCB269C16EC657ABE78DB3A87349C40BCA169BA43B7DA14`
- 旧版备份（阶段 2）：`server.exe.bak_stage2b_20261229_201928`
  （`0EF1F2C1F30194CD25C1DEA8084EF26711B144C50DF08B4A7221FC13C03192D3`）
