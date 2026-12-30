# R5 阶段 5A 报告：大河船舶锚点、朝向、缩放与运输船单艘

日期：2026-12-29  
工作分支：`r5-stage5-ships`（独立 worktree `D:\Civ5Projects\SP\MPDLL\.agents\worktrees\r5-stage5-ships`，从 `c72b71ec` 起；**主工作区和另一个 agent 的未提交改动未触碰**）  
状态：5A 代码已实现、lab/回归/编译通过；**未部署**，尚未做游戏内验收。5B 移动投影尚未开始。

## 1. 本阶段决定

- 不做 fit 自适应缩小；极限弯道允许轻微压岸（B）；
- 船型尺寸混合：模型包围盒量出默认 Length/Beam，数据库表可手调；
- 目标船宽 **16 世界单位**，自动缩放 `min(1, 16 / Beam)`，只缩小不放大；
- 手动 `SP64_GreatRiverShipScale` 优先于自动值；
- 同格多船沿用现状：共用锚点、允许重叠，不做 packing；
- 运输船只在大河上显示一艘（单成员 art row），普通海面仍是两艘；不限制船长；
- 5B 用 A 投影法，尚未实现；
- 只对大河负责，不检查沙洲/装饰。

## 2. 代码改动

### 2.1 锚点切线/可用宽度

- `sp64/render/include/c5r/heightfield/heightfield.h`：`RiverAnchor` 增加 `yaw`、`waterWidth`。
- `sp64/server/src/render/srv_greatriver.h`：
  - `BuildShipAnchors` 新增 `const RiverPlan& plan` 参数；
  - 用主河 `BankSection` 建 `ShipSite` 列表：`yaw = atan2(tangent.y, tangent.x) + 90°`（placement 约定，船头沿 local -y；与 `ShipsMoored` 的 `MooredSlot` 相同），`waterWidth = leftHalf + rightHalf`；
  - 每个锚点取最近 section 的 yaw/width。
- 调用方更新：`srv_render_scene.cpp`、`stock_replay.h`（lab）。

### 2.2 停泊船朝向

- `sp64/server/src/units/srv_units_core.cpp`：
  - 大河锚点命中后记录 `riverYaw`；
  - 通过 `UnitXform.heading/yaw` 把停泊船转到河道切线；即使没有启用任何 unit extra 也会应用；
  - 逻辑地块不变，只改绘制 root/heading；
  - 同格多船共用同一锚点/朝向（沿用重叠）。
- 未改 `ShipsMoored`；如果 `ShipsMoored` 选项开启且某大河格中心被判定为陆地，可能出现两套停泊逻辑，需在游戏内确认（见第 6 节）。

### 2.3 运输船单成员 art row（只在大河上）

- 新增 `(1) CIV5MPDLL/DB/GreatRiver/SP_GreatRiver_ArtDefines.xml`：
  - `ART_DEF_UNIT_SP_RIVER_TRANSPORT_GALLEY`（`ART_DEF_UNIT_MEMBER_GALLEY`, MemberCount 1）
  - `..._GALLEON`（`ART_DEF_UNIT_MEMBER_GALLEON`, 1）
  - `..._TRANSPORT`（`ART_DEF_UNIT_MEMBER_TRANSPORT`, 1）
  - `..._WAR_CANOE`（`ART_DEF_UNIT_MEMBER_U_POLYNESIAN_WAR_CANOE`, 1）
  - `..._LONGBOAT`（`ART_DEF_UNIT_MEMBER_U_DANISH_LONGBOAT`, 1）
- `(1) CIV5MPDLL/(1) CIV5MPDLL.civ5proj`：加入 Content 和 `OnModActivated / UpdateDatabase` Action。
- `srv_units_core.cpp`：在 `greatPlot`（该格 `riverAnchors` valid）且 `kFlagEmbarked` 时，把 `ui.art_row` 从原 GALLEY/GALLEON/TRANSPORT/WAR_CANOE/LONGBOAT 映射到对应单成员 row；普通海面保持原两成员 row。
- 注意：**部署/打包时必须让新 XML 进入 `.modinfo` 的 UpdateDatabase 列表**；当前 worktree 的 `.civ5proj` 已加，但主工作区/部署包尚未改。没有部署，所以还没在游戏内加载验证。

