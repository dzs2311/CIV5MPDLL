# R5 阶段 0 基线报告：当前最终网格离线图

日期：2026-12-29  
代码基线：`36d4f1ad`（R4.8a）  
输入回放：`BuildTemp/R4-runs/ship-diagnosis/replay/mode1/`  
源快照：`BuildTemp/R4-runs/ship-diagnosis/snapshot/river-snapshot-latest.json`（tag=3，meshTag=3465083303）  
回放快照：tag=1，meshTag=1（lab 回放文件自身的 tag）  
工具：`sp64/render/tools/greatriverlab/r5_scene_preview.py`

本阶段只读当前最终网格，不生成新几何、不改游戏、不部署。输出目录：

`BuildTemp/RiverScene/20261229-stage0/`

## 1. 已生成的基线图

每个案例都包含：

- `scene_<case>_water.png`：主水面（蓝）、混合接缝（黄）、原版细河（青）、最终外岸（白）、主中心线（洋红）、连接段中心线（橙）、六边形格线和异常格红框；
- `scene_<case>_terrain.png`：raw / restored / final 高度和 final 坡度四联图；
- `scene_<case>_alpha.png`：按 `river_alpha_new.dds` 的 uv1 采样，灰度越白越不透明；
- `scene_<case>_decals.png`：岸边贴花和装饰贴花的实际三角形覆盖；
- `scene_<case>_decor.png`：装饰层、全部船舶锚点（黄点）和示意整船占用（红框）；
- `scene_<case>_contact.png`：water / terrain / alpha / decals 四联对照；
- `scene_summary.json`、`tiles.csv`。

案例：

| 案例 | 用途 |
|---|---|
| `(87,55)` | 荒漠大河格、船舶和岸带 |
| `(87,51)` | 草原汇流 |
| `(91,33)` | 入海口汇流 |
| `(92,38)` | 普通细河/非大河格对照 |

A/B 全图指标另存：

- `BuildTemp/RiverScene/20261229-stage0-A/scene_summary.json`、`tiles.csv`；
- `BuildTemp/RiverScene/20261229-stage0-B/scene_summary.json`、`tiles.csv`。

## 2. 阶段 0 的机器检查

逐格使用 1.0 世界单位六边形栅格，区分生成主水面（gen/mixed）和 stock 细河；`main_water_share = 主水面面积 / 六边形面积`，`center_distance` 为格中心到主水面采样点的最近距离。

### 2.1 当前实机地图

- Great River 格：26
- `EDGE_ONLY_SUSPECT`：3 个

| 格 | 主水面占比 | 中心距 | 中心线在格内 | 标记 |
|---|---:|---:|---|---|
| `(87,55)` | 6.97% | 24.74 | 是 | `EDGE_ONLY_SUSPECT` |
| `(45,55)` | 6.97% | 24.74 | 是 | `EDGE_ONLY_SUSPECT` |
| `(92,40)` | 7.64% | 23.77 | 是 | `EDGE_ONLY_SUSPECT` |

`(87,55)` 正是用户截图中船舶所在的大河格；其主水面只沿六边形左侧一条窄带，中心到主水面约 24.74 世界单位。**阶段 0 已经能自动复现“大河格河流贴在边上”的问题。**

### 2.2 A/B 基线

| 地图 | Great River 格 | 标记 |
|---|---:|---|
| A（152724） | 29 | `(79,30)` `EDGE_ONLY_SUSPECT`（7.64%，中心距 23.77）；`(21,50)` `CENTERLINE_OUTSIDE`（13.58%，中心距 11.66） |
| B（173657） | 43 | `(112,59)` `CENTERLINE_OUTSIDE`（13.31%，中心距 8.94） |

`CENTERLINE_OUTSIDE` 是阶段 0 的保守提示：主水面可能已进入格内，但主中心线采样点没有落在该格；后续需要按连续河段而不是单格判断是否真的是异常。

## 3. 船舶基线

`scene_summary.json` 中 `(87,55)` 的示意船舶：

- 单位：`UNIT_ENTERPRISE`
- 游戏朝向 `facing=0`，对应 `yaw=150°`
- 锚点偏移：`dx=-28.373, dy=-6.047`，`z=11.287`
- 示意船身：30 × 9 世界单位，`schematic=true`

锚点由当前生成三角形重算，和 C++ `BuildShipAnchors` 的选点规则一致；船身尺寸是阶段 0 的示意值，不代表最终船型尺寸。`decor` 图把整船占用与装饰/水面画在一起，便于检查“锚点在水面内但船身跨岸”的情况。

## 4. 限制

1. 阶段 0 只画当前最终网格，没有生成新河道，因此图中的 `EDGE_ONLY_SUSPECT` 是**问题清单**，不是修复结果。
2. `alpha` 图使用全局 `river_alpha_new.dds` 的 uv1 采样；R4.6 局部 inlet atlas 未由当前 lab 导出，阶段 0 不把它画成已有结果。
3. 船身占用是示意矩形；正式阶段 5 需要读取真实模型尺寸、朝向和整船碰撞。
4. 逐格指标是诊断阈值（`main_water_share < 0.08 且 center_distance > 20`），不是最终验收标准。
5. 没有修改 `sp64/server/src/render/srv_greatriver.h` 的未提交改动；本阶段只新增离线工具和报告。

## 5. 下一步

按 `RIVER_SCENE_PLAN.md` 进入阶段 1：

1. 先针对 `(87,55)`、`(45,55)`、`(92,40)` 三个 `EDGE_ONLY_SUSPECT` 格，检查中心线/断面为什么把主水面放在格边；
2. 统一中心线与最终外岸，重新生成同坐标的 `scene_*_water.png`；
3. 目标：这三个格的主水面真实进入格内，同时保留原版细河和共享边，不出现新的重叠或穿出；
4. 阶段 1 没有同坐标前后图和指标对比前，不进入河床/贴花/装饰阶段。
