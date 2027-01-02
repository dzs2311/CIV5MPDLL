# SP64 单位战斗绘制缺口审计

审计日期：2027-01-02（Asia/Shanghai）。对照：`sp64/docs/combat-parity-handoff.md`、当前工作区与
`ArtDefine_UnitMemberCombats` 实际数据、原版 `CivilizationV_DX11.exe`（SHA256 `A7B4F520...`）及反编译仓库
`D:\Civ5Projects\projects\civ5-decomp`。

本文件记录**这轮审计的结论**：哪些已经修了、哪些还没修、每条判断的原版代码证据。工作底稿（数据库事实、
反汇编摘录、构建与测试日志、三份专题报告）在 `BuildTemp/audit/`，该目录被 git 忽略；施工时请以本文件为入口。

---

## 0. 结论摘要

### 已修（本轮，未部署）

1. **`HasLeftRightAttack` 接入并门控舰船横转**：此前 VP64 0.1b10 移植把所有 `Domain="Sea"` 的成员都当成
   侧舷开火舰；当前数据库有 **25 个 Sea 成员没有这个标志**（12 个 0 + 13 个 NULL），其中 **21 个可参战**：
   9 艘潜艇（含核潜艇、U 艇、SSGN、水下航母等）和 12 艘现代/自定义水面舰（`MODERNDESTROYER`、
   `MISSILECRUISER`、`SP_052D`、`SPGR_MISSILE_BOAT`、`SPGR_NM02`、`SPUE_ABSALON`、`SPUE_SUPER_055_WARSHIP` 等）。
   原版 `Groups::Turn`（`0x6371d0`）只对 `member+0x4a`（`HasLeftRightAttack`）置位的图旋转 90°；未置位者
   保持 0° 偏移（朝向目标）。现在只有带标志的船横转，不带标志的船按普通"面向目标"转向并走完第二阶段、不会
   提前开火。
2. **`HasShortRangedAttack` / `HasLongRangedAttack` 直接参与 `Part::can_answer`**：此前只靠"是否有
   projectile 武器"推断。`ATGM_VEHICLE`（只有 Index 1 武器）、`NUCLEAR_ARTILLERY`、`REITER`（无武器行）
   在原版属于远程标志、SP64 却判成近战；现在按表标志计入。
3. **把交接表里剩余 7 个标志读入** `CombatArtRow` / `CombatMemberArt`：`HasLeftRightAttack`、
   `HasStationaryMelee`、`HasStationaryRangedAttack`、`HasIndependentWeaponFacing`、`HasRefaceAfterCombat`、
   `HasOpponentTracking`、`OnlyTurnInMovementActions`。表缺列时保持 `false`，不破坏旧模组/手写测试表。
4. **`HasRefaceAfterCombat` 接入战后朝向与归位槽**：`homeTurn()` 只在参与者 `member[0].reface_after_combat`
   置位（或攻击方进占时）才旋转归位槽并写 `CombatResult::turns`；`Reface` 的朝向按**每图自己的成员标志**决定
   （`FigureStep::keep_heading`，reface=0 的图保持原有朝向，不再被指向 -3/归位朝向）。进占（`kCombatAttackerAdvances`
   且防守方被消灭，或 `has_attacker_end_home`）强制前进方向，防守方永不强制。`CombatMemberArt` 的合成默认值
   仍为 true（保持旧测试/旧表行为），数据库 loader 按行写入真实值。新增 q1-q4 测试覆盖。
5. **武器表保留全部 `(Index, SubIndex)` 行**：同一 Index 的 Sub0/Sub1 不再互相覆盖。现有 `weapon()` 选择逻辑
   （空中目标取首行即机枪，地面目标优先 dropped 即炸弹；MECH/Hover 取 Sub0）因此拿到正确的弹种、`VisKill`、
   音效与命中时机。SubIndex 列可选：旧 TSV/手写表没有该列时回退旧的 Index-only 行为。新增 SubIndex 加载测试。
6. **`RangedAttackRadius` 读入**：`CombatMotion::ranged_attack_radius` 按 `3×AttackRadius` 设默认、正值行覆盖
   （9 行 72/265）。**尚未消费**，等待状态 5 再索敌规则与实机校准（见 §4.2）。
7. **`$(WEAPON)` 触发流改用与战斗编排相同的武器行**：`srv_trigger_stream.cpp` 不再自建 Index 0 单行表，
   改为从 `CombatArtTables` 选行（Air 对地 1180 → dropped 炸弹/火箭；攻城 1160 → `Vs_City` 行；否则第一条
   非 `Vs_City` 行，即 Index 0 SubIndex 0）；`CombatWeapon` 增加 `tag` 保存原始 `WeaponTypeTag`（Effect 的
   `$(WEAPON)` 用它，Sound 用有效 `sound`）。`trigger_scene.cpp` 的 SceneSubs 同步。已重新构建 server.exe
   （`BuildTemp/audit-server/bin/server.exe`，24 s，含以上全部改动，**未部署**）。
8. **舷侧开火方向与炮口归属（Steer 路径 8）**：VP64 移植丢掉了旧 SP64 在每次攻击 Action 前发送的
   `EventKind::Steer`（路径 8：1 = A 左舷/Fire_L，0 = B 右舷/Fire_R），导致桨帆战舰等侧舷舰的船体即使横转
   向敌，机枪/火炮动画仍按默认 B 舷播放，炮烟与炮弹从背敌一侧射出（"火炮朝空地"）。现恢复：setup 按
   DX11 `Groups::Turn`/带符号夹角规则为每个 Sea + `HasLeftRightAttack` 成员选舷并写入 `Fig::broadside`；
   `FigureStep::broadside` 随步骤发布，`buildEvents` 在该图攻击 Action 之前插入 Steer。同时把横转范围恢复为
   旧 SP64 的规则：双方已定位、非空战时，攻击/防守方的 Sea+`HasLeftRightAttack` 成员在**近战、远程、攻城**
   都横转向目标（此前移植版只对 `stockShip` 海军近战生效，远程舰会船头对敌、按侧舷动画开火）；带 `left_right`
   的远程舰横转沿用 4735 的中速 TurnRate，只有 `shipSide` 的海军近战船沿用 5099 的 `TurnRateMin`/按角度计时；
   `ship_stock_melee=false` 的旧旋钮路径与"陆战近战打海船不横转"保持不变。新增 `p8e` 测试（近战/远程/目标在
   右舷三种情况，检查选舷、Steer 值、Steer 位于 Action 之前、FightMotion 船体 yaw）；`p2` 的海船用例改为
   断言"无 1450 姿态，但有 1400 横转"。
9. **拦截者/伤害成员的效果 Art、姿态与倍率（本次）**：`srv_units_fights.h` 新增 `fightUnitSides(f)`（攻方、
   守方、拦截者、非城市伤害成员，去重），如下四处改用同一集合：
   - `srv_trigger_stream.cpp::fightArt`：为每个单位参战者解析并注册 `UnitArt`（含武器 Transfer 速度）；
   - `srv_fight_geometry.cpp`：`fightStarted` 把每个单位参战者登记进 `unitFight_`，`FightState::units` 保存
     名单供 `ownerEnds` 清理；`figure()`/`frameOf`/`boneTransform` 对拦截者不再落到单位根；
   - `srv_trigger_emitter.cpp::fightStarted`：每个单位参战者进入 `units_`（其触发器带战斗 owner/seq，随
     OwnerEnd 清理）；
   - `srv_effect_routes.cpp::fightStarted`：每个单位参战者进入 `fightOf_`（拦截者的弹道/命中特效按该战斗的
     飞行计划处理）。
   这样拦截机等第三方的 `figureScale` 不再回退 1.0、炮口/效果骨不再缺位。测试：`test_trigger_emitter.cpp`
   新增 `testFightParticipantUnits`（拦截者/伤害成员 `inFight`、记录 owner/seq、结束后清理）；`test_effect_routes.cpp`
   新增 `testFightParticipantUnits`（拦截者/伤害成员的 held/effect 走战斗路线）与 `testFightGeometryParticipants`
   （`FightGeometry` 对拦截者给出 `figure()` 位姿、`unitArt` 后 `figureScale` 取成员倍率、OwnerEnd 后移除）；
   `run_effect_routes_test.py` 的源码列表加入 `srv_fight_geometry.cpp`。