> 2026-12-30 12:06 修正：这份 XML 用的是 stock art 文件的 `<UnitArtInfos><UnitArtInfo>` schema，
> 引擎的 UpdateDatabase XML 序列化器要求 `<Row>`/`<Delete>`，实际报
> `'Row' or 'Delete' expected, got 'UnitArtInfo'` 并**一行也没有插入**；因此大河上的陆军单位
> 因 `art_row` 指向不存在的行而不显示船运模型。已改为 SQL（`SP_GreatRiver_ArtDefines.sql`）
> 并更新 `.civ5proj`/部署 `.modinfo`，详见 `R5_STAGE5_RIVER_TRANSPORT_ART_REPORT.md`。

### 2.4 自动缩放表与手动覆盖

- `sp64/server/src/units/srv_units_core.h` / `.cpp`：
  - `Lookups::greatRiverShipSize`：`UnitType -> (Length, Beam)`，从可选表 `SP64_GreatRiverShipSize` 读取；表缺失/行无效忽略。
- `sp64/server/src/units/srv_units_scene.h`：`UnitExtrasFrame::greatRiverShipSize`。
- `sp64/server/src/extras/units/srv_unit_great_river_scale.cpp`：
  - `ScaleFor`：先查 `SP64_GreatRiverShipScale` 手动行（优先）；否则按 `SP64_GreatRiverShipSize` 的 Beam 算 `min(optionDefault, 16/Beam)`，按 UnitType 缓存一次（`m_autoScale`，`unitTableGen` 变化时清空）；
  - 无 size 行时保持原 option default；
  - 进出大河 0.3s 缩放缓动不变。
- `(1) CIV5MPDLL/DB/NewTableChanges.sql`：
  - 新增 `SP64_GreatRiverShipSize(UnitType, Length, Beam)`；
  - 实测 stock 船模型（模型包围盒 × `ArtDefine_UnitMemberInfos.fScale`，含桨/桅杆）得到默认行：
    - `UNIT_TRIREME` 26.85 / 16.06
    - `UNIT_GALLEY` 24.48 / 15.04
    - `UNIT_GALLEON` 30.04 / 9.07
    - `UNIT_CARAVEL` 25.90 / 8.09
    - `UNIT_FRIGATE` 42.69 / 14.97
    - `UNIT_IRONCLAD` 38.51 / 11.02
    - `UNIT_BATTLESHIP` 54.27 / 9.86
    - `UNIT_CARRIER` 54.29 / 14.11
    - `UNIT_DESTROYER` 42.40 / 6.75
    - `UNIT_SUBMARINE` 35.93 / 5.14
    - `UNIT_NUCLEAR_SUBMARINE` 42.46 / 5.81
    - `UNIT_TRANSPORT` 40.98 / 10.21
  - 按目标 16：Trireme 自动约 0.996，其余默认行基本为 1.0；手动表可覆盖。
  - 模型包围盒含桨/桅杆，不是纯船体；后续可按船体系数再收窄。
  - 运输船（embarked 陆军）的 UnitType 是陆军类型，不在 ship size 表里；当前运输船缩放仍走 option default / 手动表，不自动按 GALLEY/GALLEON 模型缩放（其模型 Beam 约 15.0/9.1，目标 16 下本来也基本不缩）。

### 2.5 离线预览

- `sp64/render/tools/greatriverlab/r5_scene_preview.py`：
  - 新增 `nearest_main_section`、`render_ships`；
  - 每格输出 `scene_<case>_ships.png`：黄点=锚点，箭头=河道切线，蓝条=可用水面宽度，船体=示意 hull；
  - 当前示例：`--ship 87,55,30,9,0,UNIT_ENTERPRISE`。
- `stock_replay.h` 增加 `ship anchor ... yaw=... width=...` 日志输出，便于核对。

## 3. 结果

### 3.1 实机回放（lab）

- `BuildTemp/RiverScene/stage5a2/replay/mode1/`：
  - `river ship anchors 26/26`；
  - 水边净空 356 个采样（与阶段 2C 相同）；
  - 共享边 7/7 docks，共享岸边 34，最大生成面积 30.56（与阶段 2C 相同）；
  - 锚点宽度与阶段 2C 河宽一致（18.38–29.61）；关键格：
    - `(92,40)` yaw=0.380，width=18.39
    - `(87,55)` yaw=0.385，width=18.39
    - `(87,51)` yaw=1.047，width=20.07
    - `(91,33)` yaw=-0.530，width=29.61
- 预览图：`BuildTemp/RiverScene/stage5a/out/scene_87_55_ships.png`、`scene_92_40_ships.png`（阶段 5A 初版；后续可用新 yaw 更新）。

### 3.2 A/B 回归

`BuildTemp/RiverScene/stage5a/regression/`：

