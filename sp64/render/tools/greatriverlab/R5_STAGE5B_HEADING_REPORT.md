# R5 阶段 5B：船头朝向——沿实际航行方向（2026-12-30）

要求/反馈：**船头没有朝向航行方向，一直向着一个方向**。

原因（已由真实 trace 证实）：

1. 初版 yaw-only（`e18fd1b7`）只在 **Great River 地块**上用走廊切线，离开地块回 stock facing；
   真实 trace 的 19.4 s 移动只有 4.6–16.0 s 在 Great River 地块上，16.0 s 之后（含 16.6–18.0 s 快速段）
   全是 off-river，船头一直 90°；走廊切线在弯道处也与实际运动方向差到 110°。
2. 改成“沿 alpha-beta 速度方向”后，航行中方向已经正确（13:03 抓到的 trace 里 on-river 段偏差
   p90 1.1–1.7°）；但 **停船后重新出发/掉头** 时，船头按 360°/s 从旧方向转 180° 需要 0.5 s，
   这 0.5 s 里船已经按新方向高速移动，船头却还朝旧方向。真实 trace 中 7.90 s、57.19 s、58.77 s
   三处正是这种“从静止起步后反向”。

## 1. 最终模型

- **方向源**：同一个 alpha-beta root 的速度 `(abVX, abVY)`；
  速度 ≥ `kHeadingSpeedMin=10` 单位/s 时目标 yaw = `atan2(abVY, abVX) + π/2`
  （模型 front = `(sin yaw, -cos yaw)`，front 正好等于速度方向）。
- **河上/河下都生效**，不再用走廊切线做船头（corridor 只保留给 onRiver 的 rootZ 水面高程/scale）。
- **停船后重新出发**：若已经静止 ≥ `kHeadingIdleSnap=0.20 s`（或这是第一次移动），
  起步帧直接把船头设到新航向（在静止时转向，不出现“边高速倒着走边慢慢转”）。
- **航行中**：转向限速 `kYawRate=720°/s`；低于 10 单位/s 时保持上一朝向。
- 仅对 `boat && alive && hasRoot && haveAb && !rootTaken` 生效；泊位/前序 extra 的 root/heading 不覆盖；
  `hasRoot=false`（到港）和 teleport 复位朝向状态。

## 2. 离线：第二次真实 trace（原 12/29 trace，2284 移动帧）

偏差 = 船头 front 与实际 stock 运动方向（记录插值 ±3 ms）夹角绝对值，单位度。

| 模型 | mean | p90 | p99 | max | >30° 帧 | >60° 帧 | 离河 mean/max |
|---|---|---|---|---|---|---|---|
| old B（trace 的 outYaw） | 13.9 | 34.6 | 112.6 | 176 | 307 | 51 | 12.4/59 |
| corridor yaw-only（`e18fd1b7`） | **25.2** | **69.8** | 147.8 | 173 | **696** | **332** | **19.4/66** |
| movement yaw 360°/s，无 snap | 6.9 | 1.8 | 154.9 | 178 | 141 | 103 | 1.3/59 |
| **movement yaw 720°/s + 静止后 snap（最终）** | **0.5** | **1.1** | **2.1** | 59 | **1** | **0** | 0.5/59 |

最终模型只剩起步第一帧 59°（AB 速度/位置记录尚未更新的 1 帧），此后全程 p99 2.1°。

## 3. 实机 trace 验证（13:03 运行，server `689123C7…`：movement yaw 360、无 snap）

Trace 文件副本：`BuildTemp/RiverScene/stage5-trace-view/river-ship-trace-1307.csv`
（94,900 行，5 个单位，109.1 s；只有单位 131086（运输船）有 root）。

- 单位 131086：`hasRoot=17103`，`heading=17103`，`root=17103`，`rootTaken=0`（本 extra 的 root/heading 全部生效）。
- `yawTarget` 与 `atan2(abVY, abVX)+π/2` 的偏差：n=1486，mean **0.001°**，max 0.003°。
- 移动簇（相对首个 root 的秒）：`0–2.20`（on-river）、`4.35–6.35`（on-river）、`7.91–10.11`（off-river）、
  `55.84–56.60`（on-river）、`57.20–59.53`（off-river）。
- 航行偏差（当前 360°/s、无 snap）：

