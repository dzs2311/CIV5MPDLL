# SP64 大河渲染 R4 交接方案

接手 AI 请先阅读本文件。这里记录了前一轮讨论、R3 已验证的范围和 R4 建议，独立于原聊天。R4 尚未实施。接手时先用 git status 和 git log 核对当前工作区，保留后续改动。

## 1. 从哪里开始

- 本机仓库 `D:\Civ5Projects\SP\MPDLL`，分支 `feat/great-river-network`，R3 代码基线 `07472e2b`。游戏使用 CIV5MPDLL v72 的 SP64 服务端。
- **第一批只做 R4.0、R4.1**。先保全真实样本，复现 R3，画出数据依赖，再让水面、河床、贴花使用同一套最终河道几何。先给出两局对比和回归结果，再推进形态调整。不要一开始重写全部系统。
- 用户重视实机观感、六边形格子上的真实三角网格、过回合稳定性，以及完整的原版两遍河床塑形研究、绿色残留清理和河岸美术重建。离线结果不能代替实机验收。
- 保留原版细河、双端缝合、真实共享边和 `SP_UNIFIED_RIVERS=0` 回退模式。默认模式为 1。不要硬编码地图坐标、叠水面盖板、修改游戏规则或地图生成逻辑来掩盖渲染问题。
- 按阶段测试、独立提交，本地开发，暂不推送。部署时先备份 v72 并核对哈希，游戏运行中不要强行覆盖。

## 2. 必读代码与测试资产

从仓库根目录进入 `sp64/server/src/render/`。

| 文件 | 重点 |
|---|---|
| srv_greatriver.h | BuildPaths、BuildSourceFork、RoundInlet、BuildBankSections、BuildMesh、AppendStockThinRiverMesh、ClipWideJoins、CarveChannel |
| srv_greatriver_decals.h | BuildBankDecals、岸边材质和贴花合并 |
| srv_greatriver_weld.h | 旧版局部焊接和回退模式 |
| srv_render_scene.cpp / .h | Scene::updateGreatRiver、网格提交、原始样本缓存、快照 |
| srv_liveterrain_scene.cpp | 动态地形窗口覆盖和失效范围 |

本文件同目录下有 offline_lab.cpp、stock_replay.h、replay_stock.py、network_report.py、original_carve_design.md、native_river_ref.h。先读公式参考和真实回放入口。

**本机 BuildTemp 资料未随 R3 提交。先另存，勿清空。** 以下路径相对仓库根目录。

| 路径 | 用途 |
|---|---|
| BuildTemp/river-network-20261228-152724/ | 真实地图 A，旧快照少了 bankTerrain，回放会补默认地表信息 |
| BuildTemp/river-network-20261228-173657/ | 真实地图 B，含地块材质分类 |
| BuildTemp/RiverR3/index.html | 26 个接口的 R3 高清网格，含两张总览 |
| BuildTemp/CompareR3.html | R2 和 R3 对比，依赖 RiverFix 与 RiverR3 两个目录 |
| BuildTemp/atlasR3.py | 用 Pillow 将 A/B 的 .json、.mesh、.txt 绘成六边形网格图 |
| BuildTemp/atlas.cpp、atlas.h | 当时用来导出路径和顶点范围元数据的临时 lab 副本，可能落后于仓库代码 |

每局输入配对保存 river-snapshot-latest.json、river-snapshot-latest.bin、stock-river-3.txt。备份里的 .mesh 可能来自更早的服务端，应以当前代码重新回放的结果为准。快照高度每隔两个样本保存，无法完全还原实机地形或材质。没有本机文件时先索取交接资料包，不要把合成场景当作真实地图。

## 3. R4.0 回放与基线

从仓库根目录用 VS 2022 x64 开发者 PowerShell 编译。可在独立目录运行，避免覆盖旧快照。

```powershell
$lab = 'sp64/render/tools/greatriverlab'
$out = 'BuildTemp/R4lab'
New-Item -ItemType Directory -Force -Path $out | Out-Null
cl /nologo /std:c++17 /EHsc /O2 /utf-8 /Isp64/server/src/render /Isp64/options /Isp64/options/include /Isp64/models/include /Isp64/shell/common /Isp64/server/src/feed /Isp64/ipc /Isp64/render/include /Isp64/server/src /Isp64/ipc/include /Isp64/server/include "/Fo$out/lab.obj" "/Fe$out/lab.exe" "$lab/offline_lab.cpp"
if ($LASTEXITCODE) { throw 'lab compilation failed' }
foreach ($id in '152724','173657') {
    $src = "BuildTemp/river-network-20261228-$id"
    py "$lab/replay_stock.py" "$out/lab.exe" "$src/river-snapshot-latest.json" "$src/stock-river-3.txt"
    if ($LASTEXITCODE) { throw "replay $id failed" }
    py "$lab/network_report.py" "$out/river-snapshot-latest.json"
    if ($LASTEXITCODE) { throw "report $id failed" }
    $dest = "$out/$id"
    New-Item -ItemType Directory -Force -Path $dest | Out-Null
    Copy-Item "$out/river-snapshot-latest.*" -Destination $dest
}
foreach ($case in 'isthmus','singlelake','twolakes','trough','network','lake','all','source','none','two','mid1','mid2') {
    & "$out/lab.exe" "$out/$case.json" "$out/$case" $case
    if ($LASTEXITCODE) { throw "scenario $case failed" }
}
```

