# SP64 战斗动画对齐交接

## 新对话从这里开始

请先核对当前工作区和已安装版本，再对照原版 EXE 反编译仓库，追踪战斗配置从读取到实际控制动作的路径。优先复测海战接敌和受击朝向，同时用坦克与步兵验证原地近战的区别。保留现有未提交修改。不要根据某一艘船的观感给全体单位套固定距离、角度或缩放倍率。

目标是对齐战斗表现。除非另有证据，保持 DLL 的战斗结算、伤害、移动权和占领规则不变。最新测试版已安装，尚未收到这版的实机反馈。下文的异常来自上一版。

## 工作区和安装快照

| 项目 | 交接时的状态 |
|---|---|
| SP64 | `D:\Civ5Projects\SP\MPDLL`，分支 `feat/great-river-network`，HEAD `9b4dc0e0`，有 9 个未提交的代码和测试文件 |
| 大河模组 | `D:\Civ5Projects\SP\GreatRiver\SP Great River\SQL\Galley.sql`，交接时为未跟踪文件，注意保留 |
| 反编译源码 | `D:\Civ5Projects\projects\civ5-decomp\modules\exe\src\auto`，其中部分结构名和偏移标注为 GUESS |
| 实际游戏数据库 | `E:\Documents\My Games\Sid Meier's Civilization 5\cache\Civ5DebugDatabase.db`，随启用模组变化，按只读方式查询 |
| 安装根目录 | `E:\Documents\My Games\Sid Meier's Civilization 5\MODS` |
| 已安装服务器 | `(1) CIV5MPDLL (v 72)\DLL\SP64\server.exe`，MD5 `6E2F2A42603A327B8A41B562CB750B9E` |
| 已安装长桨舰 | `SP Great River (v 1)\SQL\Galley.sql`，MD5 `5C12A1469E3C66FC55E39A2C7B52F6F0` |
| 上一版备份 | MPDLL 下 `BuildTemp\NavalSP64-20270101-230815`，含上次替换前的程序、SQL 和清单，并非原版游戏 |

两份安装清单当时均已校验。新会话先做 git status、git diff 和文件哈希核对，避免与并行工作混淆。游戏或 server 正在运行时不要覆盖程序。

## 玩家观察与当前实现

1. 多种舰船曾出现船头对敌、炮烟从侧舷发出的错位。第一版修复后，受击舰仍会船头对敌，近战攻击舰会先航行到敌格中心再横向开火。
2. 最新版在双方位置已知且不涉及空战时，为启用 HasLeftRightAttack 的海军成员按较小转角选舷，攻守双方均参与。该成员跳过通常的近战接敌移动，受击方无需反击也能侧身。当前原地交战是候选方案，未证明原版完全不靠近。无侧舷标志的舰船仍可能走默认 ships_approach 路径。
3. 姿态与动作图共用选舷结果。当前 Steer 路径 8 的选择值 1 对应 A 左舷，0 对应 B 右舷。核过桨帆战舰和威尼斯变体，仍需逐船型验炮口。舰首与侧舷混合开火留到基础动作稳定后。
4. 长桨舰显示比例由 0.1263 调至 0.1400，约增加 10.85%。与桨帆战舰倍率相同不保证网格尺寸相同。只比较同镜头、同朝向的船体长度，另看桨宽和帆高。

### 已确认的配置差异

原版读取见 `f_00500730.cpp` 约 407–468 行。SP64 对照 [combat_tables.cpp](../render/src/unitanim/combat_tables.cpp) 与 [combat.cpp](../render/src/unitanim/combat.cpp)。下表是该次模组数据库中非零成员配置行数，不是故障数。读取字段只能证明有配置，不能证明每种单位如何消费它。

| 字段 | 行数 | 待查内容 |
|---|---:|---|
| HasStationaryMelee | 137 | SP64 未读取。用坦克和普通步兵对照，核实原地攻击和近战接敌的分支顺序 |
| HasStationaryRangedAttack | 0 | 未读取，当前样本不能验证启用行为 |
| HasIndependentWeaponFacing | 101 | 未读取。追踪武器与车身、船体各自的朝向，不能直接解释成所有炮塔都应旋转 |
| HasRefaceAfterCombat | 361 | 未读取。现有 Reface、归队和退出战斗后的摆放朝向需要分别核查 |
| HasOpponentTracking | 6 | 未读取。查目标移动或切换时的跟随条件 |
| HasLeftRightAttack | 79 | 已接入，选舷算法和接敌距离仍需原版证据 |
| RangedAttackRadius | 9 | 未读取。与已接入的 AttackRadius 区分 |
| TurnFacingRateMin / Max | 67 按 Min 统计 | 已读取。行军转向有使用，战前 turnFirst 使用 TurnRateMin / Max 中值和时间限幅，需查原版分别使用的场景 |