10. **`HasRefaceAfterCombat=0` 的战后朝向保持（本次）**：`srv_units_anim.cpp` 的 `motion(..., final=true)` 里，除
    原有的 5508 `homeTurn` 转向保持外，对 Reface 步骤带 `keep_heading`（成员 reface=0 且非进占）的参与者，用
    `FightMotion::pose(res.end, …)` 取首个存活图的末朝向调用 `WalkFacings::keepTurned`，使战斗结束后单位仍
    保持末姿态朝向（横转中的舰船不再在 End 瞬间弹回船头对敌，坦克车体也保持其朝向），直到下一次移动再转向，
    对应原版 `Prepare` 对 reface=0 成员不写朝向。附带兼容修正：`combat_tables.cpp` 中**表缺少新增标志列**
    （旧模组、手写测试 TSV）时 `reface_after_combat` 按 **true** 处理，保持旧“全员战后转向”行为；只有列存在
    时才按 DB 值（NULL 视为 0）；测试 `test_combat_flags` 相应断言。

### 仍需修（按优先级）

| 优先级 | 缺口 | 影响 |
|---|---|---|
| **P1（暂缓）** | `RangedAttackRadius` 已读入但未消费 | 原版状态 5 的 `FindNear` 用它（对手组内最近 item）；但当前库常规远程成员默认仅 24 世界单位（相邻格约 64），硬套成开火门槛会卡死常规远程攻击，且状态 5 入口只在部分路径确认。需先做原版录像/反编译确认，再决定限制哪类攻击。详见 §4.2 |
| **P2** | 武器 `ID` 选行已按目标类别与 Transfer 命中实现；Action 触发片段与非死亡 `$(WEAPON)` 仍按粗分 | 6xxx 已按 `0x00636340` 的 ID→`PROJECTILE`→SubIndex 0 选行：目标类别（Hover/Air 对地取火箭、攻城 Vs_City）+ 每个 Transfer 命中的 refid Effect 名（MECH 火箭/轨道炮可分）；死亡 Sound/Effect 的 `$(WEAPON)` 取实际击杀行的 sound/tag。Action 触发片段（Cobra/Apache 等）仍一次打击一行；非死亡触发器的 `$(WEAPON)` 未按 refid。详见 §4.3 |
| **P2** | `HasIndependentWeaponFacing` 没有对应"武器/上身瞄准"通道 | 原版状态 10 坦克车体不转、只有瞄准通道跟踪目标；SP64 没有单独的 weapon yaw，当前数据下保持 data-only 即可。详见 §4.4 |
| **P2** | `HasOpponentTracking` 未消费 | 原版只在**对手编队含 Sea 成员**的 look 状态下生效；7 行中 6 行是陆战防空/机枪，普通陆战不触发；SP64 站立时默认朝目标已近似。详见 §4.5 |
| **P2** | `HasStationaryMelee` 未消费（但**不需要**新规则） | 131 行中 92 行同时有短/远程标志（含坦克、火炮、防空、机枪、机械化/反坦克步兵），冗余；其余 39 行是纯近战骑乘，仍会被整队置 0xC 冲锋。**不要**把它折进 `can_answer`，也不要映射成"原地攻击"。详见 §4.6 |
| **P2** | `OnlyTurnInMovementActions` 未消费 | 63 行；39 行 rush 骑乘已由 `rider_run_stand` / `rider_stand_by_turn` 覆盖；其余 24 行（Cavalry、Cossack、Hussar、Camel Archer、Keshik、Bombard 等）未覆盖，但 SP64 移动即朝行进方向，暂无可见差异。详见 §4.7 |
| **P2** | 鱼雷/特效剩余核对 | 子特效 `0.14`、`HitEffectScale→成员倍率`、`ProjectileSpeed=2.0` 默认都已落实；拦截者/伤害成员的 art、姿态、倍率已修（见 §4.8）；剩 art/member 确实未知时的 1.0 回退（`heldScaleUnknown`/`artFails`）与 held→flight 的 Start 交接，需实机/日志确认 |
| **P2** | 空袭 `kCombatAirSweep` 未消费；城市齐射 0.5/0.1/0.6 仍是推定；陆战进占/俘获由 DLL 处理 | 见 §4.8、§4.9；需要实机对照 |

---

## 1. 当前状态与验证

- 已提交：`08392697`（`HasLeftRightAttack` 门控、ranged/`can_answer`、7 标志读取、审计文档）、
  `99d8593b`（`HasRefaceAfterCombat`、`(Index,SubIndex)` 武器、`$(WEAPON)` 触发流、`RangedAttackRadius`
  读入、选舷/Steer/远程舰横转，含 `p8e`/q1-q4 测试）、`43707de5`（审计文档）、`83c7a19e`（拦截者/伤害成员
  Art/`FightGeometry`/触发流/效果路线注册，见 §0 第 9 条）、`c2bd6a73`（`RangedAttackRadius` 暂缓说明）。
- 本次（未提交）：`HasRefaceAfterCombat=0` 战后朝向保持（`sp64/server/src/units/srv_units_anim.cpp`）、
  缺列旧表 `reface_after_combat` 兼容回退（`sp64/render/src/unitanim/combat_tables.cpp`）、
  `sp64/render/tests/unitanim/test_combat_flags.cpp` 断言更新、审计文档。
- 构建：干净构建在 `BuildTemp/audit-build`（Ninja + clang-cl 19.1.7 + lld-link，Release `/W4 /WX`）**通过，0 警告**。
  命令：`C5_EXE_TABLES=D:\Civ5Projects\SP\MPDLL\exe-tables`，PATH 加 VS2022 的 CMake/Ninja 与 `C:\Program Files\LLVM\bin`，
  `python -I sp64\render\build.py --build-dir D:/Civ5Projects/SP/MPDLL/BuildTemp/audit-build --config Release`。
- 测试（第三阶段改动后重跑）：**42 个测试程序全部通过**；**394 个 run case + 8,399 条 trigger_record 检查，0 失败**
  （`BuildTemp/audit/test-results-after-fix.tsv`）。基线（改动前）为 41 个程序、384 case，全过。
  新增/扩展：`test_combat_flags`（3 项：标志加载/缺列回退/SubIndex 保留）、`p8c`（未设舷舰 face-target）、
  `p8d`（无 projectile 武器的远程成员仍能 answer）、`p8e`（舷侧 Steer + 船体横转 + 远程舰横转）、
  q1-q4（HasRefaceAfterCombat 的朝向/归位槽/进占/混合成员/重排阵型）、controller 的 7 个标志透传断言。
- 服务端效果测试（本次改动后）：`run_trigger_emitter_test.py` **4732 passed, 0 failed**；
  `run_effect_routes_test.py`（本次源码列表加入 `srv_fight_geometry.cpp`）**412 passed, 0 failed**（含新增
  `testFightParticipantUnits` 与 `testFightGeometryParticipants`）。`trigger_scene.exe` 重新编译通过。
- 服务端场景测试 `test_scene_units.exe`（`build_units_tests.py --out BuildTemp/audit-units --c5render
  BuildTemp/audit-build`）：**103 of 112 cases passed**；9 个失败为走行/移动喂送类
  （`anim_file`、`positions_walk`、`positions_quiet_rule`、`positions_f7`、`walk_heading_bent`、
  `walk_heading_negative`、`merge_walk_held_fight`、`walkopen_feed`、`afterwalk_feed`），断言均为
  `Kinds(f) == "move:…"` 等行走事件，与战斗朝向无关；本次改动前的同一构建为 102/112（`motion_melee` 因
  缺列回退修正而恢复通过）。这 9 项是否为更早移植/并行改动遗留未单独对比基线。