replay_stock.py 依次跑模式 0、1，默认最后留下统一模式快照。若需对比两个模式，改为每次运行后分别保存。network_report.py 通过附近顶点初筛缺水格，不能证明水面完整覆盖。地图宽度取引擎 worldWidth。将 atlas 的元数据导出迁入正式 lab，输出到版本独立目录，避免重跑 atlasR3.py 覆盖 R3 旧图或误用旧 A/B 文件。

| R3 离线基线 | 地图 A | 地图 B |
|---|---:|---:|
| 大河格附近有水面顶点 | 29/29 | 43/43 |
| 原版细河实际共享边接点 | 8/8 | 9/9 |
| 湖海接口 | 5 | 4 |
| 主干与支流共享边 | 45 | 36 |
| 最大生成三角形面积 | 18.73 | 19.31 |

两局统一模式新生成三角形未检出翻面、零面积。面积和共享边数量随几何密度变化，属于对比指标。17 个细河接点必须逐个确认连接。R3 离线地形复制加塑形约 40～80 ms，仅供同机对照。

## 4. R4.1 统一最终几何（P0）

风险在于渲染流程先生成水面，再制作贴花和河床，之后 AppendStockThinRiverMesh 还会改变局部顶点、索引、UV 和连接轮廓。分别调用 BuildPaths 也会重复计算。需要验证错位的实际范围，不能仅凭截图认定全部绿斑来自同一原因。

建议顺序为地块与原版细河输入 → 拓扑 → 连续中心线 → 汇流求解 → 最终河道几何 → 水面、地形和贴花 → 同批提交。

- RiverSection 保存中心、切线、法线、左右岸及外坡位置、水位、左右宽度、弧长、曲率、流向 UV、岸权重与标志。
- RiverCorridor 保存横截面序列、起终节点及河段类型。RiverJunction 保存汇入和流出边、边界、水位、影响半径。可复用现有结构，避免维护重复坐标。
- 先拆开原版细河的平面缝合规划和最终高度修正。用塑形前地形定水位，冻结缝合后的 XY、断面和拓扑，再塑形，最后只修正需要抬升的原版顶点高度。检查后处理是否改变水陆边界。
- 现有缝合依赖六顶点 quad、原始 identity 索引和明确 ribbon 起点。保持先 AppendStockThinRiverMesh 后 ClipWideJoins，除非同时替换这些契约和对应测试。裁剪后不能继续按旧顶点范围推断所有边的归属。
- 保留原版 32 字节顶点布局和渲染 pass。未受影响的原版细河段应尽可能逐字节不变。不要把整张地图所有细河的轮廓都作为大河岸线。
- 加入同一区域的水面边界、河床剖面和贴花范围叠图。验证共享 XY、匹配水位、接点无地形穿出和内部横向贴花。保持预塑形输入与最终提交 mesh 分阶段快照及 meshTag 配对。

## 5. R4.2～R4.3 河型和网格（P1）

先分类再选算法。位置编号取 R3 图册，表示附近接点，不能直接写进代码。

| 河型 | 测试点 | 目标 |
|---|---|---|
| 单条细河逐渐变宽 | B04、B05、B06、A08 | 同一条连续中心线，消除折返、假分叉和突宽 |
| 侧向汇流 | A05、B03、B07 | 稳定主干，支流顺下游转向，左右岸圆滑接入 |
| 双细河汇流 | A03/A04、A06/A07、B01/B02、B08/B09 | 不对称 Y 形，圆润分水鼻，避免细长陆地尖角与中央扇面 |
| 大河汇入大河 | 补合成测试 | 结合长度、宽度和下游方向选主干，汇入后适度加宽 |
| 入湖、出湖、入海 | A09～A13、B10～B13 | 根据实际岸线决定开口与水下淡出，保护湖海河床 |

固定原版接点位置和切线，以地块中心为软约束。在连续的水平环绕坐标中拟合分段 Hermite 或 Bézier，再按弧长重采样。先调整曲率和过渡距离，再微调宽度。建议起调值如下，均非原版常数。