| 移动簇 | 环境 | mean | p50 | p90 | max | >30° |
|---|---|---|---|---|---|---|
| 0–2.20 | on-river | 0.7° | 0.5° | 1.7° | 2.8° | 0 |
| 4.35–6.35 | on-river | 0.3° | 0.1° | 1.1° | 1.7° | 0 |
| 7.91–10.11 | off-river | 14.0° | 0.9° | 56.5° | 175.6° | 45 帧（7.90–8.17） |
| 55.84–56.60 | on-river | 0.0° | 0.0° | 0.0° | 0.1° | 0 |
| 57.20–59.53 | off-river | 46.8° | 6.3° | 146.3° | 180° | 135 帧（57.19–57.61、58.77–59.18） |

所有 >30° 都在“从静止起步后新航向与旧船头相反”的 0.26–0.5 s 转身窗口内；正常直航/弯道（含 off-river
加速段 8.25 s 之后）偏差 p50 0.1–0.9°、p90 1.1–1.7°。**方向源正确，问题是起步转身太慢。**

- root 平滑（同一 trace）：root-stock 差 mean 0.06 / p90 0.00 / p99 1.65 / max 5.12（p90=0 因为大部分时间静止）；
  在 60 fps 移动帧：outRoot 单帧步长 p50 4.20 / p90 9.03 / p99 12.12 / max 12.55，
  与 stock 差 mean 0.46 / p90 0.87 / p99 1.83 / max 2.34。该段速度最高 ~847 单位/s，所以单帧步长大，
  但同步误差很小。

### 对这份 trace 离线套用“720°/s + 静止后 snap”（用日志中的 speed/yawTarget 重放）

| 策略 | n | mean | p50 | p90 | p99 | >30° 帧 | 持续 >30° 的区间 |
|---|---|---|---|---|---|---|---|
| 实机记录（360，无 snap） | 1468 | 13.63° | 0.37° | 56.53° | 168.76° | 180 | 7.90–8.17、57.19–57.61、58.77–59.18 |
| **snap 720°/s** | 1468 | **0.81°** | **0.14°** | **1.34°** | **2.79°** | **3** | 3 个单帧（7.90、57.19、58.77；AB 速度未更新） |
| snap 360°/s | 1468 | 0.85° | 0.14° | 1.45° | 2.92° | 3 | 同上 |

## 4. 图件与工具

- `BuildTemp/RiverScene/stage5-trace-view/heading_lab/heading_models.png`：
  bow 角度 vs 实际航向、偏差曲线、指标表（原 12/29 trace；含 snap 720 最终模型）。
- `heading_old_vs_new_fast.gif`（15.8–19.2 s）、`heading_old_vs_new_bend.gif`（4.4–8.0 s）：
  左=旧 corridor yaw，右=运动方向 yaw；灰箭头=实际航向；同一 alpha-beta root。
- `heading_old_vs_new_fast.gif` 快速段是 off-river：旧模型船头固定 90°，新模型沿实际航向转。
- 工具：`r5_ship_heading_lab.py`；`r5_ship_motion_lab.py` 的 `yaw_series` 已改为同一套
  “运动方向 + 720°/s + 静止 0.2 s 后 snap”逻辑（`--yaw-rate` 默认 720），root GIF 也使用它。

## 5. 实现与构建

`srv_unit_great_river_scale.cpp`：

- `kYawRate = 720°/s`；新增 `kHeadingIdleSnap=0.20s`；`kHeadingSpeedMin=10`。
- 状态新增 `headingMoved`、`headingIdle`；到港/rootTaken/teleport 复位。
- 起步 snap：`!headingMoved || headingIdle >= kHeadingIdleSnap` 时 `yawCur = yawTarget`；
  其余按 720°/s 限速；停船时继续把剩余角度转完并累计 idle。
- **临时 trace 已从源码移除**（trace 版本源码留在 `BuildTemp/RiverScene/stage5-trace-heading/srv_unit_great_river_scale_trace.cpp`，
  便于需要时再开）。

构建/部署状态（2026-12-30 13:12 左右）：

- **当前部署：临时 trace 构建** `stage5-trace-heading-server`，release SHA-256
  **`AFDFE4E536BF70701230F0372D0021F0A61B6727B6F1951EC40BE6D53DCFE663`**，13:10:52 部署；
  含 snap 720 修复 + trace 开启（`Logs\SP64\river-ship-trace.enable` 存在）。
  上一版 trace 构建 `689123C7…` 备份 `server.exe.bak_before_snap_20261230_131052`。
- **干净构建（无 trace）已就绪**：`BuildTemp/RiverScene/stage5-root-ab-server/bin/server.exe`，
  release SHA-256 **`5EB136BDB5AE7A25018689B6BB0894D7AC4785EC2CED6660E9B4E343F9D7A4E0`**；
  等下一次实机确认后部署，部署时会备份当前 trace 构建。