- 已安装的 `server.exe`（`MODS\(1) CIV5MPDLL (v 72)\DLL\SP64\server.exe`，MD5 `F7D485ED32E57A1082043358A57502EC`）
  是 15:03 的 `guard-server` 构建，**包含已提交的 unitanim 移植（95c53c78），不包含本轮全部改动**；
  本轮未重新部署，避免与并行的大河改动/安装流程冲突。游戏/服务器当前未运行。
- 本轮完整构建的新 server：`BuildTemp/audit-server/bin/server.exe`（13,949,440 字节，18:28:23，
  MD5 `65BD0E0EBCD374B63D0DE50AD22C0BD1`），含 `HasLeftRightAttack`/`can_answer`/reface/SubIndex/
  `$(WEAPON)`/Steer/横转/拦截者与伤害成员注册/战后朝向保持全部改动；**未部署**（modinfo 哈希与并行安装
  流程需一并更新）。

---

## 2. 本轮改动说明

### 2.1 表读取（`combat_tables.cpp` / `combat.h` / `controller.cpp`）

- 新增一次独立查询读取上述 7 个标志；列缺失时静默回退默认值，不影响既有列。
- `CombatArtRow` 与 `CombatMemberArt` 各加 7 个 `bool`；`CombatMemberArt` 另加 `ranged`（短/远程标志），
  在 `Controller::combatFigures()` 里逐一透传。
- 这样后续规则（reface、RangedAttackRadius、瞄准通道）可以直接消费，不必再查库。

### 2.2 `HasLeftRightAttack` 门控（`combat.cpp`）

- 新增 `broadsideShip(pi, f) = shipSide(pi, f) && mem(pi,f).left_right`：
  - **只门控**四分之一转向、`keep_yaw`、按角度计时的 `0xF` 阶段；
  - `stockShip`/`shipSide` 的"不接敌、不冲、进占终点"行为保留给所有 Sea 成员（当前 DB 中所有可战 Sea
    成员都有 `HasShortRangedAttack=1`，故原版的 stay 位 `0x100` 仍然成立；这不是由 `Domain` 本身推出的，
    若将来有既无短/远程又无原地近战的 Sea 行，需要重新核对）。
- 未设舷的舰船在海军近战里**不再直接 `Look→Ready`**，而是像原版一样进入第二阶段：做一个朝向目标的
  `0xF` 转向（0° 偏移，`keep_yaw=false`），然后走 `1440` 停步与 `1600` 入场。这样混合编队（带舷 + 不带舷）
  不会让未设舷舰提前开火。`ships_approach=false` 的旧旋钮分支已恢复（`knobShip`），避免旋钮行为回退。
- 注意：`FightMotion::pose` 对站立图本来就朝目标/对手中心，所以"不横转"不等于"保持战前朝向"；测试按
  "面向目标且无 90° 横转"断言（`p8c`），避免旧的错误措辞。

### 2.3 `can_answer` 改用表标志（`combat.cpp`）

- 在成员循环里 `if (m.ranged) P.can_answer = true;`，同时保留 projectile 武器推断（兼容手写表/其它数据）。
- 影响 `type2_` / `answer4_` / `holds()` / `owed`：ATGM_VEHICLE、NUCLEAR_ARTILLERY、REITER 这类"有远程标志
  但没有 Index 0 projectile"的成员现在按原版归为可应答侧；测试 `p8d` 覆盖"有 ranged 无 projectile"的
  攻击方原地开火、防守方按 type 4 上步，并用去掉标志的对照组确认其会重新变成 type 2 冲锋。
- **不**把 `HasStationaryMelee` 并入 `can_answer`：39 行纯近战骑乘只有 `+0x4b`，折进去会把骑兵从冲锋改成
  原地，和原版整队 `0xC` 的实测相反。

### 2.4 舷侧开火方向（Steer 路径 8）与远程/攻城横转

**现象**：桨帆战舰（Galleass / `SPGR_GALLEY`）打战舰，名义上侧舷开火，但攻击时船体正对敌方（或已横转），
火炮/炮烟却朝空地（背敌一侧）开火。旧 SP64 的 `ffe2ad6c` 已用"选舷 + Steer 路径 8"修过；`95c53c78` 移植
VP64 0.1b10 后，`buildEvents` 只发 `Action`/`Kill`，不再发 `Steer`，且 `turnFirst` 的横转只限 `stockShip`
海军近战，远程舰改回船头对敌，于是问题重现。

**证据**：交接文档 §3 "姿态与动作图共用选舷结果。当前 Steer 路径 8 的选择值 1 对应 A 左舷，0 对应 B 右舷。
核过桨帆战舰和威尼斯变体"；`ffe2ad6c` 在 `setup()` 用 DX11 `637229/63E6B0` 的带符号夹角算 `f.broadside`，
在 `turnFirst` 加 `broadside * π/2`，并在 `buildEvents` 里对 1100/1140/1160/1180 的 Action 之前发
`EventKind::Steer`（`a = side > 0 ? 1 : 0`）。模型侧：`GRGalley.fxsxml` 的 `Fire_L` 绑定 ec
1100/1140/1160/1180，`Fire_R` 绑定 2100/2140/2160/2180，`SHIP_ATTACKS.dge` 按路径 8 选 A/B；`Controller::apply`
对 `Steer` 设置 `opts.v[7]=weight, v[8]=a`（`controller.cpp:748`），所以只要战斗事件里带上 Steer，动画图
与炮口骨/炮烟就会切到与船体同一舷。

**本轮实现**（`combat.h` / `combat.cpp`）：

1. `Fig::broadside`（+1 = A 左舷，-1 = B 右舷）在 `Sim::setup()` 中按旧 SP64 的算法计算：参与双方都已定位、
   非空战；用单位 `facing_yaw` 与"本方中心 → 对方中心"方向的带符号夹角（`cross = fx*uy - fy*ux > 0` 取 B，
   否则 A；`dot` 越界也取 A）给每个 Sea + `HasLeftRightAttack` 成员定舷。双方都算，攻守一致。
2. `broadsideShip(pi, f)`：Sea + `left_right`、双方已定位、非空战、角色为攻/守；条件为 `shipSide(pi,f)`
   （0987 海军近战，`ship_stock_melee` 仍生效）、`kCombatRanged`（远程攻击/被远程攻击）、或对方是城市
   （攻城近战/远程）。`ship_stock_melee=false` 的旧路径不再横转（保持旧旋钮测试）；陆战近战打海船不横转。
3. `turnFirst` 用 `f.broadside` 决定转左/右（fallback 为原来的"离航向更近的一侧"），`keep_yaw=true`；
   `by_angle` 仅在 `shipSide` 时启用（5099 的海军近战实测），远程舰横转用 4735 的中速 `TurnRate`。
4. `FigureStep::broadside` 在 `step()` 里从 `f.broadside` 发布；`buildEvents` 在该图攻击 Action（1100/1130/
   1140/1160/1180）之前插入一个 `EventKind::Steer`，`a = side > 0 ? 1 : 0`，`figures={fi}`（同一时间、同
   一图；稳定排序保证在 Action 之前）。与旧 SP64 的发射时机一致。
5. 测试 `p8e`：① 近战（面对面，双方都 `broadside=+1`，Steer=1，FightMotion 打击时船体 yaw 为目标方位
   +π/2）；② 远程（`kCombatRanged`）：船体横转（keep_yaw move）、Steer=1、打击时 pose yaw = 目标方位+π/2；
   ③ 目标在右舷（初始朝北、目标在东）：`broadside=-1`、Steer=0、船体转回北向（目标仍在右舷）。`p2` 的海船
   用例改为"没有 1450 姿态，但有一个 1400 舷侧横转，on/off 帧级相同"。

