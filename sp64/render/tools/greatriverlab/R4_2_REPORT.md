# R4.2 相邻河岸恢复与 Great River 登陆规则报告

日期：2026-12-28  
提交：`fdc4ef2e`（`fix(sp64): restore adjacent river banks and enforce Great River embarkation (R4.2)`）  
阶段回归目录：`BuildTemp/R4-runs/R42test3/`（R4.2 工作区）、`BuildTemp/R4-runs/R43a/`、`BuildTemp/R4-runs/R43b/`  
最终干净回归：`BuildTemp/R4-runs/20261228-R4.3-final/`（含 R4.2 + R4.3，`407961e0`）  
移动规则探针：`BuildTemp/R4-runs/R43-probe/run/`（日志 `Logs/Lua.log`）

## 1. 本阶段改动

### 1.1 相邻河格的旧谷河岸材质恢复（渲染）

`srv_greatriver.h` 的 `CarveChannel` 在原有 Great River 六边形旧谷恢复之后新增：

- 只处理非 Great River、非水域、非山脉的陆地格；当该格有相邻格被 Great River
  取代（`replaced` 位）时，说明原版细河漆可能跨过河岸落在本格。
  （2026-12-28 追加说明：材质 37 实为引擎的水域/海岸区域掩码，旧细河谷与
  湖海都带此掩码；见 `R4_4_REPORT.md` 第 4 节，这里“旧谷河岸漆”的称呼
  不准确，保护条件也需按水域/海岸区域复核。）
- 从本格自身干地内部（距中心 `extent < 18`）统计主导材质（至少 16 个样本），
  只把 slot 37（SP 地形色板的 legacy valley paint）且与旧河岸相连的样本恢复为
  该主导材质；同时保护仍存在细河边的岸（`side > 18`）。
- 连通扩散只沿相连的旧漆进行，不越界到受保护河岸；只改材质，不改高程，
  高程留给两遍剖面。
- 旧谷清理条件补上 `(hv >> 8) != normalByte`，确保只清理正常高度样本。

该修复针对 V1/V3 中“大河格旁边普通河格的浅色/绿色残留来自相邻旧谷漆”的
机制；它不会触碰真正的冲积平原、湖泊、海洋或仍有细河边的岸。

### 1.2 原版河岸 endcap 的几何折叠

`srv_greatriver_decals.h` 不再把 dock 附近的原版 `riverbank endcap` 贴图槽指向
`blank_texture_spec_decal` / `invisible` 贴图，而是把匹配 dock 的 endcap
三角形折叠为退化三角形（`v[1] = v[2] = v[0]`），保持贴花索引与 native walk
顺序不变。`blank spec` 不是透明漫反射贴图，这个改动消除了 endcap 可能显示
成错误色块的问题。

### 1.3 玩法侧 Great River 登陆/通行规则

- `CvPlot.h` 新增 `isEmbarkationWater()`：
  `(isWater() || isBigRiver()) && !IsAllowsWalkWater()`，注释明确“仅移动用；
  Great River 地块保留其陆地生物群系与区域”。
- `CvAStar.cpp`：`STAY_ON_LAND` 目标校验、`PathCost`、`PathValid`、
  `PathAdd`、`IgnoreUnits*`、贸易路线成本等统一改用 `isEmbarkationWater()`；
  水上移动力与“从非水域进入水域”的登船判断不再漏掉 Great River。
- `CvUnit.cpp`：`convert`、`move`、`canDisembark`、`canEmbarkOnto`、
  `canDisembarkOnto` 使用 `isEmbarkationWater()`；`canEnterTerrain` 拒绝
  没有登船科技（且不能全地形/悬停）的陆地单位进入 Great River；
  `canEmbarkOnto` 对没有 `canEmbark` 的队伍拒绝 Great River。
- `CvUnitMovement.cpp`：长城移动惩罚只对非 `isEmbarkationWater()` 目标生效。
- 新增 `r42_move_probe.lua`：在一次性 IGE1 副本上无头测试（不存盘），
  验证科技前后陆地单位、战船对 Great River 的移动与登船状态。

## 2. 验证

### 2.1 R4.2 工作区基线（R42test3）

- `manifest.json`：`git_head=39855684`（R4.2 改动尚未提交时），lab 构建
  `rc=0`，exe hash `e4c8041b47f1a445…`；A/B 两局 mode 0/1 与 12 个合成场景
  全部 `rc=0`。

### 2.2 R4.3 最终干净基线（20261228-R4.3-final，`407961e0`）

`manifest.json`：`git_head=407961e0`、`git_status=''`、lab 构建 `rc=0`，
exe SHA-256 `67d26b6a033e667b4f6fc2b6406ea5a3e5656b5e8db9afb39e80aac1f2675aa6`。

| 指标 | A (152724) | B (173657) | 与 R4.0/R4.1 一致 |
|---|---:|---:|---|
| mode 0 退出码 | 0 | 0 | 是 |
| mode 1 退出码 | 0 | 0 | 是 |
| 大河格附近水面顶点 | 29/29 | 43/43 | 是 |
| 原版细河共享边 | 8/8 docks | 9/9 docks | 是 |
| 主干与支流共享边 | 45 | 36 | 是 |
| 最大生成三角形面积 | 18.73 | 19.31 | 是 |
| 统一模式 docks / front / back | 8 / 8 / 0 | 9 / 9 / 0 | 是 |

