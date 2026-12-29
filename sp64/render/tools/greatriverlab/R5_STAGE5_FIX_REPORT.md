# R5 阶段 5 修复报告：缩放、船头方向、直线之字

日期：2026-12-29  
分支：`feat/great-river-network`，提交 `fc759d45`  
部署：2026-12-29 22:41，`stage5-fix-server`（SHA-256 `593FFA9A0C5103E29CE5B14408D250BF561D8395478D4D9663AC16AE991D47D5`）

## 1. 实机反馈的三个问题

1. 船缩得太小；
2. 船头只朝向一个固定方向，不跟随行进方向；
3. 直线河段走之字形。

## 2. 原因

### 2.1 缩放太小

- 5A 的自动缩放是 `min(optionDefault, 16 / Beam)`；`SP64Options.ini` 里旧值
  `GreatRiverShipScale = 50` 把上限压到了 0.5，所有船都只剩 50%（模型 Beam 本来就都 ≤ 16）。
- 运输船（embarked 陆军）的 `UnitType` 是陆军类型，不在 `SP64_GreatRiverShipSize` 里，
  也直接落到了 50%。

### 2.2 船头方向固定

- 走廊切线按路径顺序存储（`path[0] -> path[n]`），`NearestCorridor` 总是返回这个方向；
  船逆着路径顺序走时船头就反了。
- `blend = 1` 时 `io.yaw = hit.yaw`，完全覆盖了 stock facing；停泊锚点也只用路径顺序。

### 2.3 直线之字

- 走廊原来取 `plan.sections` 的 `centre`（`SyncPlanSectionsFromMesh` 之后的河岸中点）。
  岸线有 `1.05 sin(s/6.3) + 0.55 sin(s/13.7+0.8)` 的宽度摆动（约 ±2 世界单位、约 40 单位波长），
  直线河段的走廊实际是波浪线。
- `NearestCorridor` 的 yaw 又取自相邻 `centre` 的连线方向，直线段上船头左右摆约 ±15°。
- 用 lab 回放实测（修复前，path 1 直线段 `s=285..400`）：横向偏移 ±2 单位，船头 -82°..-45°。

## 3. 修复

### 3.1 自动缩放

- `SP64_GreatRiverShipSize` 有行的模型：`auto = min(1, 16 / Beam)`，不再被 `GreatRiverShipScale`
  选项的 50% 压住；`SP64_GreatRiverShipScale` 手动行仍然优先。
- 只有没有 size 行的类型才回落到 `GreatRiverShipScale` 选项百分比。
- 运输船按 stock embarked art row 查尺寸（`ART_DEF_UNIT_GALLEY` / `_GALLEON` / `_TRANSPORT` /
  `_U_POLYNESIAN_WAR_CANOE` / `_U_DANISH_LONGBOAT`）；新增 5 行实测尺寸（War Canoe 24.16/16.45、
  Longboat 37.43/18.21）。
- `UnitExtraUnit` 增加 `artRow`（embarked 时由 `embarkedRowOf` 填 stock embarked row）；
  `ScaleFor(r, u)` 用 UnitType 或 embarked art row 作为 key。
- 用户的 `SP64Options.ini` 里 `GreatRiverShipScale` 由 50 改为 100（fallback，避免无尺寸行的
  船继续被缩成一半）；备份 `SP64Options.ini.bak_before_stage5fix_20261229_224117`。
- 选项说明、SQL 注释同步更新。

### 3.2 船头跟随行进方向

- 移动船：在 `GreatRiverShipScale` 里记录 stock root 的位移方向（每帧差分，忽略 <0.1 和 >30 的跳变），
  优先用运动方向，其次用 `facingYaw(u.facing)`，决定走廊切线正/反（相差 180° 时翻转）。
- 朝向做 300 ms 最短弧缓动，掉头/进弯不会瞬间翻转；`animating()` 计入 yaw 缓动。
- 停泊船（5A 锚点）：`riverYaw` 用 `u.facing` 所在半平面选择正/反，避免下锚时船头被掉转。

### 3.3 直线之字

- `RiverPlan` 增加 `stemPoints`：`BuildRiverPlan` 在 `SyncPlanSectionsFromMesh` 之前保存每条路径的
  平滑 stem（Chaikin + SampleSmooth 后的中心线）。
- `BuildShipAnchors` 的走廊位置改用 `stemPoints`，yaw 用 stem 切线（中央差分）；锚点位置仍用
  水面 section 的 `centre`/宽度，锚点 yaw 也用 stem 切线。
- `NearestCorridor` 改为插值走廊点自带的 yaw（最短弧），不再从相邻点连线重算。
- 修复后 lab 回放（path 1 直线段 `t=3..61`）：横向偏移 `±0.00` 单位，船头 `-60.0°`（原为 ±15° 摆动）。

## 4. 验证

- lab 回放（`BuildTemp/RiverScene/stage5-fix/replay/mode1/`）：
  `river ship anchors 26/26`、水边净空 356、共享边 7/7、共享岸边 34、最大生成面积 30.56，
  与修复前/阶段 2C 一致；走廊调试 dump 确认直线段 yaw 稳定、横向偏移 0.00。
- release server 构建：`BuildTemp/RiverScene/stage5-fix-server/bin/server.exe`，
  SHA-256 `593FFA9A0C5103E29CE5B14408D250BF561D8395478D4D9663AC16AE991D47D5`；
  编译日志确认 `srv_unit_great_river_scale.cpp`、`srv_units_core.cpp`、`srv_units_scene.cpp`、
  `srv_render_scene.cpp`、`srv_residency_source.cpp` 参与编译；`c5render.lib` 重建于 22:40:28
  （包含对方当前未提交的 `pipeline.cpp`/`blendpass.cpp`/`bank_texture.h` 改动）。
- 已部署：
  - `DLL/SP64/server.exe`（旧 `64D3F59F…` 备份 `server.exe.bak_before_stage5fix_20261229_224117`）；
  - `DB/NewTableChanges.sql`（新 md5 `DE9A2D335F905DF6E4B9134516F09A91`，modinfo 已同步）；
  - `SP64Options.ini`：`GreatRiverShipScale = 100`；
  - `DB/GreatRiver/SP_GreatRiver_ArtDefines.xml` 与 modinfo 的 UpdateDatabase/File 条目不变。
- 未做游戏内验收：缩放、船头正反、直线稳定性、掉头缓动都需再进游戏确认。

## 5. 仍未解决/注意

- 只对 `waterPriority == 0` 的主河走廊生效；支流/连接段不投影。
- 不在 `SP64_GreatRiverShipSize` 里的船型（部分 DLC/模组独特船）仍按 `GreatRiverShipScale`
  选项回落到 100%（不再缩小）；如需精确控制可加 `SP64_GreatRiverShipSize` 行。
- 同格多船仍共用走廊中心线，允许重叠。
- 对方改动仍未提交；本次部署包含对方截至 22:40 的未提交改动。
