# R5 阶段 5B 运动修正：按真实 trace 修跳帧/偏转（2026-12-30）

提交：`b19c8958 fix(sp64): smooth river ship motion and project only on Great River plots`  
部署：2026-12-30 11:31，release server SHA-256
`558994851F39CB18A4D20BC9880D2301A344D9F8F6FCD8E899857ACB37BE9E96`

## 1. 真实 trace 给出的原因

见 `R5_STAGE5B_MOTION_SIM_REPORT.md` 第 6 节；原 trace 在
`BuildTemp/RiverScene/stage5-trace-view/river-ship-trace.csv`（6791 帧，单位 0/122893，
embarked 运输船，走 corridor path 2）。

1. **位置记录本身是台阶式的**：4972 帧 `stepDist=0`、1787 帧跳变，跳变最大 7.37 单位，
   当前输出 `outStep` 最大 8.75；on-river 段 `outStep>3` 有 78 帧。
2. **off-river 仍在投影**：4927/6791 帧在 plot 5358（`onRiver=0`），但 root 离走廊只有 20–38 单位，
   被拉上走廊；t≈16.4 s 时 `corridorS` 从 453.8 重锁定到 587.2，船偏转约 120°。
3. **on-river 段大部分是 partial blend**：`blend<1` 有 4637/6759 帧；yaw 按 `hitDist` 混 stock facing
   与走廊切线，船头最多偏离河道切线约 120°；root 离曲线远时最近点/`corridorS` 会跳（−16、−11、−10.8）。
4. **方向反转**：on-river 段首尾各一次，12 rad/s 限速让船约 0.26 s 原地掉头（目标与实际差 176°/173°）。

## 2. 本次改动（`sp64/server/src/extras/units/srv_unit_great_river_scale.cpp`）

- **只在 `onRiver`（地块是 Great River）时投影**；off-river 不拉走廊。进出大河改为
  **时间 blend**（`kBlendTime=0.30 s`），不再按 root 到 stem 的距离（`hitDist`）blend。
- **位置平滑**：stock root 用 `kRootTau=0.04 s` 的 EMA 跟随（吸收 7.37 单位的位置台阶）；
  一次真实传送（`stepDist>=40`）或新移动会重置滤波。
- **弧长跟随**：`corridorS` 用带加速度限制（`kAccel=240`）的限速跟随目标：
  - 弯道按曲率限速 `kOmega=100°/s`（向前看 `kLookAhead=30` 单位），直道最多
    `kVMax=240` 单位/s 追回；最小 `kVMin=14`；
  - 滞后超过 `kLagSoft=24` 单位后按 `kLagGain=4` 加速追回；
  - 目标点搜索窗口以 **船当前 `corridorS`** 为中心（`±max(24, 3*stepDist+12)`），
    不再以旧 `targetS` 为中心，避免 root 远离曲线时目标跳跃/过冲。
- **船头**：on-river 时取当前弧长处的走廊切线；`blendCur` 只在进出大河的 0.3 s 内混 stock facing，
  不再出现 partial-blend 的 off-river 偏转。掉头限速改为 `kYawRate=3.0 rad/s`
  （180° 约 1.05 s，原 0.26 s）；根从静止开始移动时用 `alignYaw` 直接对齐出发方向。
- **off-river 平滑**：本次移动中曾上过大河的船（`riverActive`）在离河后仍平滑 root 与 stock facing；
  从未上过大河的船保持原样。
- **`animating()`**：在平滑 root、弧长、blend、yaw 未收敛时请求下一帧，避免 host 在位置记录间隙不重绘。
- 缩放逻辑与 `SP64_GreatRiverShipSize`/`SP64_GreatRiverShipScale` 表不变。
- **临时 trace 钩子已移除**；`Logs\SP64\river-ship-trace.enable` 已删除。

## 3. 尚未做的

- **路线感知的时间扭曲 E**（用 `kUnitMoved` 的 path 取终点、按整段行程归一化）还没有实现；
  现在是“曲率限速 + 滞后追回”的简化版。长多弯路线上仍可能看到船在弯道落后、直道追赶；
  若实机仍觉得落后/急，下一步用 move path 做完整时间扭曲。
- 到港时（`hasRoot=false`）平滑后的 root 会交回 5A 锚点，可能还有一次小落点；如果明显再加 settle 过渡。

## 4. 验证/部署

- release server 构建：`BuildTemp/RiverScene/stage5-motion-server/bin/server.exe`，
  SHA-256 `558994851F39CB18A4D20BC9880D2301A344D9F8F6FCD8E899857ACB37BE9E96`；
  编译日志 `compile srv_unit_great_river_scale.cpp: rc=0`。
- 已部署，旧 trace 构建备份：`server.exe.bak_before_motion_20261230_113111`
  （`B214648F…`）；SQL/modinfo/SP64Options.ini 未变。
- lab 回放（`BuildTemp/RiverScene/stage5-motion/replay/mode1/`）：
  `river ship anchors 26/26`、水边净空 356、共享边 7/7、共享岸边 34、最大生成面积 30.56，与之前一致。
- 轨迹几何/锚点未改；本次只改移动船的 root/yaw 输出。
- **尚未游戏内验收**：需要在实机看 off-river 段是否不再被拉向河道、位置台阶是否变平滑、
  yaw 是否不再偏转 120°、掉头是否变慢、长多弯路线是否落后太多。

> 2026-12-30 11:55 追加：本报告的 b19c8958 构建（`55899485…`）已撤回——实机反馈旗子与模型
> 不同步、轨迹依然奇怪，且“下大河不显示模型”。原因是 root 平滑/走廊投影把模型从 stock root
> （旗子位置）移开，trace 中平均 3.24、最大 15.7 单位。已改为 yaw-only（只改船头、root 永不
> 覆盖），部署 `16B36ABB…`，见 `R5_STAGE5B_YAW_MODEL_REPORT.md` 第 4–5 节。
