# 大河生成规则核对（2026-12-28）

问题：当前大河生成规则是否仍符合约定——上游必须有小河、可以有多个支流
汇入、长度足够、末端汇入足够大的水域，以及其他不自然之处。

核对对象：

- 生成器：`D:\Civ5Projects\SP\SuperPower\Super Power - Remaking of World Order (v 7)\Gameplay\Lua\Maps\AssignStartingPlots.lua`
  的 `SP_PlaceGreatRivers()`（SuperPower 仓库 `feat/great-river` HEAD
  `b123c75`，工作区干净；部署目录 `MODS\(2) Super Power ... (v 11)` 的
  同名文件哈希相同 `A74FDD1D…`）。
- 调用点：`MapGenerator.lua`：`AddRivers()` → `SP_PlaceGreatRivers()` →
  `AddLakes()` → `AddFeatures()`。
- 规则模拟器：`SuperPower/Build/GreatRiverTopology/simulate.lua`。
- 真实地图：A（152724）、B（173657）、IGE1（tag=5，18:28）、地图 C
  （tag=3，21:40）、22:51 最新实机快照（7976 plots）。

## 1. 当前生成器实际规则（HEAD b123c75）

| 项目 | 代码位置/常量 | 实际行为 |
|---|---|---|
| 候选地块 | `isRiverCandidate` | 草原/平原/沙漠、非丘陵、非山/不可通行、无城市/归属/资源/自然奇观/改良、且 `IsRiverSide()`；森林/丛林/沼泽/冲积平原允许，选中后清除 feature/improvement/route |
| 河系划分 | `compOf`/`compSize` | 按“河岸候选地块”的 6 邻接连通分量划分；每个连通河系只取 1 条链 |
| 长度 | `minChain=6`、`maxChains=8`、`lengthCap=max(6,min(16,floor(min(W,H)/5)))`、`maxLen=max(3,min(lengthCap,floor(compSize/3)))` | 128×80 地图 `lengthCap=16`；链长必须 ≥6 格；每图最多 8 条 |
| 上游 | `stockSourceAt`、`buildChain` 的 `source` | 链的每个候选必须在某处存在一条“上游 stock 细河边”，且该边 owner/other 都不在链内（`sourceBanks`）；只有存在 source 的路径才记为 best |
| 支流 | `branches=0`、`policy=single-stem-stock-source` | **单干**：`buildChain` 只返回一条简单路径；`e70dbc8` 明确移除了 midstream wide tributary generation |
| 河口 | `outlets`、`waterBodySize>=8` | 河口必须是下游 stock 顶点且 `toward:IsWater()`，所在水域连通块 ≥8 格 |
| 邻接约束 | `isWaterNeighbor`、`simple`、`fits` | 除河口外链上其他地块不得邻水；链是简单路径；不同链互不相邻；source 两 bank 不进入任何链 |
| 河岸细边 | `chosen` 清除循环 | 选中地块的 W/NW/NE 边全部清除，邻格指向选中地块的对应边也清除；`b123c75` 之后链上地块 `riverEdges` 为 0 |
| 流路 | `incoming`/`outlets` | 按 stock river 的 flow direction 有向追踪；`allowCrossing=false` 优先同岸，失败时 `true` 回退允许跨岸（未单独计数/记录） |

## 2. 规则模拟器结果（当前函数）

用 `r4_topology_sim.py` 从当前 `AssignStartingPlots.lua` 抽取
`SP_PlaceGreatRivers()`（447 行），跑 SuperPower 自带模拟器：

```text
SP_GR: candidates=216 components=4
SP_GR: best chains=1:9/54,4:9/54
SP_GR: chain=1 mouth=(8,9) len=9 target=9 component=1 size=54 upstream=(14,9) outlet=(7,9)
SP_GR: chain=2 mouth=(8,37) len=9 target=9 component=4 size=54 upstream=(14,37) outlet=(7,37)
SP_GR: chosen=18 grounds=2 min=6 branches=0 policy=single-stem-stock-source
VALIDATION PASS 9 0 0 9
```

模拟器断言：

- 无宽分支（`degree<=2`）、每个分量是一条连续链且恰有两个端点；
- 恰有一个“大水域”河口；
- 上游端点有存活的 stock 细河（`hasStockDock`）；
- 海洋系统（9 格）与 27 格大湖系统（9 格）生成；
- 无源细河系统与 1 格池塘河口系统不生成。

结论：**“上游必须有细河”“单干连续”“长度 ≥6”“河口 ≥8 格水域”在
生成器自身逻辑和模拟器中仍然成立**；`b123c75` 之后源边由链外两格拥有，
模拟器 `hasStockDock` 仍通过。

## 3. 约定与现实的差距