**仍待实机确认**：远程舰横转的转向时长（本实现用 4735 中速，非 5099 的 `TurnRateMin`）、目标在正前/正后
时的舷选择是否与用户所见一致、以及各船型 `Muzzle_L/R` 系是否与 `Fire_L/R` 一一对应（交接 §3 只核过桨帆与
威尼斯变体）。

---

## 3. 字段覆盖总表（`ArtDefine_UnitMemberCombats`，36 列 / 501 行）

完整逐列说明见 `BuildTemp/audit/port-gaps.md` §1；这里只列有结论的项。

| 字段 | 当前数据 | 本轮/现状 | 结论 |
|---|---|---|---|
| HasShortRangedAttack / HasLongRangedAttack | 259 / 89 行为 1 | 读取 → `ranged`、武器 projectile、`can_answer` | 本轮修正 `can_answer` 仅靠武器的偏差 |
| **HasLeftRightAttack** | 78=1；Sea 75=1 / 12=0 / 13=NULL | **本轮读取并消费**（横转门控） | 已修 |
| **HasStationaryMelee** | 131=1（92 行同时短/远程；39 行纯 near/骑乘） | 本轮读取，data-only | 当前数据无行为缺口；见 §4.6 |
| **HasStationaryRangedAttack** | 0 | 读取，data-only | 无数据；仅影响瞄准分支 |
| **HasIndependentWeaponFacing** | 101=1（Sea 76 行，含全部 75 个带舷行） | 读取，data-only | 武器/上身瞄准门，不是横转门；见 §4.4 |
| **HasRefaceAfterCombat** | 351=1 / 150=0（Sea 3/100，Air 1/29，Hover 7/10，land 340/362） | 读取并消费（归位槽 member[0] 门控；Reface 逐图保持朝向；进占强制） | 已修（待实机确认）；见 §4.1 |
| **HasOpponentTracking** | 7=1（6 行陆战防空/机枪 + `SPGR_NM02`） | 读取，未消费 | 仅对 Sea 对手生效；见 §4.5 |
| **OnlyTurnInMovementActions** | 63=1（39 rush + 24 非 rush） | 读取，未消费 | rush 已覆盖；见 §4.7 |
| RangedAttackRadius | 9 行显式（72/265），其余默认 `3×AttackRadius` | **已读入，未消费** | 状态 5 再索敌规则待校准；见 §4.2 |
| AttackRadius | 28 行（全 Air 45/64/135） | 读取 → `melee_reach` | 近战 reach 正确；空战不使用 |
| MoveRadius / ShortMoveRadius / MoveRate / ShortMoveRate / TurnRateMin/Max / ReformBeforeCombat | 有值 | 读取 | 移植已用；TurnRateMin/Max 用于战斗转向 |
| TurnFacingRateMin/Max | 63 行 15/20 | 读取 | **战斗代码不读**；SP64 用于行走 yaw；无战斗缺口 |
| ChargeRadius | 0 显式（默认 9） | 未读取 | 全 EXE 无读者，死数据 |
| RollRate* / LOSRadiusScale / AltitudeDecelerationDistance | 全 0 | 未读取 | 无数据 |
| PitchRate* | 1/1 | 未读取 | 可忽略 |
| TargetRadius / TargetHeight | 3 / 199 | server 的 `srv_fight_geometry` 读取 | 命中几何已用 |
| DisableActions | 383 全空串 | 未读取 | 无影响 |
| LastToDie / RushAttackFormation / HasCollisionAttack / AttackAltitude | 有值 | 读取 | 移植已用 |

武器表另见 §4.3（`SubIndex` 已保留；触发流 `$(WEAPON)` 的 `ID`/行动行选择仍待修）；
`ProjectileChildEffectScale=0.14`、`HitEffectScale→成员倍率`、`ProjectileSpeed` 默认 2.0 已在 `6650b2bd`
及 effects 路径落实。

---

## 4. 仍需修的项（证据与建议）

### 4.1 `HasRefaceAfterCombat`（战后朝向 / 归位排列方向）——已修（待实机确认）

**原版证据**（详见 `BuildTemp/audit/flags-reface-range.md` §2）：

- `0x63d3a0`（`FUN_0063d2d0` / `StartAll`）与 `0x6418cc`、`0x641a7f`（`FUN_006417e0` / `Prepare`，
  由 `Battle::Step` 在战斗结束时 `0x643a4d` 调用）两处读取 `Kind+0x4f`。
- 每个幸存者战后朝向：`Prepare` 在**自身** `Kind+0x4f` 置位时把朝向设为 `atan2(front)+π/2`；否则保持已有朝向
  （`0x10` 标志/进占特例强制）。
- 归位槽方向：`StartAll` 仅当编队 `member[0]` 的 `+0x4f` 置位时沿 `group.m_kFront`（对手方向）排槽；
  否则沿编队当前 `m_fAngle`。
- 进占情形（`bAll` / 0x10 标志）两者都强制朝对手方向。
- 当前 DB：**351 行 = 1，150 行 = 0**（按域：Sea 3/100、Air 1/29、Hover 7/10、land 340/362 为 1/总数）。
  0 的行覆盖绝大多数舰船与飞机（Sea 97/100、Air 28/29），以及坦克/现代装甲、机动 SAM/ATGM/反坦克步兵等陆战单位。

**本轮已改**（`combat.cpp` / `motion.cpp` / `combat.h`）：

1. `Sim::refaceForced(pi)`：攻击方进占时强制面向对手（`has_attacker_end_home`，或
   `kCombatAttackerAdvances` 且防守方被消灭）；只作用于攻击方，防守方永不强制。
2. `Sim::homeTurn()`：参与者 `member[0].reface_after_combat == false` 且非进占时返回 `false`——
   `CombatResult::turns` 无条目、归位槽不旋转（按单位当前朝向）；`homeTable()` 的配对与槽位随之不转。
   重排阵型（`relaid`）分支保持原样（实机 5591 的坦克重排后仍停在重排线）。
3. `Sim::step()` 给每个 `FigState::Reface` 的 `FigureStep` 写 `keep_heading = !member.reface_after_combat
   && !refaceForced(pi)`：逐图按自己的成员标志；`FightMotion` 对 `keep_heading` 的 Reface 不压入 -3 目标，
   图保持上一朝向（面向对手的站姿）。reface=1 的图照旧转到 -3 / homeTurn 朝向。
4. `CombatMemberArt::reface_after_combat` 合成默认值为 **true**（保持旧测试/旧表 "全部转向" 行为）；`CombatArtRow`
   仍 false 默认、loader 按行写入 DB 值，`controller.cpp` 透传。真实 DB 351=1 / 150=0。
5. 测试 q1-q4（`test_combat_special.cpp`）：reface=0 攻击方无 turn、走未转槽位、Reface 保持朝向且
   FightMotion 朝向不变；reface=1 对照正常转；进占强制攻击方、不强制防守方；混合成员（成员 0 决定槽位、
   各图决定 Reface 朝向）；`relaid` + reface=0 保持重排朝向。

**仍待实机确认**：坦克/现代装甲近战与步兵近战的战后朝向；海军/空军 reface=0 的归位槽是否与现有
`walk_home_turned` 观测兼容（之前的录像校准样本多是步兵/骑乘）。若实机发现某类单位的槽位与预期不符，
可把 `homeTurn` 的 member[0] 门控单独做成 `CombatParams` 旋钮回退，逐图 `keep_heading` 不受影响。

### 4.2 P1：`RangedAttackRadius`（状态 5 的重新索敌半径）——已读入，未消费

**原版证据**（`flags-reface-range.md` §3）：

