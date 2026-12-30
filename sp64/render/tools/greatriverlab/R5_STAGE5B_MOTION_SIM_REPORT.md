# R5 阶段 5B：船舶运动曲线离线模拟

日期：2026-12-29  
工具：`sp64/render/tools/greatriverlab/r5_ship_motion_sim.py`  
产物：`BuildTemp/RiverScene/stage5-fix/motion_sim/`（`sp96/`、`sp128/` 的 PNG 与 JSON）

## 1. 实机反馈

- 转弯很急，船不是顺着河慢慢转，而是突然甩过去；
- 有跳帧感。

## 2. 离线模拟怎么做的

- 走廊数据：从当前 lab 回放导出的真实走廊（`BuildTemp/RiverScene/stage5-fix/corridor_dump.json`），
  每条走廊点带 `x, y, z, yaw, width, along`；对应 stem 弧长。
- stock 路径：`river-snapshot-latest.json` 里河心地块中心连成的六边形链（地块中心间距 64 单位），
  船沿链以 96 / 128 世界单位/秒移动、60 fps 采样；这就是 stock root 的路径。
- 对比两个模型：
  - **B（当前部署 `8B5ECB0B…`）**：锁定走廊、窗口内跟踪弧长，船头直接取当前弧长处的走廊切线；
  - **E（建议）**：自适应时间扭曲（time-warp）弧长法：
    - 用单位移动路径（`kUnitMoved` 的 path）确定本次移动沿河的终点弧长 `s_end`；
    - 由走廊曲率 `κ(s)` 生成限速曲线 `v(s) = min(v_straight, ω / κ(s))`；
    - 令 `T(s)=∫ds/v(s)`，船的实际弧长 `s_ship = T⁻¹(T(s_start) + u·(T(s_end)-T(s_start)))`，
      其中 `u` 是 stock root 沿本次路线的归一化进度；
    - 船在弯道减速、直道加速，但和 stock root 同时到达终点（`u=1 → s_end`）；
    - 船头仍取当前弧长处的走廊切线（不做 300 ms 滞后，也不做弦向平滑）；
    - `ω` 从 90/120/150/180°/s 中选满足“直道速度 ≤ 1.35×stock”的最慢值；若都不满足，则封顶直道速度、
      让时间扭曲按比例加速（实际转向率会高于所选 ω）。
- 输出图：左上是全走廊轨迹（灰=stock 六边形链，蓝=走廊 stem，红/绿=船，箭头=船头），
  右侧依次是速度、转向率、弧长滞后 `s_target-s_ship`、船头相对河道切线偏差。

## 3. 结果

stock 速度 96 单位/秒（60 fps）：

| 路线 | 模型 | 最大转向率 | 最大速度 | 最大滞后 | 终点滞后 | 船头偏离河道 |
|---|---|---|---|---|---|---|
| path 1 | B 当前 | 324°/s | 98 | 0 | 0 | 0° |
| path 1 | E 时间扭曲（ω=90） | **101°/s** | 120（1.25×） | 31 | 0 | 0° |
| path 3 | B 当前 | 334°/s | 100 | 0 | 0 | 0° |
| path 3 | E 时间扭曲（ω=120） | **143°/s** | 114（1.19×） | 24 | 0 | 0° |

stock 速度 128 单位/秒（60 fps）：

| 路线 | 模型 | 最大转向率 | 最大速度 | 最大滞后 | 终点滞后 | 船头偏离河道 |
|---|---|---|---|---|---|---|
| path 1 | B 当前 | 360°/s（触顶） | 132 | 0 | 0 | 0–2° |
| path 1 | E 时间扭曲（ω=120） | **136°/s** | 160（1.25×） | 31 | 0 | 0° |
| path 3 | B 当前 | 360°/s（触顶） | 135 | 0 | 0 | 0–3° |
| path 3 | E 时间扭曲（ω=150） | **166°/s** | 160（1.25×） | 28 | 0 | 0° |

（stock 64 单位/秒时 E 的 ω=90，直道约 1.06–1.12×，最大转向率约 101–103°/s。）

要点：

- **急转的根因是 B 的转向率 = 曲率 × 速度**：急弯半径只有约 10.5–12.3 世界单位，96–128 单位/秒
  下转向率达到 320–660°/s；60 fps 下每帧转 5–11°，看起来就像“甩过去/跳帧”。
- E 在弯道把速度降到限速值，转向率被压到 100–166°/s（60 fps 下每帧 1.7–2.8°），
  同时直道最多快 1.25×，在 24–31 单位的暂时滞后后追回，**到达时与 stock root 同步（终点滞后 0）**。
- E 的船头始终贴合河道切线（偏差 0°）；位置是连续函数，没有最近点跳变；
  最大位置步长在 128 单位/秒时为 2.75 单位/帧（连续移动，不是瞬移）。
- 当前 B 的模拟位置本身没有瞬移，但它的**转向率/每帧转角**过大，是“跳帧感”的主要来源；
  实际游戏中位置记录的离散抖动还可以在实现 E 时对 `u` 做短时间常数平滑。