### 3.1 关键不符：多个支流汇入

当前生成器**不支持多个支流汇入**：

- 提交 `e70dbc8`（2026-12-24）明确写明“remove midstream wide tributary
  generation; a Great River is now one continuous stem from a thin-river
  source to a verified ocean or large-lake outlet”；`branches=0`、
  `policy=single-stem-stock-source`。
- 更早的 `117c3e6`（2026-12-24 13:21）曾允许“Y tributary branches and
  delta mouths”（主链外最多 4 条 3–6 格短支流、每条主链 2 条、Y 形汇流），
  但当天 21:02 的 `e70dbc8` 已将其移除。
- 现在选中链后，链上地块与邻格之间的细河边全部清除，只有上游 source
  边因两 bank 都在链外而保留；中途支流即使原本是 stock 细河也会在连接处
  被切断，不会汇入大河。
- 模拟器的断言本身也是 `degree<=2`（禁止分支），与“可以有多个支流汇入”
  不一致。

如果“可以有多个支流汇入”仍是硬约定，当前生成器**不符合**，需要决定：
恢复 Y 形宽支流（117c3e6 做法），还是允许 stock 细河支流在大河链的
corner/edge 处保留并接入（需要放宽 `chosen` 清除与 `sourceBanks` 规则，
同时处理渲染端接缝）。

### 3.2 上游细河

- 生成器要求 `stockSourceAt`；模拟器与 B/T5 旧地图都显示上游 source
  存在（B/T5 4/5 条链可检出；`(112,59)` 8 格链因 IGE 编辑/水域变化缺失，
  见 3.4）。
- `b123c75` 之后，source 边的两个 owner/other 都在链外，Great River
  地块自身 `riverEdges=0`；上游细河在上游端点 corner 接入，而不是沿
  Great River 地块的边接入。这样解决了 V1 的 `(66,18)` 源边与岸带重叠，
  但细河与主河道是 corner 对接，实机需要确认接头观感。
- 地图 C（IGE 编辑过）只有 2/5 条链在上游端点检到细河；另外两条链
  `(71,47)`、`(65,51)` 周围没有细河边，9 格链两端都邻海（`up=None`）。
  这些不是当前生成器的合法输出，而是 IGE 编辑后的状态。

### 3.3 长度

- 规则：`minChain=6`、`lengthCap=max(6,min(16,floor(min(W,H)/5)))`、
  `maxLen=max(3,min(lengthCap,floor(compSize/3)))`。
- 128×80 地图 `lengthCap=16`；72×48 模拟器 `lengthCap=9`（模拟链 len=9）。
- B/T5：5 条链长度 16、8、7、6、6 格（320–960 世界单位），全部 ≥6；
  A 旧地图有 5 格链（旧生成器/旧快照，非当前规则）；C 有 2 格链
  （IGE 编辑，见 3.4）。
- 风险：长河被 `lengthCap=16` 截断，最长只有 16 格（约 960 世界单位）；
  代码注释“aim at about two thirds of the river system”只在
  `compSize/3 <= 16` 时成立。若约定是“长河应占系统大部分长度”，
  当前上限偏短。

### 3.4 河口与“足够大的水域”

- 规则阈值 `waterBodySize>=8`；模拟器中 27 格湖通过、1 格池塘被拒。
- 但 `MapGenerator.lua` 的顺序是 `SP_PlaceGreatRivers()` **在
  `AddLakes()` 之前**：决定河口时湖泊尚未生成，因此真实新图的大河口
  实际上只能是既有海洋/既有水域；`AddLakes()` 之后才出现的湖不会被
  当作河口。B/T5 可检出的 4 个河口都是 7595 格海洋；A 旧地图有两个
  链以 1 格水域为口（旧生成器/旧快照，非当前规则）。
- 地图 C 有河口进入 10 格、29 格小湖，以及一条 2 格链进入 1 格池塘；
  1 格池塘违反 ≥8 规则，说明这是 IGE 编辑后的状态，不是当前生成器
  直接输出。
- 阈值 8 本身很小；如果“足够大”指更大的湖/海，可考虑提高阈值。

### 3.5 其他不自然点 / 风险

1. **IGE 编辑没有规则校验**：C / 22:51 地图出现 2 格链、1 格池塘河口、
   2 条链缺上游细河、1 条链两端都邻海，且两条链内部还有细河边（链 13
   内部 1 条边、3 个 corner 细河；链 11 内部 1 条边、2 个 corner 细河）。
   这些与 `branches=0` 的生成器输出不符，属于 IGE 手工修改后的状态；
   目前没有“编辑后重新校验/修复”的环节。
2. **`allowCrossing=true` 回退**：同岸搜索不够长时允许跨河岸续链，可能
   出现跨岸/锯齿形链；日志只打印 `best chains` 与 `len`，未记录哪些链
   使用了 fallback。
