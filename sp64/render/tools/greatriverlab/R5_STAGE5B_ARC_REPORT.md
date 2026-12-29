# R5 阶段 5B 修正：B 弧长法（弯道转向）

日期：2026-12-29  
提交：`6779f2a3 fix(sp64): track river ships by corridor arc length (B) for smooth bends`  
部署：2026-12-29 22:54，`stage5-b-server`，SHA-256
`8B5ECB0BE22923EECE82105C41DA42A4AC65E2D77FAE3BB9ED59F57F5BBF0DEE`

## 1. 实机反馈

转弯时船不是顺着河流转向，而是突兀地变成垂直河流方向，长距离连续过弯时更明显。

## 2. 原因

- 上一版（`fc759d45`）给移动船加了 300 ms 最短弧朝向缓动。弯道上河道切线在
  约 0.3–0.5 s 内转过 60°，缓动追不上目标，船头相对河道切线滞后 60–80°；
  连续过弯时一直追不上，看起来就像横着指向河流。
- A 投影每帧做全局最近点搜索，在弯道/长距离移动时最近点可能跳变，目标 yaw
  会突然改变（再由缓动慢慢追，进一步放大滞后）。

## 3. B 弧长法实现

- `RiverCorridorPoint` 增加 `along`（沿走廊的累计弧长）；`BuildShipAnchors` 用
  `plan.stemPoints` 计算每个走廊点的弧长。
- `GreatRiverShipScale` 的移动船状态增加：`corridorPath`（锁定的走廊路径）、
  `corridorS`（当前弧长）、`corridorDir`（沿路径顺序 +1 / 反向 -1）。
- 进入大河（或无锁定、传送/换图）时，全局搜索最近走廊点并锁定路径和弧长；
  之后每帧只在**同一条路径**上、以当前 `corridorS` 为中心的窗口内（`±max(16, 3*步长+8)`
  世界单位）找最近点，更新 `corridorS`。窗口保证不会跳到地图另一侧或环线的另一支。
- 船头取**当前弧长处的走廊切线**；`corridorDir` 由 `corridorS` 的前进/后退决定
  （初始由 stock root 位移方向，其次 `facing` 决定）。
- 去掉 300 ms 缓动，改为速率限制：正常弯道目标每帧变化很小，船头直接跟上切线
  （无滞后）；只有掉头/大幅跳变才以 `12 rad/s` 转向（180° 约 0.26 s）。
- `blend`（进入/离开大河的淡入淡出）保持不变；离开走廊时解除锁定并清掉朝向状态。
- 停泊船仍由 5A 锚点处理，不受影响。

## 4. 验证

- 用 lab 回放的真实走廊 + 河心地块链做数值模拟（stock root 沿六边形链以 64 单位/秒移动，
  60 fps）：
  - path 1：`|船头 - 河道切线|` 最大 0.0°（A + 300 ms 缓动时最大 47.0°）；
  - path 3：最大 0.0°（A 时 65.1°）；
  - path 2：最大 0.0°（A 时 78.6°）；
  - path 0：最大 0.0°；
  - 全程 `blend = 1.0`，`dist` 最大 4.4–7.8，均在半宽内。
- lab 回放（`BuildTemp/RiverScene/stage5-fix/replay_b/mode1/`）：
  `river ship anchors 26/26`、水边净空 356、共享边 7/7、共享岸边 34、最大生成面积 30.56，
  与之前一致。
- release server 构建：`BuildTemp/RiverScene/stage5-b-server/bin/server.exe`，
  SHA-256 `8B5ECB0BE22923EECE82105C41DA42A4AC65E2D77FAE3BB9ED59F57F5BBF0DEE`；
  日志确认 `srv_unit_great_river_scale.cpp`、`srv_units_core.cpp`、`srv_units_scene.cpp`、
  `srv_render_scene.cpp`、`srv_residency_source.cpp` 参与编译。
- 已部署：`DLL/SP64/server.exe`；旧版 `593FFA9A…` 备份为
  `server.exe.bak_before_stage5b_20261229_225459`；SQL/modinfo/SP64Options.ini 本次未变。
- 未做游戏内验收：需实机确认过弯、掉头、进出大河和长距离移动。

## 5. 注意

- 锁定路径后若船的真实路线离开该走廊（如转入支流/连接段），窗口内最近点距离会增大，
  `blend` 淡出到 0 后解除锁定，回落到 stock root/facing；重新进入主河时再锁定。
- 同格多船仍共用走廊，允许重叠；只覆盖 `waterPriority == 0` 的主河段。
- 本次构建包含对方截至构建时的未提交改动（`pipeline.cpp`、`blendpass.cpp`、
  `bank_texture.h`、`srv_residency_source.*` 等）；对方改动仍未提交。