- A `152724`：mode 0/1 通过，细河共享边 8/8，共享岸边 34，最大面积 28.95；
- B `173657`：mode 0/1 通过，细河共享边 9/9，共享岸边 41，最大面积 31.74；
- 12 个合成场景全部 `rc=0`；
- `r4_verify.py`：A/B 负面积 0、非有限值 0、全图质心穿出 0，最小净空 +0.0022（与阶段 2C 相同）。

### 3.3 构建

- `BuildTemp/RiverScene/stage5a-server/bin/server.exe`：release 构建成功；
- SHA-256：`127FF5C9EE7A6EABEEE33BFDA8C8B51EE5C2E755F6283FC7D7522C20B67BBA68`（包含锚点 yaw/width、停泊 yaw、运输船单成员映射、自动缩放表与缓存；在最终 XML/表格行修改后重新构建）；
- 另单独编译通过：`srv_units_core.cpp`、`srv_unit_great_river_scale.cpp`、`srv_render_scene.cpp`。
- **未部署**；主工作区部署仍是阶段 2C `7DB210CA…`。

## 4. 关键文件/产物

- 代码：`sp64/render/include/c5r/heightfield/heightfield.h`、`sp64/server/src/render/srv_greatriver.h`、`srv_render_scene.cpp`、`srv_units_core.cpp/.h`、`srv_units_scene.h`、`srv_unit_great_river_scale.cpp`。
- DB/Art：`(1) CIV5MPDLL/DB/NewTableChanges.sql`、`(1) CIV5MPDLL/DB/GreatRiver/SP_GreatRiver_ArtDefines.xml`、`(1) CIV5MPDLL/(1) CIV5MPDLL.civ5proj`。
- 预览：`sp64/render/tools/greatriverlab/r5_scene_preview.py`、`stock_replay.h`。
- 实测工具：`BuildTemp/RiverScene/stage5-discussion/gr2bounds.cpp`（读取 `.gr2` 顶点包围盒；需 `unitmodels_stringdatabase.gsd`），提取的模型在 `F:\c5-64bit-work\stage5-models`（非仓库）。
- 回归：`BuildTemp/RiverScene/stage5a/regression/`。
- 构建：`BuildTemp/RiverScene/stage5a-server/`。

## 5. 下一步：5B 移动投影

尚未实现；计划：

- 在 `HeightGrid` 增加 corridor/中心线运行时数据（或由 `RiverPlan` 提供）供 unit extra 使用；
- 新增/扩展 unit extra：对大河上移动中的船，每帧取 stock root，投影到河道中心线；`root` 用投影点，`yaw` 用切线（A 投影法）；
- 进出大河平滑混合；离开后恢复原海面/比例/朝向；
- 多船同格仍允许重叠；移动时暂不做 lane packing；
- 实机验证弯道速度；如果 A 投影速度不自然，再考虑 B 弧长法。

## 6. 未完成/风险

- **未做游戏内验收**：yaw 方向（船头沿 local -y 的约定）、运输船单成员 art row、自动缩放、同格重叠、`ShipsMoored` 交互都需实机截图确认。
- **运输船 art row**：原 `SP_GreatRiver_ArtDefines.xml` 虽已进入部署包 `.modinfo`，但被引擎 XML 序列化器拒绝、行从未插入（见上）。2026-12-30 12:06 已改为 `SP_GreatRiver_ArtDefines.sql`（`INSERT INTO ArtDefine_UnitInfos` / `ArtDefine_UnitInfoMemberInfos`）并部署；重启游戏后验证。
- **`ShipsMoored` 交互**：未改；如果它开启且大河格中心被判为陆地，可能和我们的停泊逻辑同时作用，需要实机/测试确认；必要时在 `ShipsMoored` 中排除 `FEATURE_SP_GREAT_RIVER` 地块。
- **自动缩放表的模型尺寸**：包含桨/桅杆；如果希望更精确的船体 footprint，可再乘船体系数或补充 DLC 船型（War Canoe/Longboat 等）。
- **手动/自动缩放关系**：`SP64_GreatRiverShipScale` 手动行优先；无手动行时按 `SP64_GreatRiverShipSize` Beam 算一次；运输船（embarked 陆军）目前不查 ship size 表。
- **主工作区合并**：另一个 agent 在主工作区改了 `srv_greatriver.h`、`srv_render_scene.cpp`、`stock_replay.h`、`srv_greatriver_decals.h`（未提交）；本分支从 `c72b71ec` 起，合并时这些文件需要手工整合，不能直接覆盖。
- **A/B 最小净空 +0.0022** 仍紧；阶段 5A 没改水面/地形，回归结果与阶段 2C 相同。