## 4. 图件

- `BuildTemp/RiverScene/stage5-fix/motion_sim/sp128/motion_path1_speed128.png`
- `BuildTemp/RiverScene/stage5-fix/motion_sim/sp128/motion_path3_speed128.png`
- `BuildTemp/RiverScene/stage5-fix/motion_sim/sp96/motion_path1_speed96.png`
- `BuildTemp/RiverScene/stage5-fix/motion_sim/sp96/motion_path3_speed96.png`
- 同目录 `motion_summary_speed96.json` / `motion_summary_speed128.json` 为原始数值。

### 4.1 船头/船尾/中心轨迹图与动图（128 单位/秒，弯道特写）

- 静态图：
  - `BuildTemp/RiverScene/stage5-fix/motion_sim_gif/motion_path1_bow_stern.png`
  - `BuildTemp/RiverScene/stage5-fix/motion_sim_gif/motion_path3_bow_stern.png`
  - 左 B / 右 E 并排，聚焦最急弯 `s≈56 ± 90`；船长 26.85 世界单位（Trireme 船体），
    每 0.25 s 画一个船体轮廓；红线/绿线 = 中心轨迹，橙线/深绿线 = 船头轨迹，紫线/青线 = 船尾轨迹；
    红点 = 船头，蓝方块 = 船尾，黑点 = 中心；灰线 = stock 六边形路径，蓝线 = 走廊 stem，浅蓝线 = 两岸。
- 动图（25 fps，1400×720，左 B / 右 E 同步播放，轨迹随船逐步画出）：
  - `BuildTemp/RiverScene/stage5-fix/motion_sim_gif/motion_path1_bow_stern.gif`（约 1.7 MB）
  - `BuildTemp/RiverScene/stage5-fix/motion_sim_gif/motion_path3_bow_stern.gif`（约 1.3 MB）
  - 每帧右下角标出 `t`、船速 `v`、转向率 `turn`；可直接看到 B 快速冲过急弯（转向率冲到 300°/s+），
    E 提前减速到约 44 单位/秒、以约 100–160°/s 转过弯，再在直道加速追回。
- `gif_contact.png` 是 6 帧拼图（t≈0 / 0.27 / 0.47 / 0.70 / 0.90 / 1.10 s），方便静态预览。

### 4.2 全程多弯道版本（path 2，128 单位/秒）

上面 4.1 只截了最急的一个弯；这里用弯道最多的 path 2 整条路线（`--full-route`），
一次看到连续多个弯道和完整船头/船尾/中心轨迹：

- 静态图：`BuildTemp/RiverScene/stage5-fix/motion_sim_full/motion_path2_bow_stern.png`
  - 左 B / 右 E，整条 S 形路线；船体轮廓每 0.35 s 一个；
  - 中心/船头/船尾轨迹与颜色同 4.1；灰=stock 六边形路径，蓝=走廊 stem，浅蓝=两岸。
- 动图：`BuildTemp/RiverScene/stage5-fix/motion_sim_full/motion_path2_bow_stern.gif`
  （25 fps，1400×720，76 帧，约 1.3 MB，左 B / 右 E 同步播放，轨迹逐步画出）。
- 6 帧拼图：`BuildTemp/RiverScene/stage5-fix/motion_sim_full/gif_contact_full.png`。
- 数值（`motion_summary_speed128.json`）：

| 路线 | 模型 | 最大转向率 | 平均转向率 | 最大速度 | 最大滞后 | 终点滞后 |
|---|---|---|---|---|---|---|
| path 2（多弯） | B 当前 | 360°/s（触顶） | 139°/s | 135 | 0 | 0 |
| path 2（多弯） | E 时间扭曲（ω=180） | 203°/s | 139°/s | 166（1.23×） | 17.5 | 0 |

path 2 的弯更多、更连续，自适应求解器选了 ω=180°/s（直道 1.23×、最大滞后仅 17.5、终点同步）；
如果希望多弯路线也压到 ~150°/s 以内，需要把直道加速上限再放宽（>1.35×）或允许到港略晚，
可以继续用同一离线工具调参。

## 5. 若确认，下一步实现

1. 在 `GreatRiverShipScale::onBatch` 里读 `SrvFeed::Batch` 的 `kUnitMoved` 事件 + `paths`/`pathPlots`，
   按单位保存移动路径（多段 20 格 chunk 按顺序拼接；到达/新移动指令时重置）。
2. 把路径中的地块中心投影到主河走廊，得到 `s_start`、`s_end` 和方向；路径不沿主河走廊时回退到当前 B。
3. 在 extra 内按走廊路径缓存曲率表与 `T(s)`；每个单位保存 `s_start/s_end/方向/时间扭曲表`，
   用 stock root 的归一化进度 `u` 查 `s_ship`，再取走廊位置和切线。