桨帆战舰 GALLEASS 和长桨舰 SPGR_GALLEY 均启用左右舷，HasStationaryMelee 均为空，HasRefaceAfterCombat 均为 0。前者 HasIndependentWeaponFacing 为 1，后者 SQL 未继承该列。潜艇未启用左右舷。先区分船型，再决定是否调整 SQL。

## 鱼雷与其他攻击特效

玩家曾观察到特效过大，特别是潜艇鱼雷。**不要恢复按鱼雷名称乘 0.1 的临时特判**，该方案已撤销。

- 原版 `f_004fc960.cpp` 中武器项 +0x2c 初始值为 0.14，`f_004fd4a0.cpp` 约 257–262 行读取 ProjectileChildEffectScale，留空时保留初值。SP64 此前空值取 1.0。现已修正为 0.14，显式正值保留。此差异可使子特效线性倍率达到预期的约 7.14 倍。
- 原版安装目录 `Resource\Common\EffectData.fpk` 中的 `civ5artdefines_viseffects.xml` 定义 TORPEDO_PROJECTILE。Transform Scale 为 1.2，模型倍率 1.0，尾迹为 TRAIL_TORPEDO_PROJ，ProjectileEnd 子特效为 ARTILLERY_IMPACT_WATER。上述修复只解释命中水花，未证明本体或尾迹已正常。
- 普通潜艇成员倍率 0.16，核潜艇 0.10。分开记录骨骼挂载、发射、飞行、命中时的 effect、handle、figure、scale。挂载后移交飞行时可能只发移动记录，必须查首个 Start。检查成员查找失败回退到 1.0 的情况，核对代理收到的倍率。
- 跟踪入口为 [projectile.cpp](../render/src/effects/projectile.cpp)、[srv_fight_geometry.cpp](../server/src/effects/srv_fight_geometry.cpp)、[srv_effect_routes.cpp](../server/src/effects/srv_effect_routes.cpp)、[srv_trigger_emitter.cpp](../server/src/effects/srv_trigger_emitter.cpp) 和 [proxy_effect_player.cpp](../proxy/src/proxy_effect_player.cpp)。

## 完整审查顺序与复测矩阵

| 顺序 | 对照场景 | 需要记录和判断的动作 |
|---|---|---|
| 1 海战 | 长桨舰、原版桨帆战舰、战列舰、潜艇。目标在左、右、正前，分别做近战、远程、可反击和不可反击 | 战斗开始时双方格心、模型坐标、朝向、转向结束、开火舷、炮烟骨骼、受击和结束朝向。区分接敌与击杀后合法进占 |
| 2 陆战 | 步兵对步兵、骑兵冲锋、坦克近战、火炮和弓兵远射 | 战前整队、接敌停止距离、穿越、补位、炮塔独立瞄准、反击时机。核实短程与长程攻击标志合并是否影响战斗分类 |
| 3 伤亡与战后 | 双方存活、击杀后可进占和不可进占、俘获、沉没 | 伤亡顺序、最后幸存者、胜利动作、归队、恢复朝向、下一条移动事件。避免先归位再瞬移或重复进占 |
| 4 攻城 | 城市轰击、近战攻城、守军分伤、攻陷城市 | 城市齐射默认首发 0.5 秒、间隔 0.1 秒、飞行 0.6 秒均属推定，核对时代特效、命中时间与反击 |
| 5 空战 | 空袭、制空扫荡、空对空拦截、地面防空、返航、坠毁 | 核实参战方、攻击动作码、飞行路径、拦截顺序和返航。不能仅凭有空战通用流程认定扫荡已独立还原 |
| 6 特殊武器 | 鱼雷、导弹、核弹、范围和延迟伤害 | 逐阶段核对发射点、弹道、可视落点、伤亡时刻、爆炸倍率和特效等待超时 |

### 代码导航