3. **每河系只取一条链、每图最多 8 条**：同一连通河系的其他长支流不会
   成为大河；长河被 16 格上限截断。
4. **选链只按长度**：没有宽度/流量权重，可能选到长支流而非主干；
   stock 河宽数据在生成阶段不可用，这是限制。
5. **上游 source 只校验一条入边**：不要求该细河上游有足够长度或真正
   源头；只要求 stock 流图在该 corner 有入边。
6. **B/T5 的 `(112,59)` 8 格链**：无河口、无上游细河；该处正是 V3
   `(113,59)` 附近，快照已被 IGE 编辑/水域变化影响，不能作为当前
   生成器的正常样本。

## 4. 真实地图审计（`r4_topology_audit.py`）

| 地图 | 链数 | 各链格数 | 链内分叉 | 上游细河（端点 corner/edge） | 河口接收水域格数 |
|---|---:|---|---:|---|---|
| A（152724，旧） | 4 | 11, 7, 6, 5 | 0 | 3/4（一条两端邻 1 格水域，`up=None`） | 7507, 7507, 1, 1 |
| B（173657，旧） | 5 | 16, 8, 7, 6, 6 | 0 | 4/5（8 格链无） | 7595×4，8 格链无河口 |
| T5（IGE1 18:28，旧） | 5 | 16, 8, 7, 6, 6 | 0 | 4/5（同 B） | 同 B |
| C（tag=3 21:40，新） | 5 | 13, 11, 10, 9, 2 | 0 | 2/5（13 格、2 格链） | 10, 29, 7562, 7562, 1 |
| 22:51 实机（7976 plots） | 5 | 13, 11, 10, 9, 2 | 0 | 2/5 | 同 C |

说明：

- 所有地图都没有“链内分叉”（`degree>=3` 的 Great River 地块为 0）；
  即当前/旧生成器都没有多支流汇入的宽支流。
- C 与 22:51 拓扑完全一致（同一张 IGE 编辑图，45 个 Great River 格，
  8 docks）；其中 2 格链、1 格池塘口、缺上游细河等不符合生成器规则，
  应为 IGE 手工编辑造成。
- B/T5 的 8 格链 `(112,59)…(113,54)` 无河口/无上游，位于 V3 区域，
  同样受到 IGE 编辑/水域变化影响。

## 5. 结论

| 约定 | 当前生成器 | 说明 |
|---|---|---|
| 上游必须有小河 | **基本符合** | 生成时强制 stock source；`b123c75` 后源边保留在链外上游 corner；模拟器通过；IGE 编辑可能破坏 |
| 可以有多个支流汇入 | **不符合** | `branches=0`，单干；`e70dbc8` 明确移除中途宽支流；中途细河支流连接被清除 |
| 长度要足够 | **部分符合** | 最小 6 格；但上限 16 格（128×80）/9 格（72×48），长河会被截短 |
| 末端汇入足够大的水域 | **基本符合** | 阈值 ≥8 格；模拟器拒绝 1 格池塘；实际新图因 `AddLakes` 在生成之后，河口只能是既有海洋/水域 |
| 其他不自然 | 有风险 | IGE 编辑无校验（当前 C 图有 2 格链/1 格池塘口/缺源边）；`allowCrossing` 回退未记录；每河系仅一链、最多 8 条、按长度选链 |

建议先决定“多支流汇入”是否仍要恢复；若要，需改 `AssignStartingPlots.lua`
（放宽 `sourceBanks`/清除逻辑或恢复 Y 形支流）并同步渲染端接头与
`simulate.lua` 的断言（当前断言 `degree<=2`）。在此之前，不建议把
“多支流”当成已验证能力。

工具：

- `r4_topology_audit.py`：读取快照，输出每条链的长度、端点、上游 corner
  细河、链内细河边、河口接收水域大小；
- `r4_topology_sim.py`：抽取当前 `SP_PlaceGreatRivers()` 并跑 SuperPower
  规则模拟器（输出 `BuildTemp/R4-runs/20261228-topology-sim/`）。

## 6. 2026-12-28 23:24 规则收紧：只保证上游细河、下游宽阔水域

按用户要求，当前阶段只保证“**上游必须是细河、下游汇入宽阔水域**”，
暂不改多支流、长度上限等其他规则。

改动（SuperPower 仓库 `feat/great-river` 提交 `6dd8b67`）：

1. **下游河口要求更宽水域**：`kMinMouthWater = 20`，`outlets` 从
   `waterBodySize(toward) >= 8` 改为 `>= 20`；10 格左右的小湖/池塘
   不再作为大河河口，避免“大河汇入小湖后下游仍是细河”的观感。