- `0x63d939`（`SetItemState` 状态 5）把 `Kind+0x10` 拷到 `item+0x44`；
- `0x6435ef`（`Continue` 状态 5）把它平方后作为 `FindNear` 半径（`0x64361d` → `0x648d60`）找最近的对手图；
  找到后 `SetItemState(item, 10)`（`0x643689`）并 `SetStateWhere9c(2,5,10)`。
- 加载默认：`3 × AttackRadius`；当前 DB 9 行显式值（72 / 265），其余按默认（24，或 135/192/405）。
- 这是战斗动画的目标再获取/何时进入攻击，不是 DLL 的射程/AI；此前把它当"纯 AI 数据"的判断是错的。

**SP64 现状**：已读入 `CombatMotion::ranged_attack_radius`（`combat_tables.cpp`：AttackRadius 之后先设
`3×attack_radius`，再用正值行覆盖；缺列时保持 3× 默认）。**尚未被 `look()`/`pickTarget()` 消费**；近战
reach 仍只用 `attack_radius`。

**后续改动前必须核实的风险（2027-01-02 复查）**：

- `0x648d60`（`FindNear`）确认是"在对手组里找半径内最近的 item"：半径平方后与 item 坐标的平方距离比较。
  若把 `RangedAttackRadius` 当作"必须落在半径内才能开火"的硬门槛，**当前库里弓兵/步枪兵等 RangedAttackRadius
  为 NULL、默认 24 世界单位，而相邻格约 64 世界单位**，会把所有常规远程攻击卡死；这与原版实际表现和
  VP64 已验证的"远程攻击者原地开火"矛盾。
- 静态调用点还显示状态 5 的 `SetStateOnFree(…, 5, 0)` 在 `EndTurns` 里只出现在"攻击方阵亡、防守方存活"
  （`f_00640f70.cpp:264`）和拦截者（group 2，:277）两处；普通远程攻击者的状态 5 入口还没追清。因此不能
  简单把"状态 5 的 FindNear 半径"套成 `look()`/`pickTarget()` 的射程门槛。
- 结论：`ranged_attack_radius` 保持只读入、不消费；先在原版实机录像/日志里确认真实远程攻防的
  `item+0x10` 与对手图距离、以及 72/265 行（MECH/ATGM/SPMECH/XCOM 等）的开火时刻，再决定它约束的是
  哪一类攻击（可能只是状态 5 的再索敌，而非普攻距离）。风险高，暂不改行为。

### 4.3 P1：武器 `SubIndex` 丢失（空战 / 直升机 / MECH）——已修（表加载 + 触发流 + 6xxx 投射物 ID 选择）

**原版证据**：`f_00500730.cpp:470-482` 按 `(Index, SubIndex)` 逐行读入 `m_aakWeapons[6][2]`；
`LoadWeapon`（`f_004fd4a0.cpp:211-225`）把 `ID`（字符串 CRC/数值）存进 `m_iId`。当前 DB 有 **28 组**
`(member, Index)` 两行（SubIndex 0/1）：

- 25 个 Air/Hover 成员（`FIGHTER`、`JETFIGHTER`、`INTERCEPTER`、`UAV`、`ATTACKAIRCRAFT`、`DIVEBOMBER`、
  `AMERICAN_APACHE`、`COBRA_GUNSHIP`、`HELICOPTERGUNSHIP`、`CARRIER_FIGHTER_*` 等），Index 0：
  Sub0 = `BULLETHC` 机枪（VisKill 1/1、`FIGHTER_MACHINE_GUN_HIT`、非 dropped）；Sub1 = `EXPLOSIVE` 炸弹/火箭
  （`ID=PROJECTILE`、`IsDropped=1`、`TargetGround=1`、ProjectileSpeed 3.0、VisKill 25/50、`EXPLOSION200POUND`）。
- 3 个陆战成员 `MECH`、`SPMECH`、`SPUE_JUFORTRESSHEAD`：Sub0 VisKill 5/12，Sub1 VisKill NULL。

**本轮已改**（`combat_tables.cpp`）：

- 读 `SubIndex`（列缺失的旧表回退 0，行为不变），所有武器行按 `(Index, SubIndex)` 保存、按此顺序进
  `CombatArtRow::weapons`；4777 的 extra 列和 `VisKill` 列也按同一 key 合并。
- 原有 `Sim::weapon()` 的选择（target 在空中取首行 = 机枪；对地优先 `dropped` = 炸弹；无 dropped 则首行）
  现在拿到的是正确行：战斗机空对空用 `BULLETHC` 1/1、不再带 `EXPLOSION200POUND`；对地用 dropped 炸弹行；
  `MECH`/`SPMECH` 取 Sub0 的 VisKill 5/12；直升机同理。
- 新增 `test_combat_flags::each_subindex_of_one_weapon_index_is_kept_in_order`（两行同 Index 都保留、字段各自
  正确），并调整 `NoTables`/`FlagTables` 按列名回值。

**本轮已改（触发流）**：`srv_trigger_stream.cpp` 的 `Subs::memberWeapon` 改为从 `CombatArtTables` 取成员武器
（删除自建 Index-0 表）：`domain == "Air" && ec == 1180` 取第一条 `dropped`；`ec == 1160` 取 `vs_city`；
否则第一条非 `vs_city`（Index 0 SubIndex 0）；`CombatWeapon::tag` 存原始 `WeaponTypeTag`，Sound 用有效
`sound`、Effect 用 `tag`。`trigger_scene.cpp`（测试替身）同步同一规则；`trigger_scene.exe` 重新编译通过，
`BuildTemp/audit-server/bin/server.exe` 重新构建成功（24 s）。

**6xxx 续查（2027-01-02，反编译 `0x00636340` / `0x00636380` / `0x004fc720`）**：

- 原版按图选行：`figure+0x5c` 是成员 Kind 基址（= `member+0x150`；`SetItemState` 的 `0x63d939`
  从 `kind+0x10` 读 RangedAttackRadius），`figure+0x64` 是该图当前武器 Index。武器行在 `member+0x1bc`
  （= `kind+0x6c`），每个 Index 有 2 个 SubIndex 行、每行 0x40：
  `+0x00` Usage 位集、`+0x04` ID（m_iId）、`+0x08/+0x0c` VisKill、`+0x10` ProjectileSpeed、`+0x14/+0x18` turn、
  `+0x1c` HitEffect、`+0x20` HitEffectScale、`+0x24` HitRadius、`+0x28` MissSlop、`+0x2c` ChildEffectScale、
  `+0x30` AreaDamageDelay、`+0x34` ContinuousFire、`+0x35` WaitForEffectCompletion、`+0x36` TargetGround、
  `+0x37` IsDropped、`+0x38` tag、`+0x3c` sound。
- `0x00636340(figure, id)`：先用 `0x004fc720(kind, Index, id)` 在该 Index 的 2 个 SubIndex 行里找
  `m_iId == id`；未命中再找 `m_iId == 0xc89ba0ad`（按 `0x47e030` 的 CRC32（init 0xffffffff、无 final xor）
  算得 = **CRC32("PROJECTILE")**）；仍未命中取该 Index 的 SubIndex 0。`0x00636380(figure)` 直接取 SubIndex 0。
- `ID` 的语义是**投射物/效果资源名**：`LoadWeapon` 对字符串取 CRC、整数取原值、空串取 SubIndex。故
  `ID=PROJECTILE` 行是"未点名具体效果时的通用炸弹/火箭"，`MECH` 的 `ART_DEF_VEFFECT_MECH_ROCKET_PROJECTILE` /
  `ART_DEF_VEFFECT_TRAIL_RAILGUN_PROJ` 则对应点名效果。`effects/projectile.cpp::pickWeapon`（168-177）已实现
  同样规则（精确 ID → PROJECTILE → index 首行），并有 `test_projectile` 覆盖。