- 输入和时序从 [srv_remote_feed.cpp](../server/src/remote/srv_remote_feed.cpp) 的战斗标志、[srv_units_core.cpp](../server/src/units/srv_units_core.cpp) 的动作等待，到 [srv_units_anim.cpp](../server/src/units/srv_units_anim.cpp) 约 2085 行的运行参数。服务端覆盖部分默认值，例如 type2_phase2，不能只看头文件。
- 核心在 [combat.cpp](../render/src/unitanim/combat.cpp)。依次查 setup、turnFirst、moveTo、接敌分支、flightOf、walkHome、buildEvents。姿态看 [motion.cpp](../render/src/unitanim/motion.cpp) 的 FightMotion。注意缺少 Run 1400 动画时转向流程会跳过。
- 已见 AttackerAdvances 和 DefenderCaptured 在输入端采集，尚未确认战斗编排直接消费。另查 [CvUnitCombat.cpp](../../CvGameCoreDLL_Expansion2/CvUnitCombat.cpp) 的 UnitMove 和后续移动队列。不能据此判定游戏未进占或未俘获。
- 反编译仓库中若找不到对应动作分支，记录缺口，使用同一存档、同一镜头、关闭快速战斗，对比原版与 SP64 的录像或事件时间线。分别标明原版代码证据、实机观察和推定实现。

## 已做验证

上次构建成功。测试程序位于 `BuildTemp\vp64server\render\tests`，unitanim 下五个 combat 测试程序共 78 项，effects 下 projectile 20 项，共 98 项通过。新增用例见 [test_combat_special.cpp](../render/tests/unitanim/test_combat_special.cpp) 和 [test_projectile.cpp](../render/tests/effects/test_projectile.cpp)。这些测试证明当前实现符合用例，无法代替原版对照。下一轮应补充加载真实数据库配置、带初始朝向的双方、击杀后进占和无反击受击的端到端验证。

## 第一轮增量记录（以上为交接时快照）

- 本地 HEAD 9b4dc0e0，安装哈希及原有修改与快照一致。本轮只改渲染配置及测试，未部署。
- 反编译 auto 下按 HasStationaryMelee、HasLeftRightAttack、RangedAttackRadius 搜索，命中 004a99a0（XML）、004a80f0（复制）、004a8380 / 004aba00（SQL 与绑定）、00500730（成员读取）。前一结构的 +0x96 和后一结构的 +0x19b 均为推测标注，不能混用。SP64 注释另引 0x4B8BF0，未验证地址对应关系。
- 00500730 在已有远程半径为零时才以 AttackRadius × 3 初始化，正值 RangedAttackRadius 再覆盖。SP64 按新建成员加载，未模拟跨行继承。ChargeRadius 缺省 9。五个新增布尔字段空值暂按 false，未核实原版构造初值。
- 当前只读库中坦克原地近战和独立朝向为 1，步兵仅战后转向为 1。长桨舰、桨帆战舰、战列舰都有左右舷，后两者有独立朝向。潜艇两项均空。这六项的两种攻击半径均空。
- SP64 从 loadCombatTables 经 controller.cpp 的 m.motion 整体复制到成员。combat.cpp 中 turnFirst 与接敌判断均读取 broadside，接敌距离另有多处使用双方 attack_radius 之和。新增字段尚不控制动作。下一步按原版成员对象指针追踪进入冲锋状态 0xC 的条件、状态内部停止条件和受击转向，分别查证。
- 五个 combat 程序重新构建并通过 79 项。新增测试使用模拟表，实库仅做只读查询，尚无游戏内复测。

## 第二轮 DX11 指令核对

本机 F 盘 CivilizationV_DX11.exe 的 SHA256 为 A7B4F52048BB5890B1F316852F1C0E12BBD6E5E9685D20B167FBD352196BD586，与反编译项目 build/.verified 文件末列不同。以下为本机 VA，已对照 00500730 加载指令，未假定整个文件相同。

