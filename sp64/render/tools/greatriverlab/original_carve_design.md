# 把原版两遍开挖移植到 MPDLL CarveChannel 的设计（2026-12-27）

## 原版（反编译）与 MPDLL 现状对照

| 项 | 原版（exe 0x62E3C0/0x6324B0/0x6326E0） | MPDLL `srv_greatriver.h` `CarveChannel` |
|---|---|---|
| 高度数据 | `MapGrid+0x0c` `TileMap<uint16>`，世界 z = (v/255)×m_fScale | `HeightGrid.h`（uint16 采样，世界 z = h×sz/255） |
| 类型数据 | `MapGrid+0x4c` 字节层 | `HeightGrid.mat`（已 tap，`haveMat`） |
| 第一遍 | 河带内高度 := 水位剖面（w=1，可升可降）；newH ≤ 0x88B8 时按 4 对 src→dst 替换类型字节 | 目前：恢复旧河谷（把低于 tile 众数的陆地样本抬回众数、恢复材质众数），再把低于海平面的填到河床底线 |
| 第二遍 | 只降不升：new = old×(1−w)+(target−bump)×w；bump = sin(w2×π/2)×0.05/3；下限 0.23533989−0.06 | 目前：在河带下按 `BankCarveZ` 挖一个 bed（kCarveDepth 等），并做海岸权重衰减 |
| 影响范围 | 河带 + 两岸各外扩 15 世界单位（w 由 1→0 线性羽化） | 河带 + 外侧衰减到 kCarveOuterRadius=18 |
| 旧细河沟 | 第一遍把河带压到水位剖面时自然被覆盖 | 单独有“旧河谷恢复 + 旧沟填到 floor”逻辑 |

## 换算到世界单位（sz = 0.2 时）

- 归一化高度 1.0（65535）= 257 × sz = **51.4 世界单位**。
- `bump_max = (0.05/3) × 257 × sz = 0.8567` 世界单位（sz=0.2）。
- 下限 `floor = (0.23533989 − 0.06) × 257 × sz = 9.012` 世界单位（内陆 z≈11–12，通常不触发）。
- 羽化带宽 = 15 世界单位。
- 第一遍类型替换阈值：`newH ≤ 0x88B8`（35000 / 65535 = 0.534 → 27.45 世界单位）。

## 建议移植方式（在 CarveChannel 里新增一个 pass，而不是立刻删旧逻辑）

1. **输入**：对每条 `waterPriority<=1` 的 `RiverPath`，用 `BuildBankSections(rp,g)` 已有字段：
   - `centre`、`surfaceZ`（水位）、`leftFactor/rightFactor`、`scale`；
   - 半宽：`leftHalf = 8*scale*leftFactor`，`rightHalf = 8*scale*rightFactor`（若改用原版 0x632D00 的宽度公式，需先确定原始单位→世界单位的换算）。
2. **每采样点**（r,c）：
   - 找最近中心线段，得 `t`、`target = lerp(surfaceZ)`、`half = 横向所在侧的半宽`；
   - `lat` = 横向有符号距离；`ad=|lat|`；
   - 若 `ad <= half`：`w = 1`，`w2 = 1`；
   - 否则若 `ad <= half + 15`：`w = 1 − (ad−half)/15`；`w2 = clamp(3×(1−(ad−half)/15),0,1)`（这里用“岸线 w3=1、外侧 w3=0”的假设，待 `[3]` 权重解出后替换）；
   - 否则跳过。
3. **第一遍（塑形）**：`newZ = origZ*(1−w) + target*w`；若 `newZ <= 27.45` 按 cfg 的 src→dst 替换 `g.mat`；写 `g.h`（uint16 = round(newZ/sz*255) 或按 0..65535 归一化）。
4. **第二遍（下切）**：`bump = sin(w2*π/2) * 0.8567`；`newZ = origZ*(1−w) + (target − bump)*w`；若 `newZ > origZ` 取 `origZ`；下限 9.012；写 `g.h`；`g.mat` 写类型字节（查 aux 表，未命中写 0xFF）。
5. **与现有逻辑的关系**：原版没有“恢复旧河谷”这一步，因为第一遍直接把河带压到水位；但 MPDLL 是在 EXE 已生成地形后改高度，旧细河河谷可能比河带更宽，所以可保留“先把旧沟/旧材质恢复为 tile 正常值”的步骤（只处理 `ad > half+15` 的旧河谷区域），再用原版两遍处理河带与羽化带。这正是当前 `CarveChannel` 的“恢复 + 挖槽”的改进版：把挖槽形状换成原版公式。
6. **类型字节值**：`cfg.srcType[4]/dstType[4]` 由 `0x633D50` 从辅助类型表和常量构造，具体数值尚未解码；第二遍的类型字节来自 aux 表（未命中 0xFF）。在拿到这些具体值之前，可先只改高度、类型部分保持现状或后续补。

## 原型与验证

- `original_carve_proto.py`：合成地形上的两遍形状演示（band=target−0.8567，外侧 15 单位羽化，旧窄沟被填平）。输出 `repro/carve_synthetic_original_style.png`。
- 旧 v71 的 `river-snapshot-latest.json/.bin` 已不在（mod 目录改为 v72），需要新版本重新写出快照或提供新 dump，才能把原型套到真实地形上做前后对比。

## 风险/未决

- 列表 B 的 `[3]` 权重已解（Unicorn 仿真原版 0x62E3C0）：它是原版函数从未初始化的栈槽读出的值（写入钩子为空；栈填 1.0 则输出全 1.0，填 0.25 则全 0.25）。默认零栈下 `w3=0`，即 `bump=0`。本设计可取 `w3=0`（与原版默认仿真一致）或自选平滑剖面；不存在可还原的固定公式。
- 原版宽度单位（0x632D00 的 wA/wB）到世界单位的换算未确认；当前用 MPDLL 自己的 ribbon 半宽。
- 类型字节的 src/dst/aux 具体值未解码。
- 尚未修改 MPDLL 源码；先做原型与设计确认，再动 `CarveChannel`。
