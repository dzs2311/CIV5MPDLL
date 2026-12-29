# R5 阶段 5B 报告：A 投影法驱动大河船舶移动

日期：2026-12-29  
工作分支：`r5-stage5-ships`（独立 worktree，主工作区未动）  
前置：`d9ce70fb`（5A 锚点/朝向/运输船/自动缩放）  
状态：5B 代码已实现、lab 回放与 release server 构建通过；**未部署、未做游戏内验收**。

## 1. 目标

按讨论确定的 **A 投影法**：大河上移动中的船，每帧取 stock 给的当前 root，投影到河道走廊中心线，位置用投影点，yaw 用走廊切线；不改单位移动时间轴，不新增寻路逻辑。

## 2. 改动

### 2.1 河道走廊数据

- `sp64/render/include/c5r/heightfield/heightfield.h`：
  - `HeightGrid` 增加运行时数据 `riverCorridors`；
  - `RiverCorridorPoint { x, y, z, yaw, width }`（`z` 为断面水面高度，供移动船设置局部吃水线）。
- `sp64/server/src/render/srv_greatriver.h`：
  - `BuildShipAnchors` 清空并重建 `g.riverCorridors`；
  - 对 `plan.paths[pi].waterPriority == 0` 的主河段，把每个 `BankSection` 的 `centre`、`yaw`（与锚点相同的 placement 约定）、`leftHalf+rightHalf` 写入 corridor；
  - 只收主河段，支流/连接段不进 corridor。

### 2.2 移动投影（`srv_unit_great_river_scale.cpp`）

`GreatRiverShipScale` 扩展：

- `beginFrame` 保存 `f.grid`（读取 `riverCorridors`）；
- `unit()` 中，对 `boat && alive && u.hasRoot` 的移动船：
  - 在 `grid->riverCorridors` 上求最近点（逐段投影，取最小距离），得到投影点、切线 yaw、局部水面宽度；
  - 以 `half = width/2` 为全投影区，向外按距离平滑衰减：
    - `OnGreatRiver(r)` 时 margin=24 世界单位（进入大河时从海面平滑拉入）；
    - 不在大河格时 margin=10 世界单位（离开大河时平滑放回 stock 路径）；
  - `blend > 0` 时覆盖 `io.root/rootX/rootY`，并用 `facingYaw(u.facing)` 与走廊切线做角度混合设置 `io.heading/yaw`；
  - 同时设置 `io.rootZ = hit.z`、`io.riverWater = true`，让 `ui.river_ship` 生效、船体吃水线跟随投影点的河面高度；
  - 缩放目标：`OnGreatRiver(r) || nearRiver` 时用 `ScaleFor(r)`，否则回 1.0；仍走原有 0.3s 缓动；
- 停泊船（`u.hasRoot == false`）不投影，仍由 5A 的锚点/yaw 处理；
- 战斗中被 held 的船跳过（沿用原规则）。

### 2.3 预览

- `r5_scene_preview.py` 的 `scene_<case>_ships.png` 增加青色主河走廊中心线；
- 新图：`BuildTemp/RiverScene/stage5b/out/scene_87_55_ships.png`、`scene_92_40_ships.png`。

## 3. 验证

- lab 回放（`BuildTemp/RiverScene/stage5b2/replay/mode1/`）：
  - `river ship anchors 26/26`；
  - 水边净空 356 个采样；
  - 共享边 7/7 docks，共享岸边 34，最大生成面积 30.56；
  - 与 5A/阶段 2C 的几何结果一致（5B 不改水面/地形）。
- release server 构建（含 `rootZ`/`riverWater` 修正）：
  - `BuildTemp/RiverScene/stage5b-server/bin/server.exe`；
  - SHA-256 `F73D969C81E61CFEBF45E5C5D3FAA1F6DFAF60938F0E2758E562424AB3DDCB14`；
  - 构建成功；未部署。
- 单独编译通过：`srv_unit_great_river_scale.cpp`（5B 投影代码）。
- 5A 的 A/B 回归结果仍适用（5B 不改水面/地形/锚点计算）；5B 后未重新跑 A/B 全量回归。

## 4. 未完成/风险

- **未做游戏内验收**：移动中的船是否贴河、进/出大河是否平滑、弯道速度是否可接受，都需要实机看。
- 5B 投影依赖 `GreatRiverShipScale` extra 开启；如果该 extra 关闭，停泊船仍有 5A 的 yaw/运输船单成员（核心逻辑），但移动中的船不会投影。
- 投影需要 `u.hasRoot`（position source exe / 场景给出 root）；若某个显示模式下移动中的船没有 root，5B 不生效。
- 只覆盖 `waterPriority == 0` 的主河段；支流/连接段上的移动船不投影。
- 同格多船仍共用走廊中心线，移动时允许重叠；没有 lane 偏移。
- `ShipsMoored` 与 `GreatRiverShipScale` 的交互仍需实机确认（尤其大河格中心被判定为陆地时）。
- 运输船单成员 art row 仍需打包 `.modinfo` 时加入 `DB/GreatRiver/SP_GreatRiver_ArtDefines.xml`。
- 自动缩放表来自模型包围盒（含桨/桅杆）；运输船（embarked 陆军）目前不查 ship size 表。
- 主工作区合并时，`srv_greatriver.h`、`srv_render_scene.cpp`、`stock_replay.h` 和另一个 agent 的未提交改动需要手工整合。