12 个合成场景（isthmus、singlelake、twolakes、trough、network、lake、all、
source、none、two、mid1、mid2）全部 `rc=0`。

`trough` 场景新增断言全部通过：

```text
restored material samples=282
restored normal-height stain samples=2/2
adjacent stain cleaned=29, isolated paint preserved
```

### 2.3 Great River 移动规则探针（R43-probe）

使用 R4.3 服务端（`BuildTemp/R43server/bin`）与部署目录的 x64 core DLL，
在隔离目录只读加载 `IGE1.Civ5Save` 副本运行 `r42_move_probe.lua`：

```text
lua test ...\r42_move_probe.lua: ok
```

`Logs/Lua.log` 输出：

```text
Main: TEST active	0
Main: TEST land	false	false	false	false
Main: TEST land	true	false	true	false
Main: TEST ship	true
```

含义（依次为 `CanEmbark`、`CanMoveThrough`、`CanEmbarkOnto`、`IsEmbarked`）：

- 未研究光学时，陆地单位 `CanEmbark=false`、`CanMoveThrough=false`、
  `CanEmbarkOnto=false`；`MOVE_TO(89,46)` 后仍在 `(89,45)`，不能进入大河。
- 研究光学后，`CanEmbark=true`、`CanEmbarkOnto=true`；单位进入 `(89,46)`
  并登船，继续移动到 `(90,46)` 仍保持登船，回到 `(89,45)` 自动下船。
- 战船 `CanMoveThrough=true`，进入 `(89,46)` 后 `IsEmbarked=false`。

探针所有 Lua `assert` 通过，`run_server` 退出码 0。

## 3. 实机部署记录（R4.2）

- 构建：`BuildTemp/R42server/bin/server.exe`（12803072 字节，2026-12-28 21:04:48），
  SHA-256 `2DD94906B356570F79AEFDB734109C5A816E5DB1C7DF875DA5F5D966A61A3889`。
- 21:04 由 Codex 部署到 v72 的 SP64 目录；21:10:55 同批部署的 R4.2 玩法
  core DLL `CvGameCore_Expansion2_x64.dll` 更新为
  `8B65E1B3B79A23CCCA7CF4129BAA0ECA0F270014EA2776329C983ABC3A854918`
  （12042752 字节，与 `BuildTemp/R42kit/.../SP64/` 一致）。
- 部署前旧 core `481BC2818C8AA00E4443B0D028D4DDF831A4815F3AD195D142E245DEA074A046`
  与旧 server `1B5353A6…` 为 R3 版本；R4.3 部署时只替换 `server.exe`，
  core 保持上述 R4.2 版本不变。
- 21:40 的实机运行生成了 `tag=3`、`meshTag=3316391485`、
  `meshStage=final`、`terrainStage=preCarve`、`planStage=frozenPreCarve` 的
  快照（`plots=7976`，含 `.mat`/`.post.bin`/`.post.mat`）。该快照已只读复制
  到 `BuildTemp/R4-runs/20261228-live-214052/source/`，其中
  `river-snapshot-latest.json` SHA-256
  `0AA06CFBD0C31848781C52F5B4F63E4636240CE8616708B3B3D0D8D233B35A15`。
- 尚未有人工截图确认 R4.2 的实机观感；R4.3 的部署见 `R4_3_REPORT.md`。

## 4. 视觉用例状态

- **V1 `(66,18)` / `(67,18)`**：IGE1 存档确认 `(66,18)` 是大河格（荒漠）且保留
  E 向源细河边；R4.1c 的 full-hex/正常高度清理与 R4.2 的相邻河岸恢复分别覆盖
  “大河格内”和“邻格旧漆”两种机制。仍需实机截图确认。
- **V2 `(26,52)`**：IGE1 中确为 Great River 草地，继续用 R4.1/R4.2 实机复验。
- **V3 `(113,59)`**：IGE1 中是普通荒漠冲积平原河格，不是大河格；live R3 与
  R4.1 重建 mesh 在附近都没有截图中的直线水带。R4.2 的相邻河岸恢复可能覆盖
  其“邻格旧漆”部分，但直线水带本身仍无法用现有数据复现。
- **V4 `(46,41)`**：IGE1 存档中是水域，不是“丛林、河流”，不来自这局。

详见 `R4_LIVE_IGE1.md` 与 `R4_VISUAL_CASES.md`。

## 5. 未完成 / 下一步

- 未做 R4.2 实机截图验收；需要用户加载 `IGE1.Civ5Save` 实机确认 V1/V2。
- R4.4（两遍河床与绿色残留）、R4.5–R4.7（河岸美术、水面和 UV）、
  R4.8（动态更新与性能）、R4.9（验收清单）尚未完成。
- 源细河边保留规则仍按用户要求未改动，等待“清掉全部细河边”与
  “正式允许源边例外”的决定。