4. 起终点与 5A 锚点做短距离位置混合，避免起航/到港时的小跳。
5. 对 `u` 做短时间常数平滑（如 80–120 ms），消除位置记录抖动。
6. 再离线跑一遍模拟确认，再构建/部署实机验证。

**尚未实现、尚未部署**：当前部署仍是 B 模型 `8B5ECB0B…`。

## 6. 真实实机 trace 复现（2026-12-29 23:21）

离线模拟器之前用的是理想匀速六边形链，位置和转向都太顺，**没有复现实机的跳帧**。
后来用临时 trace 版本 server（`B214648F…`）抓了一次真实长距离移动：
`BuildTemp/RiverScene/stage5-trace-view/river-ship-trace.csv`（6791 帧，单位 0/122893，
embarked 运输船，flags=8，走 corridor path 2，s 范围 55..1063）。

### 6.1 真实数据里的现象

- **位置记录本身是跳变的**：4972 帧 `stepDist=0`（root 不动），1787 帧有位移；
  跳变中位数 0.94 单位、最大 **7.37 单位**；相邻位置更新间隔中位数 8.8 ms。
  当前 B 的输出 root 跟着这些台阶走，`outStep` 最大 **8.75 单位**；on-river 段 `outStep>3` 有 78 帧，
  off-river 段 14 帧。这是“跳帧”的直接来源。
- **off-river 仍在投影**：4927/6791 帧在 plot 5358（`onRiver=0`，不是 Great River 地块），
  但 root 离走廊只有 20–38 单位（`half+10` 范围内），所以仍被拉到走廊上。
  例如 t≈16.4 s 时 `corridorS` 从 453.8 重新锁定到 587.2，船被拉到另一段河道并偏转约 120°，
  随后又慢慢退回 stock root。
- **on-river 段大部分是 partial blend**：在 plot 4711（`onRiver=1`）上，root 经常离 stem 14–33 单位，
  而半宽只有 10–13；`blend<1` 有 4637/6759 帧。yaw 目标把 stock facing 和走廊切线按 `blend` 混合，
  船头最多偏离河道切线 **约 120°**；同时 root 离曲线较远时最近点/`corridorS` 会跳
  （如 −16、−11、−10.8 单位），输出 root 也跟着跳。
- **方向反转**：on-river 段首尾各一次方向翻转；`corridorDir` 翻转后 yaw 目标差 180°，
  12 rad/s 限速让船在约 0.26 s 内原地掉头，trace 中 `targetYaw - yawCur` 一度到 176°/173°。

### 6.2 真实 trace 视图（current 的真实行为，已复现跳帧）

- 静态图（时间序列 + 船头/船尾/中心轨迹；黑圈标 `outStep>3`）：
  - `BuildTemp/RiverScene/stage5-trace-view/trace_current_onriver.png`（on-river 段，t=-0.5..17.0s）
  - `BuildTemp/RiverScene/stage5-trace-view/trace_current_offriver.png`（off-river 重锁定窗口，t=16.4..18.0s）
- 动图：
  - `BuildTemp/RiverScene/stage5-trace-view/trace_current_onriver.gif`（10 fps，171 帧）
  - `BuildTemp/RiverScene/stage5-trace-view/trace_current_offriver.gif`（25 fps，42 帧）
- 图里可以看到：root step 与 outStep 的尖峰（最大 8.7）、blend 长期 <1、`hitDist/half` 在 1–3.7 之间摆动、
  yaw 目标与船头在反转/partial blend 时大幅偏离。

### 6.3 据此要改的点

1. **只在 onRiver（或移动路径确实沿大河）时投影**；off-river 不拉走廊，直接用 stock root/facing。
   这能消掉 16.4 s 那种“突然跳到另一段河道并偏转 120°”的跳变。
2. **on-river 时船头用走廊切线，不用 `blend` 混 stock facing**；进出大河用短时间（约 0.2–0.3 s）的
   **时间 blend**，而不是按 root 到 stem 的距离 blend。
3. **平滑弧长/位置进度**：用限速或 EMA 跟随 `s_target`，吸收位置记录的台阶（最大 7.37 单位），
   使输出步长连续；off-river 段也对 root 做同样的短时间平滑，避免跟着 stock 台阶跳。
4. **掉头**：在移动开始/方向翻转时初始化船头或把 180° 转向放慢（例如 0.6–1 s），避免 0.26 s 原地甩头。
5. 在 3 的基础上保留 E 的曲率限速/时间扭曲（弯道减速、直道追回），用 `kUnitMoved` 路径取本次终点，
   路径不沿主河走廊时回退。

2026-12-30：已按 1–4 点以及第 5 点的“曲率限速 + 滞后追回”实现（提交 `b19c8958`，
部署 `55899485…`），详见 `R5_STAGE5B_MOTION_FIX_REPORT.md`。菜单项 5 中“用 `kUnitMoved` 路径取终点、
按整段行程归一化”的路线感知时间扭曲尚未实现（当前是按曲率限速的弧长跟随 + 追回）；实机若仍明显落后
再补这一步。