- 实机触发脚本（模组 `fx_triggers_cobra.ftsxml`、`fx_triggers_mech_juf.ftsxml`）：Cobra 的 ec 1100/1180/1160 中
  `FTimedTriggerTransfer`（命中/投射物交接）的 `refid` 指向 `GUNSHIP_ROCKET_PROJECTILE`；机枪
  `GUNSHIP_MACHINE_GUN_MUZZLE` 没有 Transfer；所以机枪只是枪口特效，造成伤害的是火箭。MECH/Jufortress 的
  ec 1100 同时有指向 `MECH_ROCKET_PROJECTILE` 与 `TRAIL_RAILGUN_PROJ` 的 Transfer。
- Usage 位集：`0xa2a258` 的 14 项实际是 `ShortRange, LongRange, VS_City, VS_Air, VS_Land, VS_Sea, "1"...`；
  `LoadWeapon` 解析 `Usage` 到 `m_uiActions`。但当前库表没有 `Usage` 列（`ArtDefine_UnitMemberCombatWeapons`
  21 列，核心/调试库均无），SQLite 读到的为空、位集为 0，所以原版当前数据下真正起作用的是 **Index + ID** 规则。

**6xxx 改动（投射物 ID 选择）**：

- `CombatWeapon` 增加 `id`；`combat_tables.cpp` 以可缺列查询读 `ID`（手写测试表缺列仍可载入）。
- `Sim::weapon()` 对非空中目标先取 `id=="PROJECTILE"` 行（再 `dropped`、再首个非 vs_city）；攻城仍先取
  `vs_city` 行。`srv_trigger_stream.cpp::memberWeapon` 与 `trigger_scene.cpp` 同步：ec 1160 先 `vs_city`；
  ec 1180/1160 再 `PROJECTILE`；再 `dropped`；否则首个非 `vs_city`。
- 影响：`JETFIGHTER`/`CARRIER_FIGHTER_*`/`INTERCEPTER` 等非 dropped 火箭的对地攻击、Apache/Cobra/
  Helicopter Gunship 等 Hover 对地攻击现在使用火箭行（VisKill 25/50 或 10/15、EXPLOSIVE），不再落到机枪/空行；
  `BOMBER` 的炸弹行 ID 为空，仍由 dropped 兜底；FLAMING_ARROW 攻城行不变；`MECH`/`SPMECH` 仍取 Sub0 火箭
  （其行没有字面 PROJECTILE，回退首个非 vs_city）。
- 测试：`test_combat_flags` 校验 ID 读入；`test_combat_special` 新增
  `a_hover_gunship_ground_strike_takes_the_projectile_row`（Hover 炮艇对地：瞄准命中 sound=EXPLOSION20POUND，
  VisKill 10/15 一次打掉多图；不再是 BULLETHC 机枪）；渲染 42 程序 **395 run case + 8,399 trigger 检查**
  0 失败；emitter **4732**、routes **412** 全过；`trigger_scene.exe` 重新编译；server 重建（MD5
  `3A5D286DADDBD77F9169CCA9E0921B2D`，19:24:43，**未部署**）。

**6xxx 追加（2027-01-02 晚：逐 Transfer 命中按 refid Effect 选行）**：

- `ActionTiming` 增加 `hit_effects`（与 `hits` 同序、可空）：`controller.cpp::combatClips` 在命中来自 Transfer
  触发时，于同一触发文件内建立 `Effect trigger id → event` 表，再按每条 Transfer 的 `refid` 取其 Effect 的
  `event` 资源名（如 `ART_DEF_VEFFECT_MECH_ROCKET_PROJECTILE`、`ART_DEF_VEFFECT_TRAIL_RAILGUN_PROJ`）填入；
  Action 触发的命中保持空。`sortHits` 一并重排，`startStrike` 的 hitless/5121 回退同步清空或复制。
- `Sim::weaponFor(pi, f, city, hitEffect)`：`hitEffect` 非空时先在各武器行里精确匹配 `CombatWeapon::id`，未命中
  再回退 `weapon()`（即目标类别 / `PROJECTILE` / dropped / 首个非 vs_city）。`landDue` 每个命中按自己的
  `hit_effects` 取行；因此同一攻击片段里的火箭命中用 Sub0、轨道炮命中用 Sub1。
- 影响：MECH/SPMECH/SPUE_JUFORTRESSHEAD（以及 NIMITZ/ENTERPRISE/SUPER_CARRIER 等 Index1 轨道炮行）的
  Transfer 命中按效果名分到各自行：火箭命中 VisKill 5/12，轨道炮命中 VisKill NULL→1 图、sound override
  `RAILGUN`；`JUFORTRESSHEAD` 的行 ID 为 `ART_DEF_VEFFECT_SPMECH_ROCKET_PROJECTILE`，触发文件写
  `MECH_ROCKET_PROJECTILE` 时精确匹配失败，回退 `weapon()` 仍取 Sub0 火箭，轨道炮命中精确匹配 Sub1。
- 测试：`test_combat_special::per_hit_transfer_effect_selects_the_weapon_row`（一个攻击片段两次 Transfer 命中
  `MECH_ROCKET`/`RAILGUN`，瞄准命中 sound 分别 ROCKET/RAILGUN）；渲染 **42 程序 396 run case + 8,399 trigger
  检查 0 失败**；emitter 4732、routes 412 全过；`trigger_scene.exe` 重新编译；`test_scene_units` 103/112
  （仍为原 9 个走行/喂送失败）；server 重建（MD5 `76AB56287B6E15DF7CEB7302405A73F9`，14,003,712 字节，
  19:32:34，**未部署**）。

**6xxx 追加 2（死亡 Sound/Effect 的 `$(WEAPON)` 取实际击杀行）**：

- `CombatHit` 增加 `weapon_sound` / `weapon_tag`（`Sim::land` 从该命中的 `l.w` 填入；VisKill 额外死亡记录清空
  `sound`/`effect` 时仍携带），因此每条死亡记录都带击杀行的有效 sound 与原始 tag。
- `FightWeaponRoles` 增加 `killed(seq, player, unit, figure, sound, tag)` / `killWeapon(...)` / `ended(seq)` 清理；
  `TriggerStream` 的 `onFightRun` 把 `r.hits` 中 `HitResult::Death` 的记录登记（`target_player/id/figure`），
  `TriggerStream::Subs::weapon()` 在 `strikerWeapon` 打开时对 Sound/Effect 的死亡触发优先返回该击杀行的
  sound（Effect 用 tag）。这修正了 Hover 炮艇被击杀时其 `AS3D_UNIT_HELICOPTER_GUNSHIP_IMPACT_$(WEAPON)` 用
  `BULLETHC` 而非火箭 `EXPLOSION20POUND`、MECH 被轨道炮击杀时用 `EXPLOSION20POUND` 而非 `RAILGUN` 的问题。
- 测试：`test_trigger_emitter` 的 `FightWeaponRoles` 用例新增 `killed/killWeapon` 断言（含 fight 结束清理），
  emitter **4737 passed**（原 4732，+5 checks）；`per_hit_transfer_effect_selects_the_weapon_row` 另断言死亡记录的
  `weapon_sound`/`weapon_tag`；渲染 42 程序 **396 run case + 8,399 trigger 检查** 0 失败；routes **412** 全过；
  `trigger_scene.exe` 重新编译；`test_scene_units` 103/112（原 9 个走行/喂送失败不变）；server 重建（MD5
  `D69E70F9FA4ECC784BEADCD8AEAA33A2`，14,013,952 字节，19:43:21，**未部署**）。

**仍遗留**：

- 命中来自 **Action 触发**的片段（Cobra/Apache 等机枪+火箭同一片段）仍一律用 `weapon()` 的单一目标类别行，
  不按触发/弹种细分；`landDue` 的 `l.projectile` 仍只由 `tm.transfer` 或 `dropped` 决定，非 dropped 的
  `PROJECTILE` 行对 Action 触发片段的弹道时间未由该行速度控制。
- Index 选择仍是启发式（空中目标/对地/攻城）；原版用 `figure+0x64`（由战斗状态/事件设定），尚未在 SP64 建模；
  Usage 位集因库缺列无法使用。