- 4FC99A 清零 ECX，4FCA5B 起清零战斗结构 +48 至 +52。63CA99 将成员 +150 的地址放入 figure +5C。因此 501401、50142E 写入的 +19A、+19B 在动作代码中分别通过 +4A、+4B 读取。
- 641343、641357 对双方调用 6371D0，角度参数 94E790 为 π/2。637203 跳过掩码命中的成员，63720C 先加回已有偏角。637229 查 +4A，利用 (sin yaw, -cos yaw) 与参与方 +2B78 方向调用 63E6B0。点积越界返回零，叉积严格为正时取正 acos，否则取负。正角减 π/2，其余加 π/2。+4D 还控制另一处符号写入，尚未证明对应具体骨骼。
- 63821C 至 6382C4 写入并归一化参与方方向。SP64 用双方根坐标近似，缺失时回退到站立成员中心。沿用单位初始 yaw，未还原逐成员历史偏角或重选时机。此次仅调整选舷，未据此推断接敌距离或炮口映射。
- 63CAFC 至 63CB14 将短程、长程或参与方 +2D41（见 63CAA2 域值 1）合并到 figure +98 的 0x100 位。63E310 返回该位或 +4B。63FA80 判断为假时经 63FBBC 请求状态 0xC，真时还要判断当前状态及对手。另有 6412B2 等整队进入 0xC 的入口，不能直接全局禁止原地近战成员移动。当前库坦克、步兵及四种对照舰均开启短程。下一步查 63D550 的状态分派及后续逐帧移动。
- 五个 combat 程序 81 项全过，含带朝向且不反击、正前和近正前、编队位置偏移。尚未部署或实机对照。

## 第三轮（VP64 0.1b10 移植之后，2027-01-02）

前两轮之后，`95c53c78` 把 VP64 0.1b10 的 combat controller / unit animation 整体移植到 SP64，`6650b2bd`
恢复了未设值的 `ProjectileChildEffectScale`（0.14）。移植后的完整缺口审计、证据与实机复测矩阵见
[unit-combat-gap-audit.md](unit-combat-gap-audit.md)。要点：

- 已修（第一段，提交 `08392697`）：`HasLeftRightAttack` 读取并门控舰船四分之一横转（未设舷的潜艇/现代舰
  不再横转，按普通面向目标走第二阶段）；`HasShortRangedAttack` / `HasLongRangedAttack` 直接进入
  `Part::can_answer`（ATGM_VEHICLE、NUCLEAR_ARTILLERY、REITER 不再被误判为纯近战）；剩余 7 个 ArtDefine
  标志已读入 `CombatArtRow` / `CombatMemberArt`，表缺列时回退 false。
- 已修（第二段，工作区）：`HasRefaceAfterCombat` 消费——参与者 `member[0]` 门控归位槽与 `CombatResult::turns`，
  `Reface` 逐图按自己的成员标志保持朝向（`FigureStep::keep_heading`），进占强制攻击方、不强制防守方；
  武器表按 `(Index, SubIndex)` 保留全部行（同一 Index 的机枪/炸弹行不再互相覆盖）；`RangedAttackRadius`
  读入 `CombatMotion`（默认 3×AttackRadius，9 行 72/265 覆盖，尚未消费）；`$(WEAPON)` 触发流改用
  `CombatArtTables` 的同一武器行选择（Air 对地取 dropped、攻城取 Vs_City、否则 Index 0 SubIndex 0），
  `CombatWeapon` 增加原始 `tag`。
- 已修（第三段，工作区）：恢复旧 SP64 的选舷与 `Steer` 路径 8——Sea + `HasLeftRightAttack` 成员在 setup 里
  按 DX11 带符号夹角定舷（A 左舷/Fire_L = 1，B 右舷/Fire_R = 0），`buildEvents` 在该图攻击 Action 之前发
  `Steer`，不再让炮烟/炮口按默认 B 舷朝空地开火；横转范围恢复为双方已定位、非空战的近战/远程/攻城
  （此前移植版只对海军近战横转，远程舰船头对敌）；远程舰横转用 4735 中速，海军近战仍用 5099 的
  `TurnRateMin`/按角度。新增 `p8e` 测试，`p2` 海船用例改为"无 1450 姿态、有 1400 横转"。
- 已修（第四段，工作区）：拦截者/伤害成员的效果 Art、姿态、倍率与触发流路线——`fightUnitSides(f)`（攻方、
  守方、拦截者、非城市伤害成员）统一用于 `TriggerStream::fightArt`、`FightGeometry::fightStarted/ownerEnds`、
  `TriggerEmitter::fightStarted`、`EffectRoutes::fightStarted`。原来只注册攻守双方，导致拦截机的
  `figureScale` 回退 1.0、`figure()`/骨位回退到单位根、其触发器按"非战斗"处理。新增服务端测试
  `testFightParticipantUnits`（emitter/routes）与 `testFightGeometryParticipants`，emitter 4732、routes 412 全过。
