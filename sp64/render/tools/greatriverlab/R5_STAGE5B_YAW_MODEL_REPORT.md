# R5 阶段 5B：只改船头的模型（root 跟随旗子）离线验证（2026-12-30）

工具：`sp64/render/tools/greatriverlab/r5_ship_yaw_sim.py`  
数据：真实 trace `BuildTemp/RiverScene/stage5-trace-view/river-ship-trace.csv`（6791 帧，单位 0/122893）  
产物：`BuildTemp/RiverScene/stage5-trace-view/yaw_only_final/`

## 1. 为什么要退回“只改船头”

实机反馈：**旗子与模型不同步、轨迹依然奇怪**。检查 b19c8958 的实现：它把模型的 root
平滑（0.04 s EMA）并投影到走廊；而真实 trace 里模型输出与 stock root 的最大距离达到
**15.7 单位**（平均 3.24）。旗子/单位位置用的是 stock root，模型被移开/拖后，所以不同步。

之前的 5A/5B 一直试图把船拉到河道中心线（stem），但**在不能移动旗子的前提下，模型 root
必须留在 stock root**，否则一定和旗子分开。于是改成：

- **root 始终等于 stock root**（和旗子同一位置）：不做 root 投影、不做 root 平滑、不改位置；
- 只覆盖 **yaw**（船头方向）和原有 **scale**；
- 船头在 onRiver 时取该处走廊切线（路径方向按行进方向翻转），用 0.3 s 时间 blend 进出大河；
- 走廊弧长只用于取 yaw，按局部窗口跟踪并限速平滑（`s_speed=200`），不驱动 root；
- 掉头/方向反转不再 0.26 s 原地甩，也不做 1 帧 snap，统一由 yaw 限速（模拟用 200°/s，
  180° 约 0.9 s）；出发时从 stock facing 开始，不瞬间对齐。

## 2. 离线验证结果（真实 trace，on-river 段）

模拟参数：yaw 限速 200°/s，blend 0.3 s，s 跟踪 200 单位/s，船长 26.85。

| 指标 | 旧 B（trace 实测） | 新 yaw-only 模型 |
|---|---|---|
| 模型 root 与 stock root 距离 | 平均 3.24，最大 **15.7** | **0**（同一 root，旗子同步） |
| on-river 船头最大转向率 | 12 rad/s 限速，trace 中目标/实际差最大 176° | **200°/s**（限速内） |
| on-river 船头 vs 河道切线（正常弯道） | 最大 ~120°（partial blend） | 平均 1.64°，最大 **19.66°**，无 >20° |
| 出发/掉头 | 0.26 s 原地甩头 | 180° 约 0.9 s（偏离 >30° 仅 0.72 s / 0.82 s 两段，即掉头过程） |
| root 位置台阶（旗子+模型共享） | 最大 7.37（模型跟随/额外平滑） | 最大 7.37，但旗子与模型共用同一 root |

- on-river 段 1832 帧；yaw rate 最大 200°/s，平均 68.5°/s。
- 两段 `|yawDev|>30°` 的区间：t≈4.6–5.3 s（出航对齐到河道方向）、t≈13.1–13.9 s（掉头）；
  其余 1534 帧平均 1.64°、最大 19.66°。
- **轨迹**：中心轨迹 = stock root 轨迹（即单位/旗子的轨迹），不再被拉向走廊或平滑拖后；
  bow/stern 轨迹随船头沿河转动，弯道内摆幅明显小于旧 B。

## 3. 图件

- 静态图：`BuildTemp/RiverScene/stage5-trace-view/yaw_only_final/yaw_only_onriver.png`
  - 左：root/flag 路径（灰）、on-river 点（绿）、船体轮廓、bow（橙）/stern（紫）轨迹；
  - 右：yaw 目标 vs 船头、yaw rate、船头相对河道切线偏差、root 台阶（旗子+模型共享）。
- 动图：`BuildTemp/RiverScene/stage5-trace-view/yaw_only_final/yaw_only_onriver.gif`
  （10 fps，171 帧；黄旗始终在 root 上，船中心也在 root）。
- 6 帧拼图：`.../yaw_only_onriver_contact.png`。

## 4. 状态

- **已实现到 server 并部署**（2026-12-30 11:55），提交 `e18fd1b7`
  `fix(sp64): keep river ship root on stock position and steer only its yaw`。
  `GreatRiverShipScale` 已删除 root 覆盖/EMA/走廊位置投影/位置 blend/off-river 位置平滑，
  只保留走廊 yaw 跟踪（局部窗口 + 弧长限速 + 方向）、0.3 s 进出 blend、200°/s yaw 限速和 scale；
  临时 trace 钩子已移除。
