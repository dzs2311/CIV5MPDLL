# R5 阶段 5：大河船运模型不显示（art row 未进库）修复（2026-12-30 12:06）

## 1. 现象

陆军单位下大河（embarked on a Great River plot）时应显示**单艘运输船**模型
（`ART_DEF_UNIT_SP_RIVER_TRANSPORT_GALLEY/GALLEON/TRANSPORT/WAR_CANOE/LONGBOAT`，
一成员版本；普通海面仍是 stock 两成员 Galley/Galleon/Transport），但实机下大河后
**船运模型完全不显示**（单位旗还在）。11:34 与 12:03 两次运行都能看到。

这与“旗子/模型不同步”是两件事：前者是 root 平滑/走廊投影造成的（见
`R5_STAGE5B_YAW_MODEL_REPORT.md`、`R5_STAGE5B_ROOT_MOTION_REPORT.md`），
本报告是**运输船 art row 根本不在数据库里**。

## 2. 根因（有日志与数据库实证）

1. `DB/GreatRiver/SP_GreatRiver_ArtDefines.xml` 用的是 stock art 文件的 schema：
   `<GameData><UnitArtInfos><UnitArtInfo>…`。但引擎的 `UpdateDatabase` XML 序列化器要求
   表元素下是 `<Row>` / `<Delete>`，因此整份文件被拒绝，**一行也没插入**。
   `Logs\Database.log`（12:03 运行，游戏内时间 2688.328）：

   ```
   [2688.328] Database::XMLSerializer (DB/GreatRiver/SP_GreatRiver_ArtDefines.xml): 'Row' or 'Delete' expected, got 'UnitArtInfo'.
   ```

2. 引擎实际生成的 `Cache/Civ5DebugDatabase.db`（12:03:56）里：
   - `ArtDefine_UnitInfos` 共 **287** 行，*没有任何* `ART_DEF_UNIT_SP_RIVER_TRANSPORT_*` 行；
   - `ArtDefine_UnitInfoMemberInfos` 共 390 行，同样没有这些行。
   （`Civ5CoreDatabase.db` 是基础库 204 行，不含 mod 行，正常。）

3. `srv_units_core.cpp` 在 `greatPlot && (u.flags & kFlagEmbarked)` 时把 `ui.art_row` 从
   stock row 改成上述 `ART_DEF_UNIT_SP_RIVER_TRANSPORT_*`（5 个映射，与 `EmbarkedRow`
   可能产生的 5 个 row 一一对应）。art row 不存在时：

   - render `UnitRenderer::prepare()` 先用 `rowOf()` 拿到显式 `art_row`（`rowOf` 对非空
     `u.art_row` 直接返回 Ok），再 `loadRow()` → `ArtResolver::resolve_uncached()` →
     `art.cpp` 返回 `UnitCode::NoArtRow`（`no ArtDefine_UnitInfos row …`）；
   - `up.status` 失败后直接 `continue`，**该单位不产生任何 draw**，也不计入 core 的
     `not_drawn`；
   - 启动的 `pre-check` 只检查 295 个 (unit type × style × era) 的解析结果，**不检查**这 5 个
     只在绘制时换入的 art row，所以日志显示 `295 art rows, 0 failed`、`not_drawn=0`、
     `drawn_units=74492`，看起来一切正常。这就是为什么之前查日志查不到原因。

## 3. 修复

用 **SQL** 插入 art row（游戏里其他 mod 如 `精英兵种 - 万斛神舟` 的
`SQL/wtx_ArtDefines.sql` 也是 `INSERT INTO ArtDefine_UnitInfos …`）：

- 新增 `(1) CIV5MPDLL/DB/GreatRiver/SP_GreatRiver_ArtDefines.sql`
  - `ArtDefine_UnitInfos`：5 行，`Type` 为 5 个 `ART_DEF_UNIT_SP_RIVER_TRANSPORT_*`，
    `DamageStates` 从对应 stock row 复制（Galley/Galleon/Transport = 1，War Canoe/Longboat = 3），
    `Formation = NULL`（内置 Default；stock 的 `TwoBigGuns` 是给两艘船的，不能用于单成员；
    与 stock 单成员船如 Frigate 一样）。
  - `ArtDefine_UnitInfoMemberInfos`：5 行，`NumMembers = 1`，member 分别指向 stock 的
    `ART_DEF_UNIT_MEMBER_GALLEY / _GALLEON / _TRANSPORT / _U_POLYNESIAN_WAR_CANOE / _U_DANISH_LONGBOAT`
    （这些 member 的模型/动画已被 stock 两成员 row 使用；单成员 row 只改数量）。