2. **上游源边必须是真正的细河，不是城邦/城市**：`stockSourceAt` 要求
   `up.owner/up.other` 都不是城市、且都无主（`GetOwner() == -1`）。
   生成时尚未放置城邦，这条是防御性检查；若生成器在城市之后被调用，
   不会再把城邦所在边当作上游源。
3. **上游端点与源边两格不参与城邦选址**：`SP_GreatRiverUpstreamPlots`
   记录每条链的上游端点 `c.chain[#c.chain]` 和 `source.owner/source.other`；
   `AssignStartingPlots:CanPlaceCityStateAt` 遇到这些地块返回 false。
   城邦仍可在大河下游/河口附近选址，但不能占住上游细河源。

验证（当前生成器函数，458 行）：

- 原模拟器：`VALIDATION PASS 9 0 0 9`（海洋与 27 格大湖两条链生成，
  无源细河与 1 格池塘系统被拒；上游 `(14,9)/(14,37)`，下游
  `(8,9)/(8,37)`）。
- 扩展小湖用例（新增 9 格湖 + 一条流入该湖的 stock 系统）：
  `VALIDATION PASS 9 0 0 9 0`，9 格小湖系统没有生成（阈值 20 生效）。
- 城邦源边用例（把海洋系统上游源边及附近地块标为 city/owner）：
  `VALIDATION PASS 0 0 0 9 0`，只剩 27 格大湖链；上游为城邦/有主时
  该链不再生成。
- 模拟器仍断言 `degree<=2`、单链单河口、上游端点有存活 stock 细河；
  多支流和长度规则未改。

部署：

- 更新后的 `AssignStartingPlots.lua` 已复制到
  `E:\Documents\My Games\Sid Meier's Civilization 5\MODS\(2) Super Power - Pillars of Sovereignty (v 11)\Gameplay\Lua\Maps\AssignStartingPlots.lua`
  （哈希 `658D02511026D50C150353DDE583749B2C6F66F1C3524C9C24A40C40D5E782AB`）；
- 旧文件备份：`AssignStartingPlots.lua.bak_r4_20261228_232530`
  （`A74FDD1D…`，20:37:40）。
- 该规则只影响**新生成的地图**；已存在的存档/IGE 编辑图不会自动重算，
  旧的坏链仍可能存在。

## 7. 2026-12-28 23:31 更正：回退第 6 节的过严改动

用户指出两点后，第 6 节的 `6dd8b67` 已全部回退（SuperPower 提交
`59ba0bc`，`git revert 6dd8b67`）：

1. **河口阈值 20 太大**：正常 `MapGenerator.lua` 顺序中 `AddLakes()` 在
   `SP_PlaceGreatRivers()` 之后，决定河口时实际只有海洋/大水域；
   原阈值 `waterBodySize >= 8` 已能排除 1 格池塘和极小水坑。20 会误伤
   10～19 格的中等湖泊（例如 C 图的 10 格、29 格小湖），所以恢复为 8。
2. **“城邦不能占上游”是错误方向**：城市/城邦在汇流处、河口都很正常，
   规则只应约束河道几何——上游必须接一条细河，下游必须汇入水域。
   已删除 `SP_GreatRiverUpstreamPlots`、`CanPlaceCityStateAt` 中的上游
   禁选检查，以及 `stockSourceAt` 中的城市/归属检查；城邦可以正常占住
   上游/汇流处。

当前生成器（回到 `b123c75` 规则）本身已保证：

- 沿 stock 有向水流从河口向上游追踪（`fd11bf4`）；
- 链必须有上游 stock 细河源边（`stockSourceAt`），且源边两 bank 留在
  链外（`b123c75`）；
- 河口必须是下游 stock 顶点且水域 ≥8 格（`outlets`）；
- 每图最多 8 条、单干、minChain=6（本次不改）。

验证：回退后重新跑模拟器 `VALIDATION PASS 9 0 0 9`（上游
`(14,9)/(14,37)`，下游 `(8,9)/(8,37)`；无源细河与 1 格池塘被拒）。
之前看到的“上游是城邦且没有细河、下游是细河”应来自更早版本
（`fd11bf4` 有向追踪之前）或 IGE 手工编辑的地图；若还有该存档，
可以直接用 `r4_topology_audit.py` 核对它的链端点和源边。

部署：已把 `AssignStartingPlots.lua` 恢复为 `b123c75` 版本并复制回
`MODS\(2) Super Power ...`，哈希 `A74FDD1D8E327051182373D5DAD3E633F8686501962F6F4B1FB0A5321DBD4B11`；
`6dd8b67` 版本备份为 `AssignStartingPlots.lua.bak_r4_20261228_233132`。
