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