- 地块宽 64，主河宽 16，细河宽约 8～9。常规间距 1.5～2，汇流间距 0.8～1.3。
- 主河转弯半径 24～36，细河 12～18。变宽过渡 50～90，汇流影响半径 20～35。
- 观察 abs(曲率) × 半宽，建议先以 0.65 为预警线。宽度可用五次 smootherstep，双支流汇合宽度可从 sqrt(wA²+wB²) 起调。
- 复杂汇流可截取各河段，保留左右岸端点，用圆角连接外轮廓，构造闭合汇流多边形。优先复用 R3 动态规划三角化，按需加入内部顶点。保证边界索引共享、无 T 形悬挂点、无自交和重叠。必要时再评估约束 Delaunay。
- BFS 目前会省略环形连通的非树边，已有日志。核对生成器与 IGE 能否产生环或辫状河网，再决定如何绘制额外连边。

## 6. R4.4 两遍河床和绿色残留（P1）

保留 ProfileHeight、LowerBed 与 native_river_ref.h 的公式对拍。原版 w3 权重、辅助类型表、外围权重和材质映射仍未完全确认，不能宣称完整复刻。

1. 输出原始高度、旧河谷恢复后高度、两遍塑形各自结果、原始和最终材质、移除的 stock 面、水面覆盖与贴花分布。
2. 分开定位旧谷低于全局水面、冲积平原材质、残留细河面和旧贴花。保护真实冲积平原、湖泊、海洋及未受影响邻格。
3. 基于最终轮廓在局部计算中心线距离、岸线距离、水位、影响权重、河段与汇流归属、是否原始水域。先合并各段对同一样本的影响，再执行每遍塑形。禁止反复累计下挖。
4. 第一遍建立基础剖面，第二遍形成深度与坡度。核心采样范围保持一致。丘陵允许陡岸，核心不能穿出水面，外坡回到原高度。检查拐弯内侧台阶及海平面漏出。

## 7. R4.5～R4.7 河岸美术、水面和 UV（P1/P2）

- 从最终合并水域提取真实外岸。先处理重复坐标不同索引、跨区接缝，排除内部共享边、湖海开放端、非岸线裁剪边。检查汇入口有没有横向泥带或重复暗斑。
- 可把水边阴影 0.5～1.5、湿泥 1～3、沙砾 2～5、地表过渡 3～8 个世界单位组合进少量贴花。先做草原深色泥岸、平原黄褐泥沙、沙漠沙洲、丘陵岩岸，后扩展冻土、雪地、森林、丛林和河口。
- 利用有符号 bend 区分左右岸，内弯沉积岸可加宽约 45%，外弯冲刷岸收窄约 25%，按强度渐变。控制画面重复感和额外绘制成本。
- 按真实弧长衔接原版 UV0 水波相位，核对反向尾端与横向翻转。保留 UV1 的透明度图集语义，检查浅色三角、内部透明缝。优先通过几何和 UV 调整，暂缓大规模 shader 改动。

## 8. R4.8 动态更新与性能（稳定性问题出现时提前至 P0）

保留 m_riverOriginal 和动态窗口失效逻辑。不可从已雕刻的河床再次估算水位。评估 GreatRiverMaskHash 对细河边、接收水域、stock generation 以及地貌变化的覆盖。分开管理拓扑、几何、原版网格、地形、材质失效。先确保正确，再做局部重建。

复测连续 10 回合、建城、农场、砍树、IGE 增删大河和编辑普通河流、存读档、战略视图、迷雾及重载。检查河流地块仍在但画面消失、河床逐次下沉、材质回滚和贴花重复。历史重点区域在 (111,57)、(113,59)、(90,45) 附近。

复用路径和断面，建立河段空间索引，避免每帧重建或写磁盘。快照输出宜有开发开关。分别测量建网、塑形、缝合、贴花、上传与峰值内存。

## 9. R4.9 验收清单

- 补齐单河直行、60°/120° 转向、左右侧支流、对称/偏斜 Y、双大河、连续两入口、三支流、单格湖、入海、丘陵、沙漠冲积平原、水平环绕、环形网络、双端原版细河、动态刷新、存读档、删后重建。
- 检查非有限坐标、非法索引、翻面、零面积、自交、非流形边、意外断裂或内部开口、未接 dock。观察极薄三角、最大面积、河床穿出、内陆低于海平面样本和贴花侵入水面面积。
- 每阶段提交代码、两局回放日志、带六边形格线的同位置前后对比图、剩余风险。清楚区分已验证的功能、离线近似和未完成的实机检查。

