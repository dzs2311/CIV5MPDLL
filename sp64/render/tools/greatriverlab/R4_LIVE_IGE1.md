# R4 实机取证：本机部署快照与 IGE1 存档

日期：2026-12-28

用户表示无法另行提供截图对应快照后，在本机找到了真实部署目录与存档（文档目录被重定向到 `E:\Documents`）：

- `E:\Documents\My Games\Sid Meier's Civilization 5\MODS\(1) CIV5MPDLL (v 72)\DLL\SP64\`
  - `river-snapshot-latest.json/.bin/.mesh`：2026-12-28 18:28:35
  - `stock-river-5.txt`：18:28:33
  - `server.exe`：18:20:36（R3 部署版本）
- `E:\Documents\My Games\Sid Meier's Civilization 5\ModdedSaves\single\IGE1.Civ5Save`：18:28:41
- `E:\Documents\My Games\Sid Meier's Civilization 5\cache\Civ5DebugDatabase.db`：18:25:40

这些文件已只读复制到：

`BuildTemp/R4-runs/20261228-live-182835/source/`

`river-snapshot-latest.json` 的 tag 为 5，`stock-river-5.txt` 的 load 也为 5，两者配对；`IGE1.Civ5Save` 的 header 显示 turn 1、CIVILIZATION_ROME、2 mods（CIV5MPDLL v72、Super Power - Pillars of Sovereignty v11）、14 DLC。

## 存档 Lua probe（只读）

使用部署目录中与存档匹配的 x64 core DLL 在隔离 run 目录加载 `IGE1.Civ5Save`，只读 Lua probe 得到：
（可复现脚本：`r4_save_probe.lua`）

| 坐标 | 存档状态 | 对截图的含义 |
|---|---|---|
| (67,18) | terrain=0（草原）、plotType=2（陆地）、feature=-1、riverside=1、W/NW/NE 均为 0 | 普通陆地+细河边；本身不是大河格 |
| (66,18) | terrain=2（荒漠）、feature=25（Great River）、W=1 | 大河格保留 E 向源细河边，正好通向 (67,18) |
| (26,52) | terrain=0、feature=25（Great River） | 与 V2 的“大河、草原”一致 |
| (113,59) | terrain=2（荒漠）、feature=4（冲积平原）、riverside=1、W/NW/NE 均为 0 | 与 V3 的“冲积平原、荒漠、河流”一致；不是大河格 |
| (46,41) | terrain=5、plotType=3（水域）、feature=-1 | 与 V4 的“丛林、河流”不一致 |

结论：

1. **V1 对应的浅色格是 `(66,18)` 大河格**（荒漠地形，`terrain=2`），绿色斑块/浅色岸边应结合 R4.1c 的正常高度/六边形边缘材质清理来验证；`(67,18)` 是相邻的草原细河格，且源细河边由 `(66,18)` 持有。V1 与“preserved source edge”直接相关。
2. V2 的 `(26,52)` 完全匹配 IGE1 地图。
3. V3 的 `(113,59)` 也在 IGE1 地图里，但它是**非大河**的荒漠冲积平原河格；当前 R4.1/R4.1c 的大河格材质清理不会直接作用于它。用 live R3 mesh 与 R4.1 lab 重建 mesh 检查，该格中心都没有水面三角形，截图中横穿该格的直带无法由 live 快照的 mesh 复现；可能是截图前未保存的 IGE 编辑，或来自另一份地图状态。
4. V4 的 `(46,41)` 在 IGE1 存档中是海洋，不在这一局的截图状态里。

## 现有证据

- live 快照/save/probe 文件：`BuildTemp/R4-runs/20261228-live-182835/source/`
- lab 重放：`BuildTemp/R4-runs/20261228-live-182835/runs/mode1/`
- 叠图：`BuildTemp/R4-runs/20261228-live-182835/overlays/`
- 用 R3 live mesh 直接叠的 V3：`overlays/V3_live_r3mesh.png`

## 待实机验证

当前构建（R4.1e，含 material 快照）可放入部署目录后加载 `IGE1.Civ5Save` 复验；需同时确认：

- V1 `(66,18)` 的绿色斑块是否随 R4.1c 清理消失；
- V2 `(26,52)` 岸线与河床是否与截图问题改善；
- V3/V4 若仍存在，需要确认是否为未保存 IGE 编辑或另一局的状态；否则无法用 IGE1 数据复现。

本次仅新增 BuildTemp 下的分析副本等，未修改游戏存档、部署目录或仓库代码。