- 非死亡的 `$(WEAPON)`（如攻击/命中 Sound）仍按 ec 粗分（1100 空战、1160 攻城、1180 对地）；没有把单条
  触发器的 refid Effect 名字传给 `memberWeapon`。死亡 `$(WEAPON)` 已按实际击杀行（见上）。

### 4.4 P2：`HasIndependentWeaponFacing` 与武器瞄准通道

**原版证据**（`flags-facing.md` §1）：

- `0x6371d0` 的 `+0x4d` 是 `m_bBothSides`（同时写 side A/B 符号），不是横转门；横转门是 `+0x4a`。
- `FUN_0063fbe0`（`Turn`）在 `0x63fbeb` 检查 `+0x4d`，不置位立即返回；它写入的是转向指令 `item+0x38`。
- `FUN_0063e7e0`（`SetHeading`）把**车体** yaw（`item+0x4c`，按 `TurnRateMin/Max`）与**武器/上身瞄准**
  （`item+0x38`→`item+0x34`，按 `TurnFacingRateMin/Max` / `RollRate`）分开积分；`item+0x34` 是独立瞄准偏角。
- 状态 10（Strike）块 `0x641ff6..0x6420e0`：带 `+0x4d` 的坦克开火时车体朝向不变，只有瞄准通道跟踪目标；
  5、11 等状态也走该通道。

**SP64 现状**：没有独立 weapon yaw；`turnFirst` 只做开战前的整图转向；`combat.h` 里 `motion` 的
`turn_facing_rate_*` 目前只被服务器的行走 yaw 使用，战斗代码没人读。

**结论**：**保持 data-only**。想要"坦克炮塔/上身独立瞄准"需要新增一条 weapon/upper-body yaw 通道（输出到
控制器/姿态，而不是改 `FigState`/`FigureMove`）。在此之前，`left_right` 门控绝不能用
`independent_weapon_facing` 替代。当前 DB 中 75 个带舷 Sea 行全部同时有 `+0x4d`，所以船只侧舷横转不受影响。

### 4.5 P2：`HasOpponentTracking`

**原版证据**：唯一读者 `0x64216a`，位于 `TurnUnits` 的状态 1/2/3/4/14/15 的 look 块，且先决条件是
**对手编队**有 Sea 成员（`0x642127` 读对手 `group+0x2d41`）。命中时调用 `Face(item, group+0x2b78 目标向量)`；
否则保持当前朝向。7 行中 6 行是陆战 AA/机枪（Flak88、Volley Gun、AA Gun、Bazooka、Gatling、Machinegun），
普通陆战不执行；`SPGR_NM02` 仅在对海时可能触发。

**SP64 现状**：未消费；站立时默认朝目标（`motion.cpp`）已与"tracking 后的朝向结果"一致。**暂不需要改**；
若后续实机看到防空/机枪在对手为舰船时的持续朝向偏差，再按 `FigureMove::turn` 在 look 状态做目标朝向。

### 4.6 P2：`HasStationaryMelee`（交接材料的误读要纠正）

**原版证据**：

- `0x63e310`：`IsFlagged = Kind+0x4b（HasStationaryMelee）|| (figure+0x98 & 0x100)`。
- `0x63f6b0` 的 `UpdateTarget`：近战出界时，flagged → state 4（不发请求），否则 → state 12（0xC 冲锋）；
  state 4 还有"当前在 4 且对手 flagged → 10"的分支。
- 但 `FUN_00640f70` 的 `step==3` 在 `0x6412b2` 调 `SetStateOnFree(group0, 0xC)`，会把整支进攻方（未被 0x14
  跳过）强制置 12，所以**39 行纯近战骑乘（Knight/Cavalry/Lancer/Horseman 等）仍然会冲**。

**数据事实（当前 DB，已直接查询核对）**：

- `HasStationaryMelee=1` 共 131 行；其中 92 行同时 `HasShortRangedAttack=1` 或 `HasLongRangedAttack=1`
  （含 `TANK`：short=1、sm=1；`M4A3a`、`MAIN_BATTLE_TANK`、`ARTILLERY`、`MACHINEGUN`、`GATLINGGUN`、
  `ATGM_VEHICLE`、`MECH`、`MECHANIZEDINFANTRY` 等）；其余 **39 行是纯近战骑乘**（`RushAttackFormation` 非空）。
- `INFANTRY`：short=1、sm=NULL。**不要**把 `HasStationaryMelee` 当作"坦克 vs 步兵"的区分位——两者都靠
  `HasShortRangedAttack` 进入远程/type 1/4 分支（SP64 的 `holds()`/`answer4_` 已让攻击方原地、防守方上步）。
- 注意：`BuildTemp/audit/flags-facing.md` §3.4/§5 写"TANK sm=NULL"有误；实际 `TANK`/`M4A3a` 当前 DB 为
  `sm=1, short=1`（`ART_DEF_UNIT_MEMBER_TANK [(1, None, None, 1, None, 1, 0, None, None)]`）。这不改变
  "92 行冗余、39 行仍冲"的结论。

**SP64 现状/建议**：已读入 `stationary_melee` 但保持不消费。**不要**把它并入 `can_answer`（会把 39 行骑兵
变成原地）；若将来要模拟 look 阶段的 per-figure hold，可把 `flagged = stationary_melee || short_ranged ||
long_ranged || group_has_sea` 用于状态 4，但必须先确认整队 0xC 优先的时序。

### 4.7 P2：`OnlyTurnInMovementActions`

**原版证据**（`flags-facing.md` §4）：`SetHeading` 在 `0x63e85c`：若当前动作 != 1400 且请求动作
∈ {1400,1450,1120}（`0x6367b0`），整段转向更新跳过——等真正进入 1400 后才转。另一处 `0x64080a` 只跳过
`FUN_0063edd0`（副作用/触发类，不写朝向）。当前 DB 63 行：39 行 rush（恰为全部 rush 行）+ 24 行非 rush
（Cavalry、Cossack、Hussar、Camel Archer、Keshik、Bombard 等）。SP64 已用 `m.rush` 的
`rider_run_stand`/`rider_stand_by_turn` 复现 39 行"先站后跑"；24 行非 rush 未覆盖，但移动模型当前是
"移动即朝行进方向"，没有可延后的平滑转向项——**暂不加规则**。若将来加入平滑移动转向，用
`only_turn_in_movement && !ranged` 作为数据式子集。

### 4.8 P2：鱼雷/特效剩余核对

已确认（`port-gaps.md` §5）：`ProjectileChildEffectScale` 空/≤0 → 0.14（`projectile.h`）；普通潜艇成员倍率
0.16、核潜艇 0.10 来自 `ArtDefine_UnitMemberInfos.Scale`；`HitEffectScale` 未设时取发射成员倍率；
`ProjectileSpeed` 空 → 2.0；`srv_effect_routes.cpp` 注释与 `6650b2bd` 一致。

**本次已修**：`fightArt`/`FightGeometry::fightStarted`/`TriggerEmitter::fightStarted`/`EffectRoutes::fightStarted`
原来只认攻守双方，拦截者和伤害成员的 art 未解析、未映射到战斗、`figureScale` 回退 1.0、骨位回退到单位根；
现统一用 `fightUnitSides(f)` 注册全部单位参战者（见 §0 第 9 条），并新增三项测试。拦截机等第三方的效果现在
使用自己的成员倍率、位姿和炮口骨。

**仍剩余风险**：

- 真正 art/member 未知（`art.resolve` 失败、成员表找不到该图）时 `figureScale` 仍回退 **1.0**；需看
  `heldScaleUnknown` / `artFails` 计数与实机（拦截者注册后这一类应只剩 art 解析失败）。
- 挂载 → 飞行移交时可能只发移动记录，需确认首个 Start 及倍率；`srv_effect_routes.cpp:110-162` 有
  `heldScaleMember`/`heldScaleUnknown` 计数。