- 已修（第五段，工作区）：`HasRefaceAfterCombat=0` 的战后朝向保持——`srv_units_anim.cpp` 在战斗 final 时对
  Reface 带 `keep_heading` 的参与者按 `FightMotion` 末姿态调用 `WalkFacings::keepTurned`，舰船横转后的末朝向
  在 End 后不再弹回船头（直到下一次移动）；缺新增标志列的旧表在 `combat_tables.cpp` 按 `reface_after_combat=true`
  兼容旧行为。服务端 `test_scene_units` 103/112（9 个走行/喂送类失败，与战斗朝向无关，待单独核对基线）。
- 已修（第六段，工作区）：武器 `ID` 读入与投射物行选择——反编译 `0x00636340`：按图先找 `m_iId` 等于本次
  开火效果名的行，再找 `m_iId == CRC32("PROJECTILE")`，再取该 Index 的 SubIndex 0；`figure+0x5c` 是成员
  Kind、`figure+0x64` 是武器 Index。`CombatWeapon` 增加 `id`，`combat_tables.cpp` 可缺列读入 `ID`；
  `Sim::weapon()` 对非空中目标优先取 `id=="PROJECTILE"` 行（再 dropped、再首个非 vs_city），攻城仍先取
  Vs_City 行；`srv_trigger_stream.cpp::memberWeapon` 与 `trigger_scene.cpp` 同步。Hover 炮艇（Apache/Cobra/
  Helicopter Gunship）与 Air 非 dropped 火箭的对地攻击改用火箭行（VisKill 10/15 或 25/50、EXPLOSIVE），不再
  取机枪行。新增 `test_combat_special::a_hover_gunship_ground_strike_takes_the_projectile_row`。随后又把
  `ActionTiming::hit_effects`（Transfer 命中按 refid Effect 的 `event` 名）接入 `Sim::weaponFor()`：MECH/
  SPMECH/JUFORTRESSHEAD 的同一攻击片段里，火箭命中取 Sub0（VisKill 5/12）、轨道炮命中取 Sub1（VisKill 0→1 图、
  `RAILGUN`）；新增 `per_hit_transfer_effect_selects_the_weapon_row`。同时 `CombatHit` 携带击杀行的
  `weapon_sound`/`weapon_tag`，`FightWeaponRoles::killed/killWeapon` 记录每场战斗每个阵亡图的击杀行；
  `TriggerStream` 对死亡 Sound/Effect 的 `$(WEAPON)` 返回该行（Hover 炮艇死亡用火箭的 `EXPLOSION20POUND`、
  MECH 被轨道炮击杀用 `RAILGUN`），`onFightRun` 登记、fight 结束清理；`test_trigger_emitter` 增加断言。
- 仍需修（P1）：`RangedAttackRadius` 的 state-5 再索敌规则未接入；命中来自 Action 触发的片段（Cobra/Apache
  等）仍按单一目标类别行，非死亡 `$(WEAPON)` 未按 refid；`HasIndependentWeaponFacing` 的武器/上身瞄准通道尚无。
- 对交接材料的纠正：`0x100` 位是"短程/长程或 AIR 参与方"，不是 Sea；`HasIndependentWeaponFacing` 不是
  横转门（横转门是 `+0x4a`，`+0x4d` 只写瞄准偏角/左右舷符号）；"HasStationaryMelee = 坦克原地攻击"不成立
  （当前库 `TANK` 同时 short=1、sm=1，原地来自短程分类；39 行纯近战骑乘仍整队 0xC 冲锋）；`ChargeRadius`
  全 EXE 无读者，`TurnFacingRate*` 不用于战斗转向。详见审计文档 §5。
- 验证：干净构建通过，42 个测试程序全过（**396 run case** + 8,399 trigger_record 检查）；服务端 emitter 4737、
  effect routes 412 全过；`trigger_scene.exe` 重新编译通过；`test_scene_units` 103/112（仍为原 9 个走行/喂送
  失败）；新的 `BuildTemp/audit-server/bin/server.exe`（MD5 `D69E70F9FA4ECC784BEADCD8AEAA33A2`，14,013,952
  字节，19:43:21）构建成功（含以上全部改动，**未部署**；当前安装的是并行流程的 19:07:45 构建
  `B4424E3A1051486245ED6D17A4448A7B`，不含本次 e416ddfe 之后的改动）。