- 删除 `(1) CIV5MPDLL/DB/GreatRiver/SP_GreatRiver_ArtDefines.xml`（无效 schema，保留只会继续报错）。
- `(1) CIV5MPDLL/(1) CIV5MPDLL.civ5proj` 的 `OnModActivated/UpdateDatabase` 和 `Content`
  引用改为 `.sql`。
- 部署（`MODS\(1) CIV5MPDLL (v 72)\`）：
  - `DB/GreatRiver/SP_GreatRiver_ArtDefines.sql` 已放入；旧 `.xml` 已移除；
  - `.modinfo`（备份 `*.modinfo.bak_before_riverart_20261230_120604`）：
    - L148 `<UpdateDatabase>` 改为 `DB/GreatRiver/SP_GreatRiver_ArtDefines.sql`；
    - L305 `<File md5="5B4891F28A92482136AAA1F6433C7907" import="0">` 改为同名 `.sql`；
  - 旧 XML / 旧 modinfo 备份在 `BuildTemp/RiverScene/stage5-riverart/backup_20261230_120604/`。
  - **本次修复只动 DB/描述文件，不改 server 二进制**；之前部署的 server 已包含换 art row 的代码。

## 4. 验证

- 真实引擎 DB 副本 `Cache/Civ5DebugDatabase.db`（12:03:56，修复前）跑 SQL 后：
  `ArtDefine_UnitInfos` 新增 5 行，`ArtDefine_UnitInfoMemberInfos` 新增 5 行；每行
  `NumMembers=1`、member 的 `ArtDefine_UnitMemberInfos.Model` 都存在：
  - Galley → `Assets/Units/Galley/Galley.fxsxml` (Scale 0.14, Sea)
  - Galleon → `Assets/Units/Galleon/Galleon.fxsxml` (0.12, Sea)
  - Transport → `Assets/Units/Transport/Transport.fxsxml` (0.11, Sea)
  - War Canoe → `U_Polynesian_War_Canoe.fxsxml` (0.07, Sea)
  - Longboat → `U_Denmark_Longboat.fxsxml` (0.10, Sea)
  - 复跑 SQL 结果不变（幂等：5 行 / 5 行）。
  - 样本：`BuildTemp/RiverScene/stage5-riverart/Civ5DebugDatabase.before.db`、`.after.db`；
    校验脚本输出见会话记录（同上表）。
- 另外用 mock SQLite 库（表结构取自 `Assets/SQL/Civ5EngineDatabaseSchema.sql`）验证了 SQL 语法与
  行数。
- XML 校验：修改后的 `.modinfo` 和 `.civ5proj` 用 Python ElementTree 解析通过。
- **需要重启游戏**：游戏启动时从 mod 文件重建数据库（`Cache/Civ5DebugDatabase.db` 在启动时写），
  改完后当前进程不会生效。重启后应：
  - `Logs\Database.log` 不再出现 `SP_GreatRiver_ArtDefines.xml` 的 `XMLSerializer` 错误；
  - `Cache/Civ5DebugDatabase.db` 的 `ArtDefine_UnitInfos` 出现 5 行 `ART_DEF_UNIT_SP_RIVER_TRANSPORT_*`；
  - 陆军单位下大河后显示**一艘**运输船（不再是两艘，也不再是无模型）。
- 若之后仍看不到船：先看 `Civ5DebugDatabase.db` 是否有这 5 行，再看 render/doc；
  必要时再在 `srv_units_core.cpp` 的换 row 处加 `has_row` 回退（缺行时保留 stock row 而不是换成
  不存在的 row），但那需要重建 server，本次未做。

## 5. 备注

- `SP_GreatRiver_ArtDefines.xml` 的旧文档/报告（`R5_STAGE5A_REPORT.md` 等）里“XML 已加入
  UpdateDatabase”只说明条目在 `.modinfo` 里；实际该文件被引擎拒绝而从未生效。现在以 SQL 为准。
- 同时期另一个会话在 `srv_unit_great_river_scale.cpp` 上做 root alpha-beta 平滑
  （`R5_STAGE5B_ROOT_MOTION_REPORT.md`，12:06:10 部署 `A6BC0474…`）；与本次 art 修复互不影响。

## 6. 续：art row 进库后仍不显示——controller 与 draw 的成员数不一致（2026-12-30 13:29）

`12:23` 运行（重启后，`Civ5DebugDatabase.db` 已有 5 行 SP art row，Database.log 无 XMLSerializer
错误）里出现新的拒绝日志（`render.log` 12:25:49，`server.log` `[162.495]`）：

```
LOUD: units: UnitRefused: unit (0, 155665) UNIT_SPARTAN300:
BadInput: figure 1 of 1 (ART_DEF_UNIT_SP_RIVER_TRANSPORT_GALLEY): not drawn
```

本秒 `refused=9420`（该单位每帧被拒）。13:15 的运行 `UnitRefused=0` 是因为镜头里没有下河单位，缺陷仍在。

原因：`UnitsCore::inputOf()`（动画控制器输入）对下河单位仍返回 **stock 两成员 row**
（`ART_DEF_UNIT_GALLEY`，`NumMembers=2`），controller 按 `art.figures()` 生成 figure 0、1；
`UnitsCore::buildList()`（绘制列表）只换了自己那份 `ui.art_row` 为 5A 的单成员
`ART_DEF_UNIT_SP_RIVER_TRANSPORT_*`。`draw.cpp::prepare` 用 1 个 member 检查 controller 给的
figures（含 figure 1）→ `BadInput: figure 1 of 1` → 该单位被跳过、整只不画。5A 只换了绘制侧，
没换 controller 输入侧。

修复提交 `771221b3`：

- `srv_units_core.cpp` 新增共用 `RiverTransportArtRow(row)`（stock 5 个 row → 单成员 SP row）。
- `inputOf()` 在 `embarked && m_frameGrid && plot 的 riverAnchors 有效` 时应用映射；
  `m_frameGrid` 由 `build()` 记录同一帧的 height field（`beginBody` 先 `build` 再 `animFrame`，
  controller 的 create 走 `inputOf`，同一帧同一 grid）。
- `buildList()` 改为调用同一 helper；两处都只在 `m_art && m_art->has_row(sp)` 时换 row，否则两边
  都保留 stock row（显示两艘船，而不是整只不画）。
- `extraOverride()` 的缩放查表 key 仍为 stock row（`SP64_GreatRiverShipSize`），未改。

构建/部署：

- HEAD `771221b3` 的干净 worktree release 构建 `BuildTemp/RiverScene/stage5-rivertransport-server`，
  `compile srv_units_core.cpp: rc=0`，SHA-256
  `A245D818654F5299881A4A1525ED8C83C5967A3F2DF6451A8A91617F816C1D0B`。
- 13:29:13 部署；被替换的旧 trace 构建 `AFDFE4E5…` 备份为
  `server.exe.bak_before_rivertransport_20261230_132913`；`river-ship-trace.enable` 已删除；
  本次构建不含 trace 钩子；`DB/GreatRiver/SP_GreatRiver_ArtDefines.sql` 与 `.modinfo` 保持 12:06 状态。
- 单文件 `cl` 编译通过；完整 release 构建通过。
- **待实机验收**：重启游戏后，单位下大河应显示**一艘**运输船；`render.log` 不应再出现
  `BadInput: figure 1 of 1`，`units totals` 的 `UnitRefused` 应为 0。

## 7. 续：水域 ↔ 大河 跨界时 controller 的 art row 不更新（2026-12-30 19:45）

实机反馈（部署 `362D30BC…` 之后）：

1. 单位在大河下水显示一条船，从大河进入水域后**没有船**，回到大河又一条船。
2. 单位在水域下水显示两条船，进入大河后**只有移动时显示一条船，停下不显示船**。

日志证据（同一构建 `362d30bc`，`built 2026-12-30T13:33:10`）：

- `20261230-192624-46808-1`（19:26–19:32）：`UnitRefused: unit (0,155665) UNIT_SPARTAN300`、
  `(0,163858) UNIT_SPEARMAN`、`(0,221209) UNIT_TASKFORCE_141`，均为
  `BadInput: figure 1 of 1 (ART_DEF_UNIT_SP_RIVER_TRANSPORT_GALLEY)`；totals `UnitRefused=18837`。
- `20261230-193434-59740-1`（19:34–19:39）：`UnitRefused: unit (0,40960) UNIT_MILITIA_ANCIENT:
  BadInput: no pose program for unit (0, 40960) figure 1`；totals `UnitRefused=20823`。

两种错误是同一件事的两个方向：

- **controller 的 art row 是创建时定下的**：`AnimFeed::doCreate` → `createOf` → `core.inputOf(r, u)`
  得到 `ev.unit.art_row`，此后 controller 一直按这份 art 生成 figure（`controller.cpp` 的
  `u->art.figures()`）。已有的重读只在 `kFlagEmbarked` 变化时发生（`m_heldEmbarked` 对比），
  而大河 ↔ 水域跨界只改 `plot`、不改 embarked 位，所以 controller 不会重读。
- 在大河上创建（SP row，1 成员 → 1 个 figure）→ 进入水域后 draw 用 stock 两成员 row
  （GALLEY，2 个成员）→ 第 2 个成员没有 controller 的 pose program →
  `no pose program ... figure 1` → 整只拒绝（现象 1：水域里没船；回大河两边又都是 1 → 一条船）。
- 在水域创建（stock row，2 成员 → figure 0、1）→ 进入大河后 draw 换用 SP row（1 成员）→
  controller 仍给 figure 1；`draw.cpp::prepare` 报 `figure 1 of 1` → 拒绝（现象 2）。移动时
  figure 1 的 program 常不是 single（fade/移动中），`AnimRunner::fillFigures` 只带 single 的
  figure，`u.figures` 不含 figure 1，所以移动时恰好没触发拒绝、只画 figure 0（一条船）；
  停下后两个 figure 都是 single，触发 `figure 1 of 1` 拒绝 → 不显示。这与用户描述一致。

修复提交 `2bb19b6b`（`srv_units_anim.cpp/.h`）：

- `AnimFeed` 记录每个 held unit 创建时的 `art_row`（`m_heldArt`，`doCreate` 写入、`doRemove` 清除）。
- `close()` 在已有 touched 循环之后，对每个 held unit 用 `core.inputOf(r, fresh)` 重算当前 art row
  （`m_frameGrid` 是本帧 `build()` 的 grid；同帧 `beginBody` 先 `build` 再 `animFrame`）；
  若与 `m_heldArt` 不同 → `doRemove` + `doCreate` 重建 controller 的该单位，让 figure 数跟随
  当前 art row（`m_c.rereads++`）。只对“controller 或表里至少一边是 embarked”的单位做，
  非下河单位跳过；战斗中（`m_hold.named`）和走回中的保留单位跳过。
- 这样：大河上 controller 用 SP row（1 figure）↔ draw 用 SP row（1 成员）= 一条船（移动/静止一致）；
  水域 controller/draw 都用 stock row（2 figures/2 成员）= 两条船；跨界当帧重建。
- `inputOf` 的 SP swap（`771221b3`）保留；`buildList` 的 swap + `has_row` 回退也保留。

构建/部署：

- HEAD `2bb19b6b` 的干净 worktree release 构建 `BuildTemp/RiverScene/stage5-rivertransport3-server`，
  `compile srv_units_anim.cpp: rc=0`、`compile srv_units_core.cpp: rc=0`，SHA-256
  `22D5DD80D6B29C5187236D635581611395A0A1B532F70B6F446497DF759E65A0`，19:45:20 部署。
- 部署前 server `362D30BC…` 备份 `server.exe.bak_before_rivertransport2_20261230_194418`
  （中途 19:44:18 的 `349D2B98…` 备份 `server.exe.bak_before_rivertransport3_20261230_194520`）；
  本次构建无 trace 钩子，`river-ship-trace.enable` 已删；SQL/modinfo 不变。
- **待实机验收**：
  - 单位在大河上（无论移动/停下）始终显示一艘运输船；
  - 从大河进入水域后显示两艘运输船，回到大河恢复一艘；
  - 从水域进入大河后，停下也显示一艘（不再消失）；
  - `render.log` 不再出现 `BadInput: figure 1 of 1` 或 `no pose program ... figure 1`，
    `UnitRefused` 应为 0。