### 4.9 P2：空袭/城市/进占/俘获

- `kCombatAirSweep` 在 `srv_remote_feed.cpp:1634-1636` 采集但 choreography 未消费；制空扫荡目前按
  "melee + air，防守方为拦截单位" 处理，拦截者没有 `BATTLE_UNIT_INTERCEPTOR`，防守方飞机不算 flyer。
  需要实机确认扫荡是否独立还原；不要仅凭通用空战流程认定。
- 城市齐射 `city_strike_at=0.5` / `city_flight=0.6` / `city_stagger=0.1` 仍是推定值（`combat.h` 注释），
  `Eras.CityBombardEffectTag` 已有；按时代实机核对首发、间隔、命中与反击。
- `AttackerAdvances` / `DefenderCaptured` 由 DLL 的 `UnitMove` 与后续移动队列处理（`CvUnitCombat.cpp`
  400-411/448/624/703-712）；渲染只消费了船的 end-home 进占（`shipAdvance`）。陆战进占/俘获应在实机看
  移动队列与进占时机，不要从"渲染没消费位"推断游戏没进占。

---

## 5. 对交接材料（`combat-parity-handoff.md`）的纠正

1. **`0x100` 位不是 "Sea 成员"**：`0x63cafc..0x63cb14` 合并的是 `HasShortRangedAttack || HasLongRangedAttack ||
   参与方 +0x2D41`；`+0x2D41` 来自 `f_00500730:355-363` 的 `Domain==1`，即 **AIR**（`0=SEA，2=LAND/Hover`）。
   Sea 的位是 `+0x2D42`（`m_bOnWater`）。本 DB 中所有可战 Sea 行碰巧都有 `HasShortRangedAttack=1`，所以
   "未设舷也原地"在当前数据成立，但规则来源是短程标志，不是 Domain。
2. **`HasIndependentWeaponFacing` 不是横转门**：`0x6371d0` 读 `+0x4a`（`HasLeftRightAttack`）决定四分之一转；
   `+0x4d` 只写 `item+0x34`（以及 side A/B 符号）。本轮 `left_right` 门控正确，**不要**换成 `independent_weapon_facing`。
3. **"HasStationaryMelee = 坦克原地攻击"是误导**：坦克族在当前 DB 同时有 `HasShortRangedAttack=1` 和
   `HasStationaryMelee=1`（`TANK` 实为 short=1、sm=1；`INFANTRY` short=1、sm=NULL），原地行为来自
   短/远程分类（type 1/4、`answerer_holds`），不是 +0x4b；+0x4b 只有在 39 行纯近战骑乘上是唯一来源，而
   它们由整队 0xC 冲锋。
4. **`RangedAttackRadius` 是战斗动画参数**（状态 5 重新索敌半径），不是纯 AI；**`ChargeRadius` 全 EXE 无读者**
   （死数据）；`TurnFacingRateMin/Max` 在战斗代码中无人读（战斗转向用 `TurnRateMin/Max`，SP64 已对）；
   `HasStationaryRangedAttack` 当前 DB 全 0。
5. **`HasOpponentTracking` 以"对手有 Sea 成员"为前提**（`0x642127`），不是普通陆战标志；6/7 行为陆战
   防空/机枪。
6. **`OnlyTurnInMovementActions` 不只 rush 行**：63 行 = 39 rush + 24 非 rush；SP64 当前只按 rush 代理。
7. **`ships_approach=false` 旋钮**：本轮已恢复 `knobShip` 分支（此前一次未提交版本在 `turnFirst` 丢了它），
   默认值下不影响生产行为。

---

## 6. 实机复测建议（按优先顺序）

| 场景 | 观察点 | 对应缺口 |
|---|---|---|
| `MODERNDESTROYER` / `MISSILECRUISER` / `SP_052D` / `SPGR_MISSILE_BOAT` 近战（含被近战） | 不再 90° 横转，船头/舰体朝目标；开火时机不早于带舷舰（第二阶段） | 本轮 HasLeftRightAttack |
| `BATTLESHIP` / `GALLEASS` / `SPGR_GALLEY` 对潜艇/现代驱逐舰（混合编队） | 带舷舰仍横转，未设舷舰面向目标；双方开火顺序一致 | 本轮 + §4.4 |
| `ATGM_VEHICLE` / `NUCLEAR_ARTILLERY` / `REITER` 近战 | 攻击方原地、防守方上步（type 4），不再冲锋 | 本轮 can_answer |
| 坦克/现代装甲/机动 SAM 近战击杀；步兵近战 | 坦克战后保留车体朝向（不强制转向）、归位槽不转；步兵面向对手；进占时两者都朝对手 | §4.1（本轮已改，待实机确认） |
| MECH / ATGM / XCOM（72/265 半径）远程与近战 | 首次开火/再索敌时刻是否与之前不同 | §4.2 RangedAttackRadius |
| 战斗机拦截、战轰对地、武装直升机、MECH 近战 | 空对空用机枪（1/1、BULLETHC、不 dropped）；空对地用炸弹；MECH 5/12；同时看音效/特效标签是否仍错 | §4.3（表已修，触发流待修） |
| 坦克/火炮开火 | 车体是否保持朝向、只有炮塔/上身/瞄准跟踪（SP64 目前无此通道，预期仍有差异） | §4.4 IndependentWeaponFacing |
| 潜艇/核潜艇鱼雷发射→命中 | 本体/尾迹/水花倍率、首个 Start、`heldScaleUnknown`/`artFails` 计数 | §4.8 |
| 制空扫荡、城市齐射、陆战进占/俘获 | 动作码、路径、命中时间、进占/俘获时机 | §4.9 |

建议实机采用同一存档、同一镜头、关闭快速战斗，分别记录"原始安装（15:03 server）"与"本轮构建（若部署）"
的时间线；本轮未部署，因此实机对照前需先按 §1 命令构建并走安装流程。

---

## 7. 工作产物与证据索引

- `BuildTemp/audit/baseline.md`：干净构建、41 个测试程序的基线、安装包 hash 对照、真实构建目录
  `BuildTemp/RiverNativeProbe/render` 与 `guard-server/render` 的定位。
- `BuildTemp/audit/flags-facing.md`：HasIndependentWeaponFacing / HasOpponentTracking / HasStationaryMelee /
  OnlyTurnInMovementActions 的逐条反汇编证据与映射建议（含 §5 对交接的纠正）。
- `BuildTemp/audit/flags-reface-range.md`：HasRefaceAfterCombat / RangedAttackRadius / ChargeRadius /
  HasStationaryRangedAttack / TurnFacingRate 的证据与改动清单。
- `BuildTemp/audit/port-gaps.md`：36 列覆盖表、HasLeftRightAttack 与海军细节、can_answer 偏差、武器 SubIndex、
  鱼雷/空战/城市/进占、SP64 专有项（大河船、embarked、placement、server params）与优先级表。
- `BuildTemp/audit/test-results-after-fix.tsv`：本轮改动后 42 个测试程序的结果（393 run cases + 8,399
  trigger_record checks，全过）。
- 反编译/反汇编产物：`D:\Civ5Projects\projects\civ5-decomp\build\exe\dump\`
  （`0063d550`、`0063c890`、`00641eb0` 等，由 `python tools/c5d.py dump 0xADDR` 生成）。

关键地址速查：`00500730` 成员读取；`0063e310` IsFlagged；`0063f6b0` UpdateTarget；`0063d550` SetItemState；
`0063c890` 战斗初始化（0x100 位）；`006371d0` Groups::Turn（横转门 `+0x4a`）；`00640f70` EndTurns；`0063d2d0`
StartAll（`+0x4f`）；`006417e0` Prepare（`+0x4f`）；`0063fbe0` Turn；`0063e7e0` SetHeading（车体/瞄准双通道）。