- 构建：在 HEAD `6b3b3a5b` 的干净 worktree 里只应用 `srv_unit_great_river_scale.cpp` 的改动再
  `build_server.py`（release），不混入工作区里他人的未提交渲染改动；输出
  `BuildTemp/RiverScene/stage5-yaw-clean/`，`compile srv_unit_great_river_scale.cpp: rc=0`。
  release server SHA-256
  `16B36ABB85C230A73DEB370C48807643C69FB76EB3B79C5C0F731F3B0A06BE41`。
- 部署前 server 是 B 构建 `C78FB3D9…`（备份 `server.exe.bak_before_yaw_20261230_115530`）；
  b19c8958 构建备份 `server.exe.bak_before_revert_20261230_114030`；trace 构建备份
  `server.exe.bak_before_motion_20261230_113111`（`B214648F…`）；`river-ship-trace.enable` 已删除。
- SQL / modinfo / `SP64Options.ini` 未变。
- **尚未游戏内验收**：实机确认模型恢复显示、旗子与模型同步、弯道和掉头观感。
- 注意：如果希望船模型仍贴着河道中心线，而旗子保持不动，那需要能同时移动旗子；当前
  server 没有旗子位置的接口，所以这次选择让模型回到旗子/stock root 的位置。

## 5. “单位下大河不显示模型”的原因（2026-12-30 11:34 运行）

- 该次运行 `Logs\SP64\run\20261230-113414-42692-1` 的 `server.log` 显示 server 是
  `55899485…`（b19c8958 构建）。
- 日志里没有 art/单位显示错误：
  - `pre-check of generation 1: 295 art rows, 0 failed, 3 warnings`
    （既有警告：ClipMissingInInstall 2、TextureFallback 1）；
  - `x shown=0 show_refused=0 root=4401 heading=4401 scaled=0 foot=0 held=0 bad=0`；
  - `extras GreatRiverShipScale on ov=9824 shown=0 scaled=0 failures=0`、`drawn_units=74492`。
- 部署包的 `DB/GreatRiver/SP_GreatRiver_ArtDefines.xml`、modinfo 的 UpdateDatabase/File 条目、
  `NewTableChanges.sql` 的 `SP64_GreatRiverShipSize`/`SP64_GreatRiverShipScale`、
  `SP64Options.ini` 的 `GreatRiverShipScale = 100` 都在。
- 原因：b19c8958 在 on-river 时覆盖了模型的 `io.root`（投影/平滑到走廊），把模型从单位/旗子的
  stock root 移开；真实 trace 中模型输出与 stock root 平均 3.24、最大 15.7，走廊距离 14–33。
  模型不在单位位置，看起来就是“下大河不显示模型”。
- 修复：本报告第 4 节的 yaw-only——root 永不覆盖（= stock root = 旗子位置），只改 yaw 和 scale。

## 6. 后续（2026-12-30 12:06）：root 不再逐帧跳，加 alpha-beta 平滑

- 实机/离线确认 yaw-only 的 root = stock root（旗子同步），但 stock root 记录有台阶
  （真实 trace 移动中 p99 3.40、最大 7.37 单位）；用户要求“船移动光滑，中心线无所谓”。
- 在 `e18fd1b7` 基础上增加 alpha-beta（α=0.5、β=0.15）预测-校正：只平滑 stock root，
  不投影到走廊；yaw/scale 不变；首帧/传送（step≥30）snap，`hasRoot=false` 复位；
  `animating()` 在 ab 未收敛时请求下一帧。实现于 `srv_unit_great_river_scale.cpp`。
- 离线验证与全部数字见 `R5_STAGE5B_ROOT_MOTION_REPORT.md`：60 fps 下同步误差
  0.69/1.31/4.37（平均/p90/max；old B 4.45/12.95/16.92，hold 0.66/1.53/4.47），
  加速度 p90 6780（hold 9399），>6/>7/>8 步长帧数 15/5/2（hold 25/7/5）。
- 构建/部署：`stage5-root-ab-server`，SHA-256
  `35622D942736EB1B23F3FE79691B68168978CA1205069BD16DB44C64513CFCE1`，12:17:14 部署；
  旧 stage3-meadow `3E424F7D…` 备份 `server.exe.bak_before_rootab_20261230_120610`；中间构建 `A6BC0474…` 备份 `server.exe.bak_before_rootab2_20261230_120845`；root 平滑 + 旧走廊 yaw 的 `8A919C48…` 备份 `server.exe.bak_before_heading_20261230_121714`。
