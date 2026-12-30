# R5 大河场景交接说明

日期：2026-12-29  
仓库：`D:\Civ5Projects\SP\MPDLL`  
分支：`feat/great-river-network`（本地领先 origin 8 个提交，**未推送**）  
当前工作区：除未跟踪的 `dsh-image-gen/`（5 张 AI 样张）外干净；`BuildTemp/` 不清理、不提交。

## 1. 一句话状态

阶段 0/1/2/2B/2C 已完成并部署：当前实机 `server.exe` 是 **7DB210CA…**，主河宽度已加宽到 **18.4–29.6**，岸坡随河宽缩放。下一阶段是 **阶段 3：水色、alpha 与岸边贴花统一**，但**尚未改任何贴图/alpha/贴花代码**。

## 2. 当前提交与部署

最近提交（最新在上）：

```text
c7e2a09b feat(sp64): widen main river to navigable band for R5 stage 2C
c94d4e5d fix(sp64): scale bank reach with river width for R5 stage 2B
f298b253 docs(sp64): record stage-2B deployment
a5f62c4c feat(sp64): add bend and terrain bank profiles for R5 stage 2B
04095723 docs(sp64): record stage-2 deployment
f1825c51 feat(sp64): add bed-depth heatmap and contour previews
a4f1156c docs(sp64): add annotated stage-2 poke comparison
8b03a68d fix(sp64): clear final water-edge terrain pokes for R5 stage 2
118b0349 fix(sp64): pull river spine toward plots for R5 stage 1
a920ebf0 feat(sp64): add R5 stage-0 offline river scene preview
```

当前部署：

- 位置：`E:\Documents\My Games\Sid Meier's Civilization 5\MODS\(1) CIV5MPDLL (v 72)\DLL\SP64\server.exe`
- SHA-256：`7DB210CAF80A4AEAE9176CFA2F0E91C72C08995B79CA4CCE2B7E6B80A1B52B2C`
- 来源构建：`BuildTemp/RiverScene/stage2c-width5-server/bin/server.exe`
- 旧版备份：`server.exe.bak_stage2c_20261229_203650`（`B721B391…`，固定外坡的中间版本）
- 更早备份：`server.exe.bak_stage2b_20261229_201928`（阶段 2，`0EF1F2C1…`）
- 交接时游戏未运行；**ComfyUI 正在运行**（`F:\AI\venv\Scripts\python.exe`，端口 8188，2026-12-29 20:44 启动）。

部署规则：游戏运行中绝不覆盖；先备份旧 `server.exe`，再 `File.Replace`，核对新旧 SHA-256。贴图部署同理（当前阶段 3 还没动贴图）。

## 3. 已完成内容

### 阶段 0：离线预览

- 新增 `sp64/render/tools/greatriverlab/r5_scene_preview.py`。
- 输出水面/中心线、地形、alpha、贴花、装饰、船舶示意、`scene_summary.json`、`tiles.csv`。
- 实机地图 26 个大河格，阶段 0 标出 3 个 `EDGE_ONLY_SUSPECT`：`(87,55)`、`(45,55)`、`(92,40)`。
- 报告：`R5_STAGE0_REPORT.md`。

### 阶段 1：中心线拉近

- `srv_greatriver.h` 中心线向地块中心拉近；3 个贴边格全部修复（主水面占比 17.57%–17.60%，中心距 0）。
- 报告：`R5_STAGE1_REPORT.md`。
- 遗留：`(92,40)` 外侧 3 个 0.25 细网格穿出点，阶段 2 处理。

### 阶段 2：最终水边净空

- 新增 `LowerWaterEdgePokes`（`srv_greatriver.h`）：
  - 在 `CarveChannel` 后、`applyField`/最终快照前调用；
  - 只处理至少含一个生成顶点的三角形，只降低仍高于最终水面的地面采样；
  - 运行时写入 `m_riverOriginal`，不改水面网格/中心线/UV/共享边。
- 接入：`srv_render_scene.cpp`、`stock_replay.h`。
- `(92,40)` 穿出 3 → 0；实机回放降低 240 个地面采样。
- 报告：`R5_STAGE2_REPORT.md`；图：`BuildTemp/RiverScene/stage2-clearance/`。
- 部署过 `0EF1F2C1…`。

### 阶段 2B：连续河床与自然岸坡

`sp64/server/src/render/srv_greatriver.h`：

- 岸坡外坡 reach 改为随每侧半河宽缩放：
  - `kBankReachMin = 2.0f`、`kBankReachScale = 1.0f`、`kBankBendSlope = 0.35f`；
  - `base = (kBankReachMin + kBankReachScale * half) * terrainFactor`；
  - `reach = base * (1 ± 0.35 * bend)`；
  - `bend > 0` 左岸在内弯（左加宽、右收窄）。
- 河床深度不对称：
  - `kBedBendAsym = 0.45f`；
  - `LowerBed` 中心 bump 乘 `clamp(1 - 0.45 * across * bend, 0.35, 1.8)`；
  - 外弯更深、内弯更浅；岸线不变。
- 地貌岸坡：
  - `TerrainBankFactor`：草原 1.15、平原 1.00、荒漠 0.82；
  - 地貌取自 `recs[...].terrain`，按 Great River 格行主序建表，`ContainingGreatTile` 匹配。
- 报告：`R5_STAGE2B_REPORT.md`。
- 中间版本（固定 15 外坡，`B721B391…`）已部署过；最终比例岸坡构建 `065DD844…` 被阶段 2C 取代，未部署。

### 阶段 2C：可通航河宽（当前部署）

`sp64/server/src/render/srv_greatriver.h`：

- 主河内部宽度策略（`makeChainPath` 内，端部/码头/河口 taper 之后、支流连接之前）：
  - `kNavWidthScale = 1.45f`、`kNavMinWidth = 19.0f`、`kNavMaxWidth = 28.0f`；
  - `nominal = kRibbonWidth * scale`；`target = clamp(1.45 * nominal, 19, 28)`；
  - `scale += (target/kRibbonWidth - scale) * w`；
  - 端部保留：`kNavStockKeep = 24`、`kNavMouthKeep = 34`、`kNavTaperKeep = 16`；`kNavEndBlend = 20`。
  - 只在 `UnifiedRiversEnabled()` 下生效；mode 0 基线不变。
- 急弯中心线高斯平滑：
  - `kNavBendSmoothSigma = 12`、`kNavBendBlendFront = 30`、`kNavBendBlendBack = 40`；
  - 在宽度策略之前，沿弧长做高斯低通，端部平滑回原线；码头/河口/端点不动。
  - 原因：原急弯半径约 11.5–13，直接加宽到 18 会让内岸折叠，网格检查 `return 30`（负面积）；高斯平滑把最小半径提到约 14–16。
- 报告：`R5_STAGE2C_REPORT.md`。
- 当前实机宽度：26 格最小 **18.4**、p25 19.6、中位 **21.2**、p75 27.1、最大 **29.6**；全部 ≥18。
- 重点格：`(92,40)` 18.4、`(87,55)` 18.4、`(45,55)` 18.4、`(87,51)` 20.1、`(91,33)` 29.6。
- 当前实机指标：
  - 26 格 `EDGE_ONLY_SUSPECT` / `CENTERLINE_OUTSIDE` / `NO_WATER` / `STOCK_NOT_MAIN` 均为 0；
  - 主河共享边 `7/7` docks，共享岸边 34，最大生成面积 30.56；
  - 水边净空降低 356 个地面采样；
  - 重点格 0.25 探测穿出 0，最小净空 +0.0515 / +0.0778 / +0.0657 / +0.0782。
- A/B 回归（`BuildTemp/RiverScene/stage2c-width5/regression/`）：
  - A `152724`：共享边 8/8，共享岸边 34，最大面积 28.95；
  - B `173657`：共享边 9/9，共享岸边 41，最大面积 31.74；
  - 12 个合成场景全部 `rc=0`；
  - 负面积 0、非有限值 0、质心穿出 0；
  - A/B 最小净空均 **+0.0022**（保守 `/255` 读取），仍为正但很紧，后续阶段要关注；
  - A/B `CENTERLINE_OUTSIDE` 仍各 1：A `(21,50)`、B `(112,59)`，未处理。

## 4. 关键文件与产物

### 代码

- `sp64/server/src/render/srv_greatriver.h`：河宽、中心线、岸坡、河床、`LowerWaterEdgePokes`。
- `sp64/server/src/render/srv_render_scene.cpp`：运行时接入 `LowerWaterEdgePokes`。
- `sp64/render/tools/greatriverlab/stock_replay.h`：lab 回放接入；另加了负面积三角形的 `NEG` 诊断打印（仅 lab）。
- `sp64/render/tools/greatriverlab/r5_scene_preview.py`：水面/地形/深度/等高线/bank-distance/岸坡剖面/alpha/贴花/装饰/船舶预览。
- `sp64/render/tools/greatriverlab/r5_stage2b_diff.py`：两个 replay 的地形差异图。
- `sp64/render/tools/greatriverlab/r4_0_baseline.py`、`r4_verify.py`、`r4_junction_probe.py`、`replay_stock.py`：A/B 回归、几何验证、局部 0.25 探测、回放。
- `sp64/render/tools/greatriverlab/offline_lab.cpp`：离线 lab 入口。

### 报告

- 方案：`sp64/render/tools/greatriverlab/RIVER_SCENE_PLAN.md`（阶段 3 见第 6 节）。
- 阶段报告：`R5_STAGE0_REPORT.md`、`R5_STAGE1_REPORT.md`、`R5_STAGE2_REPORT.md`、`R5_STAGE2B_REPORT.md`、`R5_STAGE2C_REPORT.md`。
- 本文件：`R5_HANDOFF.md`。

### 产物目录（BuildTemp 不清理）

- 当前实机回放：`BuildTemp/RiverScene/stage2c-width5/replay/mode1/`
- 当前回归：`BuildTemp/RiverScene/stage2c-width5/regression/`
- 当前图件：`BuildTemp/RiverScene/stage2c-width5/out/`（`scene_92_40_*`、`scene_87_55_*`、`scene_87_51_*`、`scene_91_33_*`、`scene_summary.json`）
- 当前差异图：`BuildTemp/RiverScene/stage2c-width5/diff/`
- 河宽对照：`compare_width_water_92_40.png`、`compare_width_bank_distance_92_40.png`、`compare_width_bank_profile_92_40.png`
- 阶段 2B 产物：`BuildTemp/RiverScene/stage2b-proportional/`、`stage2b-terrain/`、`stage2b-bend/`
- 阶段 2 产物：`BuildTemp/RiverScene/stage2-clearance/`
- 阶段 0/1：`BuildTemp/RiverScene/20261229-stage0/`、`stage1-probe/`

### 当前游戏内贴图资产

- 岸边贴花（2048×256 DXT5，mod `(1) CIV5MPDLL/ART/Decals/`，已部署到 v72 的 `ART/Decals/`）：
  - `sp_lakeshore_bank_d.dds`：湖岸/沙岸主贴图；
  - `sp_bank_transition_d.dds`：细河岸 → 湖岸过渡；
  - `sp_bank_meadow_d.dds`：草原；
  - `sp_bank_steppe_d.dds`：干草原；
  - `sp_bank_rock_d.dds`：岩岸。
- 生成脚本（当前是**程序生成**，不是 AI）：
  - `sp64/render/tools/greatriver_bank_textures.py`
  - `sp64/render/tools/greatriver_biomes.py`
- 水面贴图：
  - `river_alpha_new.dds`、`river_diffuse_new.dds` 是**基础游戏资源**，不在 mod 里；
  - R4.6 局部 inlet atlas 目前是运行时由这两张图 + mesh inlet 烘焙（`c5r::water::inlet::Atlas`），不是单独 DDS；
  - 水面 diffuse 平均 RGB 约 `(24, 62, 52)`，非常深；这是实机深色水面的主要来源。
- 阶段 4 装饰贴图：`sp_rill_*`、`sp_silt_*`、`sp_fringe_*`、`sp_delta_*`，本阶段不要动。
- 当前 bank decal 几何：`kBankDecalOuter = 11.4`、`kBankStripWorldWidth = 11.4 - 0.48*8`；实际陆上覆盖只有约 4 个世界单位，而岸坡 reach 约 13 单位（`(92,40)`），岸坡大部分仍是裸地形。这是阶段 3 要处理的点之一。

## 5. 最近讨论的重要结论（务必先读）

### 5.1 用户对“黑/岸宽”的反馈

- 用户看实机截图认为：**当前实机河道看起来是自然的**，没有明显扇形条纹或裸岸带；“岸比河宽很多”的问题在阶段 2B/2C 已经解决（岸坡随河宽缩放）。
- 实机深色边的主要来源是 `river_diffuse_new` 太深（约 24,62,52）+ 水边 alpha 渐隐，不是贴花贴图坏了。
- 用户反对“继续用程序生成游戏内贴图”，希望**美术贴图用 AI 生成**；但 alpha 遮罩、无缝平铺、DDS 打包仍应由程序做。

### 5.2 不要相信俯视模拟图

- 为看“AI 贴图贴到河岸上”，在 `BuildTemp/RiverScene/bank-ai-mockup/render_mockup.py` 写了一个俯视模拟器，用真实贴花几何/UV 贴图。
- 模拟图里出现扇形条纹、水面条纹、地形台阶、亮沙条带等，**明显比实机夸张**：
  - 贴花是隔离高对比渲染，V 插值的扇形在实机的地形纹理/光照/水面/分辨率下几乎看不出来；
  - 水面/地形是简化近似，没有游戏的水面着色和地形纹理；
  - 俯视视角把岸带摊开，游戏斜视角会压缩。
- 用“纯色 RGB + 真实贴花 alpha”测试（`debug_flat_rgb.png`）证明扇形条纹来自隔离渲染的贴花网格/alpha V 插值，不是贴图 RGB；但**实机截图显示它不明显**。
- 结论：**不要把俯视模拟图当验收依据，也不要仅凭它去重建贴花网格**。验收以**实机同机位截图**和真实离线图为准。模拟图只用于理解 UV/贴图映射方向。

### 5.3 AI 样张现状（未进游戏）

- ComfyUI 已启动，工作流：Qwen-Image 2.1 文生图 增强；启动脚本 `F:\AI\start-comfyui.bat --no-browser`。
- 5 张样张在 `dsh-image-gen/`（未跟踪）：
  - `image-e475c957.png`：草原岸；
  - `image-6de8a1c4.png`：干草原岸；
  - `image-69eed4c9.png`：岩岸；
  - `image-694df914.png`：沙岸；
  - `image-b45a0903.png`：水面 diffuse。
- 问题：1344×768、偏写实/偏暗、不是无缝条带；沙岸有水线浪花；水面图边缘有浅滩/陆地；都还不能直接做 2048×256 DXT5。
- 若要继续 AI 贴图：用现有 DDS/实机截图做风格参考，重出更接近 Civ5 绘画感、更亮、可平铺的条带；AI 出 RGB，程序做 alpha/无缝/DDS；必要时从 AI 明度生成 height/spec 放贴花槽 1 做立体感；先在实机小范围替换验收。

## 6. 下一阶段：阶段 3（水色、alpha、岸边贴花）

方案见 `RIVER_SCENE_PLAN.md` 第 6 节，核心门槛：

### 6.1 水面 alpha

- R4.6 局部岸距 alpha 扩展为全河统一工具；
- 按**最终外岸距离**生成局部 alpha，不是原始 ribbon 宽度；
- 主河与支流 diffuse 在同一局部 XY 图集采样；
- 透明边缘相交时，三角形内部不能从不透明中心穿过；
- 必要时切分长三角形，但保持共享边和真实外岸。

### 6.2 岸边贴花

- 内缘覆盖水线，压入水面约 **0.5–1.5 世界单位**；
- 外缘渐隐到原地形，不允许留下未覆盖的常规地形带；
- 贴花只负责材质，不改变水面形状；
- 草原/荒漠/森林/岩岸分别控制带宽和颜色；
- 汇流开口按真实开口裁掉旧岸带，不能横跨汇口。

### 6.3 验收

- `scene_<case>_alpha.png`（按真实 alpha 图，不是单色）；
- `scene_<case>_decals.png`（贴花实际覆盖，不是矩形框）；
- 给出**贴花在水内的面积比例**和异常段位置；
- 不能只检查顶点 UV，必须检查三角形内部采样；
- 无“汇流中间横着一条旧岸”或明显水色跳块；
- A/B 回归、共享边、负面积、穿出继续通过。

### 6.4 建议的实现顺序（根据最近讨论调整）

1. **先实机确认当前 7DB210CA 版本**：同机位截图，确认岸宽/黑边观感；不要只凭俯视模拟图。
2. **先做几何小修**（如果实机确认需要）：
   - 岸贴花陆上覆盖只有约 4 单位，岸坡 reach 约 13；可考虑让 `kBankDecalOuter` 随河宽/岸坡 reach 走、覆盖岸坡并外缘渐隐；
   - 若改贴花网格，必须实机验证，不要因俯视模拟图的扇形条纹就大改；若改，优先规则细分条带（跨岸 4–6 行）而不是扇形三角。
3. **再统一水色/alpha**：
   - 浅水区提亮/偏青绿，中心深青；避免深色水以 0.5 alpha 盖亮岸形成黑边；
   - 局部 alpha 按最终外岸距离；主河/支流同图集。
4. **贴花纹理**：
   - 如果走 AI：先做无缝 2048×256 条带、亮度匹配地貌、无浪花/无深水；程序 alpha；height/spec 槽 1；
   - 如果暂时保留程序贴图：先调亮/匹配，至少解决“黑”和“湿带过宽”。
5. 阶段 3 后再做阶段 4（装饰/沙洲）和阶段 5（船舶整船占用/通航走廊）。

## 7. 待处理 / 风险

- A/B 的 `CENTERLINE_OUTSIDE` 各 1：A `(21,50)`、B `(112,59)`，端点/邻格提示，未处理。
- A/B 全图最小净空 **+0.0022** 很紧；阶段 3 改水面/地形后要重新跑 `r4_verify.py` 和 `r4_junction_probe.py`；必要时增大 `LowerWaterEdgePokes` 的安全余量。
- 当前 bank decal 陆上宽度约 4 单位、岸坡约 13 单位，存在裸岸坡带；但实机观感可接受，是否加宽需实机对照。
- 当前 AI 样张偏暗/写实/不平铺；不要直接替换现有 DDS。
- `dsh-image-gen/` 是未跟踪目录（5 张样张）；提交前决定是移入 BuildTemp 还是只保留文档引用，避免把大图误提交。
- ComfyUI 进程仍在运行；如果不再出图可执行 `F:\AI\stop-comfyui.bat`。
- 当前工作区没有未提交的代码改动；只有未跟踪的 `dsh-image-gen/`。

## 8. 常用命令

### 编译 lab（在仓库根目录，cmd 内调用 VS2022 vcvars64）

```powershell
$out='BuildTemp/RiverScene/stage2c-width5'
$line='call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul && cl /nologo /std:c++17 /EHsc /O2 /utf-8 /Isp64/server/src/render /Isp64/options /Isp64/options/include /Isp64/models/include /Isp64/shell/common /Isp64/server/src/feed /Isp64/ipc /Isp64/render/include /Isp64/server/src /Isp64/ipc/include /Isp64/server/include /Fo'+$out+'/lab/lab.obj /Fe'+$out+'/lab/lab.exe sp64/render/tools/greatriverlab/offline_lab.cpp'
cmd /c $line
```

### 回放实机快照

```powershell
$env:SP64_R4_STAGES='1'
$s='BuildTemp/R4-runs/ship-diagnosis/snapshot'
python sp64/render/tools/greatriverlab/replay_stock.py `
  "$out/lab/lab.exe" "$s/river-snapshot-latest.json" "$s/stock-river-3.txt" `
  --out-dir "$out/replay" --modes 1
```

### A/B 回归

```powershell
python sp64/render/tools/greatriverlab/r4_0_baseline.py --run-dir BuildTemp/RiverScene/stage2c-width5/regression
```

### 预览图

```powershell
python sp64/render/tools/greatriverlab/r5_scene_preview.py `
  --run-dir BuildTemp/RiverScene/stage2c-width5/replay/mode1 `
  --out-dir BuildTemp/RiverScene/stage2c-width5/out `
  --case 92,40 --case 87,55 --case 87,51 --case 91,33 `
  --ship 87,55,30,9,0,UNIT_ENTERPRISE `
  --git-head c7e2a09b `
  --source-snapshot BuildTemp/R4-runs/ship-diagnosis/snapshot/river-snapshot-latest.json
```

### 编译 release server

```powershell
$env:C5_EXE_TABLES='D:\Civ5Projects\SP\MPDLL\exe-tables'
$env:PATH='C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;'+$env:PATH
python sp64/server/build_server.py --src sp64/interfaces `
  --out BuildTemp/RiverScene/stage2c-width5-server --config release `
  --deps BuildTemp/vp64build-rel --offline --unlocked --no-proxy `
  --zlib-tarball deps/zlib-1.2.3.tar.gz
```

### 部署

先确认没有 `CivilizationV*` / `server` / `sp64helper` 进程；备份旧 `server.exe`；复制新文件；核对新旧 SHA-256。不要覆盖运行中的游戏文件。

## 9. 工作约定

- 用户使用中文；要求实际开发与离线/实机图验收，不接受只给方案。
- 不清理 `BuildTemp`；新结果放版本化目录。
- 本地分阶段提交，不推送。
- 部署前备份并核对哈希；游戏运行中不覆盖。
- 验收优先实机同机位截图；俯视模拟图只能辅助理解 UV/贴图映射，不能当最终观感依据。
- 用户明确倾向：**游戏内美术贴图用 AI 生成**，程序负责 alpha/无缝/DDS/几何；不要再把程序生成的噪声图当成最终美术方向。
- 当前阶段 2C 已部署，阶段 3 尚未开始改贴图/alpha/贴花代码。

## 10. 阶段 5 工作分支（2026-12-29 晚）

阶段 5A/5B 最初在独立 worktree `D:\Civ5Projects\SP\MPDLL\.agents\worktrees\r5-stage5-ships`
（分支 `r5-stage5-ships`）里实现，2026-12-29 晚已 **fast-forward 合入 `feat/great-river-network`**
（仓库没有独立的 `net` 分支）：

- `d9ce70fb`：5A 锚点 yaw/可用宽度、停泊朝向、运输船单成员 art row、`SP64_GreatRiverShipSize` 自动缩放表；
- `ecfae04a`：5B 主河走廊 + A 投影移动；
- `0fa180af`：5B 移动船局部水面高度（`rootZ`/`riverWater`）；
- `e6d41ee1`：本交接说明；
- 报告：`R5_STAGE5A_REPORT.md`、`R5_STAGE5B_REPORT.md`；
- 构建：`BuildTemp/RiverScene/stage5b-server/bin/server.exe`（`F73D969C…`，worktree 构建，未直接部署；合并后改用 `stage5-merged-server`）。
- 合并时另一个 agent 的未提交改动（`srv_greatriver.h`、`srv_greatriver_decals.h`、`srv_render_scene.cpp`、
  `srv_residency_source.cpp/.h`、`stock_replay.h` 及未跟踪的 `srv_greatriver_material.h`、`dsh-image-gen/`）
  已先备份到 `BuildTemp/RiverScene/merge-stage5-backup/`、临时 stash，合并后原样 pop 恢复，未提交；
  git 自动合并了 `stock_replay.h`、`srv_greatriver.h`、`srv_render_scene.cpp`，无冲突标记。
- 合并后的首次构建/部署见下一节（主工作区同时含另一个 agent 的未提交阶段 3/4 改动）。

### 2026-12-29 22:21 合并部署（含对方阶段 3/4 未提交改动）

- 主工作区（`47e3f0e2` + 对方未提交的 6 个修改文件和 `srv_greatriver_material.h`）构建 release server：
  - `BuildTemp/RiverScene/stage5-merged-server/bin/server.exe`；
  - SHA-256 `64D3F59FDD8EEAAF605875FA0A8807960AD5A328F12F253A967FAECF78AB1B96`；
  - 编译日志确认 `srv_residency_source.cpp`、`srv_render_scene.cpp`、`srv_units_core.cpp`、`srv_units_scene.cpp`、`srv_unit_great_river_scale.cpp` 均参与编译。
- 已部署到 `E:\Documents\My Games\Sid Meier's Civilization 5\MODS\(1) CIV5MPDLL (v 72)\`：
  - `DLL/SP64/server.exe`（替换前备份 `server.exe.bak_before_stage5merged_20261229_222110`，旧哈希 `E90F4F75…`）；
  - `DB/NewTableChanges.sql`（新增 `SP64_GreatRiverShipSize` 及 12 行实测船型尺寸）；
  - `DB/GreatRiver/SP_GreatRiver_ArtDefines.xml`（5 个单成员运输船 art row）；
  - `.modinfo` 增加 `DB/GreatRiver/SP_GreatRiver_ArtDefines.xml` 的 UpdateDatabase 与 File 条目，并更新 `NewTableChanges.sql` 的 md5（备份 `.modinfo.bak_before_stage5merged_20261229_222110`、`DB/NewTableChanges.sql.bak_before_stage5merged_20261229_222110`）。
- 合并后的 lab 回放（`BuildTemp/RiverScene/stage5-merged/replay/mode1/`）：`river ship anchors 26/26`、水边净空 356、共享边 7/7、共享岸边 34、最大生成面积 30.56，与 5A/2C 一致。
- **尚未游戏内验收**：5A/5B 的 yaw、单成员运输船、自动缩放、移动投影/进出大河混合，以及对方阶段 3/4 的岸滩/岩石材质、岸线贴花开关，都需要实机截图确认。
- 对方改动仍未提交；本分支领先 origin 6 个提交（含本部署记录），未推送。

### 2026-12-29 22:41 阶段 5 修复部署（缩放/船头/直线之字）

实机反馈：船缩得太小、船头固定方向不跟行进方向、直线走之字形。修复提交 `fc759d45`：

- **缩放**：`SP64_GreatRiverShipSize` 有行时 `auto = min(1, 16 / Beam)`，不再被
  `GreatRiverShipScale` 选项的 50% 压住；手动 `SP64_GreatRiverShipScale` 行仍优先；无 size 行的类型才
  回落到选项。运输船（embarked 陆军）按 stock embarked art row 查尺寸；新增
  `ART_DEF_UNIT_GALLEY`、`_GALLEON`、`_TRANSPORT`、`_U_POLYNESIAN_WAR_CANOE`、`_U_DANISH_LONGBOAT`
  5 行实测尺寸。用户 `SP64Options.ini` 的 `GreatRiverShipScale` 由 50 改为 100（fallback）。
- **船头方向**：移动船按 stock root 位移方向（其次 `facing`）选择走廊切线正/反，并做 300 ms 最短弧
  缓动；停泊船锚点 yaw 也按 `u.facing` 半平面翻转。
- **直线之字**：`RiverPlan::stemPoints` 在 `SyncPlanSectionsFromMesh` 之前保存平滑 stem；
  `BuildShipAnchors` 的走廊位置/yaw 改用 stem（不再用带岸线摆动的 mesh 中点）；`NearestCorridor`
  插值走廊自带 yaw。lab 调试 dump：path 1 直线段横向偏移 0.00、船头稳定 -60.0°（原 ±15° 摆动）。
- 报告：`R5_STAGE5_FIX_REPORT.md`。
- 构建/部署：`BuildTemp/RiverScene/stage5-fix-server/bin/server.exe`，SHA-256
  `593FFA9A0C5103E29CE5B14408D250BF561D8395478D4D9663AC16AE991D47D5`；已替换部署的 `server.exe`
  （旧 `64D3F59F…` 备份 `server.exe.bak_before_stage5fix_20261229_224117`）；部署 `NewTableChanges.sql`
  （新 md5 `DE9A2D335F905DF6E4B9134516F09A91`，modinfo 已同步）；`SP64Options.ini` 备份
  `SP64Options.ini.bak_before_stage5fix_20261229_224117`。本次构建包含对方截至 22:40 的未提交改动
  （含 `pipeline.cpp`/`blendpass.cpp`/`bank_texture.h`）。
- lab 回放：`river ship anchors 26/26`、水边净空 356、共享边 7/7、共享岸边 34、最大生成面积 30.56，与修复前一致。
- **仍待游戏内验收**：缩放观感、船头正反/掉头缓动、直线稳定性；以及对方阶段 3/4 的岸滩/岩石材质等。

### 2026-12-29 22:54 B 弧长法修正（弯道转向）

实机反馈：转弯时船不顺着河转，突兀变成垂直河流方向，长距离连续过弯更明显。原因：上一版的
300 ms 朝向缓动在弯道上追不上河道切线（滞后 60–80°），且 A 投影的全局最近点在弯道会跳变。
提交 `6779f2a3` 改为 **B 弧长法**：

- `RiverCorridorPoint` 增加 `along`；`BuildShipAnchors` 按 stem 计算弧长。
- 移动船锁定一条走廊路径，在 `corridorS` 附近的弧长窗口内跟踪（`±max(16, 3*步长+8)`），
  不再全局找最近点；`corridorDir` 由弧长前进/后退决定。
- 船头直接取当前弧长处的走廊切线（无 300 ms 滞后）；只有掉头/大幅跳变才以 `12 rad/s`
  限速转向（180° 约 0.26 s）。
- 数值模拟（真实走廊 + 地块链，64 单位/秒，60 fps）：path 1/3/2/0 的 `|船头-河道切线|` 最大均为 0.0°
  （A + 300 ms 缓动时分别为 47.0° / 65.1° / 78.6° / —）。
- 报告：`R5_STAGE5B_ARC_REPORT.md`。
- 构建/部署：`BuildTemp/RiverScene/stage5-b-server/bin/server.exe`，SHA-256
  `8B5ECB0BE22923EECE82105C41DA42A4AC65E2D77FAE3BB9ED59F57F5BBF0DEE`；已替换部署的 `server.exe`
  （旧 `593FFA9A…` 备份 `server.exe.bak_before_stage5b_20261229_225459`）；SQL/modinfo/SP64Options.ini 未变。
  本次构建包含对方截至构建时的未提交改动（`pipeline.cpp`/`blendpass.cpp`/`bank_texture.h`/`srv_residency_source.*` 等）。
- lab 回放：`river ship anchors 26/26`、水边净空 356、共享边 7/7、共享岸边 34、最大生成面积 30.56，与之前一致。
- **仍待游戏内验收**：弯道转向、掉头、进出大河、长距离移动。

### 2026-12-30 11:31 真实 trace 驱动的运动修正

- 用临时 trace 版 server（`B214648F…`）抓了真实长距离移动（trace 存
  `BuildTemp/RiverScene/stage5-trace-view/river-ship-trace.csv`，另有 11:28 的
  `river-ship-trace-1128.csv`），发现：位置记录是台阶式的（4972 帧 step=0、1787 帧跳变，最大 7.37，
  输出最大 8.75）；off-river 仍在投影并在 t≈16.4 s 重锁定到另一段河道、偏转约 120°；
  on-river 有 4637/6759 帧 partial blend、船头最多偏离河道切线约 120°；首尾反转 12 rad/s 约 0.26 s 原地掉头。
- 真实 trace 视图：`BuildTemp/RiverScene/stage5-trace-view/trace_current_*.png/.gif`；
  分析见 `R5_STAGE5B_MOTION_SIM_REPORT.md` 第 6 节。
- 修正提交 `b19c8958`：只在 onRiver 时投影；进出大河改 0.3 s 时间 blend；stock root 用 0.04 s EMA 平滑；
  `corridorS` 带加速度限制、曲率前瞻限速（100°/s）、直道追回（240 单位/s）和滞后追回；
  跟踪窗口以船当前 s 为中心；船头取走廊切线，掉头限速 3 rad/s（180° 约 1.05 s）；出发时对齐船头；
  off-river 的 riverActive 船也平滑 root/yaw；`animating()` 在平滑未收敛时请求重绘；临时 trace 钩子已移除。
- 报告：`R5_STAGE5B_MOTION_FIX_REPORT.md`。
- 构建/部署：`BuildTemp/RiverScene/stage5-motion-server/bin/server.exe`，SHA-256
  `558994851F39CB18A4D20BC9880D2301A344D9F8F6FCD8E899857ACB37BE9E96`；旧 trace 构建备份
  `server.exe.bak_before_motion_20261230_113111`（`B214648F…`）；SQL/modinfo/SP64Options.ini 未变；
  `Logs\SP64\river-ship-trace.enable` 已删除。
- lab 回放：`river ship anchors 26/26`、水边净空 356、共享边 7/7、共享岸边 34、最大生成面积 30.56，与之前一致。
- **尚未实现**：用 `kUnitMoved` 路径取终点、按整段行程归一化的路线感知时间扭曲；到港 settle。
- **仍待游戏内验收**：off-river 不再被拉向河道、位置台阶变平滑、yaw 不再偏转、掉头变慢、长多弯路线是否落后。

### 2026-12-30 11:55 yaw-only 模型（root 跟随旗子，只改船头）与“下大河不显示模型”

- 实机反馈 b19c8958 旗子与模型不同步、轨迹依然奇怪：其 root 平滑+走廊投影使模型输出离 stock root
  平均 3.24、最大 15.7 单位，而旗子用 stock root。离线改用 yaw-only 模型并在真实 trace 上验证：
  root 与 stock root 距离 0；on-river 正常弯道船头 vs 河道切线平均 1.64°、最大 19.66°（无 >20°）；
  仅两段掉头过程偏离 >30°（0.72 s / 0.82 s）；yaw 最大 200°/s、平均 68.5°/s；root 台阶
  最大 7.37 与 trace 一致（旗子+模型共享）。工具 `r5_ship_yaw_sim.py`，图件
  `BuildTemp/RiverScene/stage5-trace-view/yaw_only_final/`，报告 `R5_STAGE5B_YAW_MODEL_REPORT.md`。
- “单位下大河不显示模型”排查（11:34 运行 `20261230-113414-42692-1`，server `55899485…`）：
  art/precheck/单位绘制日志全部正常（295 art rows 0 failed；`PrecheckFailed=0 UnitRefused=0
  FrameFailed=0`；`x bad=0`；`extras GreatRiverShipScale failures=0`；`drawn_units=74492`），
  部署包 XML/SQL/modinfo/options 齐全。原因是 b19c8958 在 on-river 时把模型 `io.root` 覆盖到
  走廊/平滑 root，模型被移离单位/旗子（trace 中平均 3.24、最大 15.7，走廊距离 14–33）——
  不是缺 art 行或加载失败。
- 修正提交 `e18fd1b7`：`GreatRiverShipScale` 删除 root 覆盖/EMA/走廊位置投影/位置 blend/off-river
  位置平滑；root 永不覆盖（= stock root = 旗子位置），只改 yaw（200°/s 限速、0.3 s 进出 blend、
  局部窗口弧长跟踪 200 单位/s、无出发 snap）和 scale；临时 trace 钩子移除。
- 构建/部署：干净 worktree（HEAD `6b3b3a5b` + 仅该文件改动，不含工作区里他人的未提交渲染改动）
  `build_server.py --config release`，输出 `BuildTemp/RiverScene/stage5-yaw-clean/`，SHA-256
  `16B36ABB85C230A73DEB370C48807643C69FB76EB3B79C5C0F731F3B0A06BE41`，已替换部署的
  `server.exe`；旧 B 构建 `C78FB3D9…` 备份 `server.exe.bak_before_yaw_20261230_115530`；
  SQL/modinfo/SP64Options.ini 未变；`river-ship-trace.enable` 已删除。
- **仍待游戏内验收**：模型恢复显示、旗子与模型同步、弯道/掉头观感；长多弯路线仍无路线感知时间扭曲。

### 2026-12-30 12:06 root 平滑（alpha-beta，不拉中心线）

- 依据用户要求“船移动光滑，中心线无所谓”：在 `e18fd1b7` yaw-only 基础上给 root 加
  alpha-beta 预测-校正（α=0.5、β=0.15、传送阈值 30、`hasRoot=false` 复位），只平滑 stock root，
  不投影到走廊；yaw/scale 不变；onRiver 时 rootZ 仍取走廊水面高程，`animating()` 加 ab 收敛判断。
- 离线对比工具：`r5_ship_motion_lab.py`（真实 trace，60 fps；hold/interp10/follow300/ema15/ab + old B 基线；
  图/动图 `BuildTemp/RiverScene/stage5-trace-view/root_lab/`）与 `r5_ship_synth_lab.py`
  （10 个合成压力场景，`BuildTemp/RiverScene/stage5-trace-view/synth_lab/`），
  第二份真实 trace 3 个单位结果在 `BuildTemp/RiverScene/stage5-trace-view/second_trace/`。
  报告：`R5_STAGE5B_ROOT_MOTION_REPORT.md`。
- 关键结果（主 trace，60 fps）：ab 同步误差 0.69/1.31/4.37（平均/p90/max，old B 4.45/12.95/16.92，
  hold 0.66/1.53/4.47）；单帧步长 p99 6.43（hold 6.86），>6/>7/>8 帧数 15/5/2（hold 25/7/5），
  加速度 p90 6780（hold 9399）；max 步长 10.80 略高于 hold 9.17（18.34 s 追平）。
  合成 coarse_20ms 卡顿 1 vs hold 62；burst_gap 加速度峰值 16895 vs hold 31957。
- 构建/部署：主工作区当前树（含另一位 agent 的 stage3 岸滩未提交渲染改动）构建
  `BuildTemp/RiverScene/stage5-root-ab-server`，release SHA-256
  `35622D942736EB1B23F3FE79691B68168978CA1205069BD16DB44C64513CFCE1`；12:17:14 部署；
  旧 stage3-meadow `3E424F7D…` 备份 `server.exe.bak_before_rootab_20261230_120610`；中间构建 `A6BC0474…` 备份 `server.exe.bak_before_rootab2_20261230_120845`。
  lab 回放：锚点 26/26、水边净空 356、共享边 7/7、共享岸边 34、最大面积 30.56，与之前一致。
- **仍待实机验收**：旗子/模型同步、长多弯是否落后、到港小落点、18.3 s 跳变处的观感。

### 2026-12-30 12:17 船头改为沿实际运动方向（修正“船头不朝航行方向”）

- 反馈：船头没有朝向航行方向，整段一直一个方向。原因：yaw-only 只在 Great River 地块用走廊切线，
  离河回到 stock facing；真实 trace 的 19.4 s 移动只有 4.6–16.0 s 在 Great River 地块上，
  16.0 s 之后（含 16.6–18.0 s 快速段）全是 off-river；走廊切线在弯道也与运动方向差到 110°。
- 新 yaw：目标 = `atan2(abVY, abVX) + π/2`（alpha-beta root 速度方向），`kYawRate=360°/s`，
  速度 < `kHeadingSpeedMin=10` 保持上一朝向；河上/河下都生效；不再用走廊切线；corridor 只保留给
  onRiver 的 rootZ 水面高程/`riverWater`；仍尊重前序 extra 的 `rootTaken`。
- 离线（真实 trace，移动帧 n=2284，偏差 vs stock 运动方向 ±3 ms）：
  corridor yaw-only（e18fd1b7）mean 25.2 / p90 69.8 / max 173，>30° 696 帧、>60° 332 帧，
  离河 16.67–17.86 s 一直偏 66°；movement yaw 360 mean 6.9 / p90 1.8 / max 178，离河平均 1.3°；
  仅 3 段 >30°：起步 0.07 s（59°）和两次掉头 0.42 s / 0.36 s（178°，360°/s 转身中）。
  工具 `r5_ship_heading_lab.py`，图/动图 `BuildTemp/RiverScene/stage5-trace-view/heading_lab/`，
  报告 `R5_STAGE5B_HEADING_REPORT.md`。
- 构建/部署：`stage5-root-ab-server`（同 root 平滑构建），release SHA-256
  `35622D942736EB1B23F3FE79691B68168978CA1205069BD16DB44C64513CFCE1`，12:17:14 部署；
  上一版 `8A919C48…` 备份 `server.exe.bak_before_heading_20261230_121714`。
- **仍待实机验收**：船头是否沿航行方向（尤其离河快速段）、掉头 0.4–0.5 s 反向过渡是否可接受、根平滑/旗子同步。

### 2026-12-30 13:10 实机 trace 验证 + “静止后起步 snap” 航向修正

- 13:03 运行（server `689123C7…`，movement yaw 360°/s、无 snap）抓到
  `Logs\SP64\river-ship-trace.csv`，副本 `BuildTemp/RiverScene/stage5-trace-view/river-ship-trace-1307.csv`
  （94,900 行，5 单位；只有 131086 运输船有 root：hasRoot/heading/root 各 17103，rootTaken=0）。
- 结论：方向源正确（`yawTarget` 与 `atan2(abVY,abVX)+π/2` 偏差 mean 0.001°）；on-river 正常航行偏差
  p90 1.1–1.7°，off-river 加速段 p50 0.1–0.9°；**所有 >30° 都在“从静止起步后新航向与旧船头相反”的转身窗口**：
  7.90–8.17 s（0.26 s >30°，max 176°）、57.19–57.61 s、58.77–59.18 s（两次起步，max 180°）；
  360°/s 转 180° 要 0.5 s，船已按新方向高速移动但船头还朝旧方向。
- 修正：`kYawRate` 360→720°/s；新增 `kHeadingIdleSnap=0.20 s`、`headingMoved/headingIdle` 状态；
  静止 ≥0.2 s 后重新出发（或第一次移动）时起步帧直接把船头对齐新航向（在静止中转向），
  航行中按 720°/s 限速；到港/teleport/rootTaken 复位。
  对 13:03 trace 离线重放：mean 13.63→0.81°、p90 56.53→1.34°、>30° 180 帧→3 个单帧（AB 速度未更新的起步帧）；
  原 12/29 trace：mean 0.5°、p90 1.1°、p99 2.1°、>30° 1 帧。
  工具 `r5_ship_heading_lab.py`（`--yaw-rate` 720，snap），报告 `R5_STAGE5B_HEADING_REPORT.md`。
- root 在同份 trace：60 fps 移动帧 outRoot 步长 p50 4.20 / p90 9.03 / p99 12.12 / max 12.55
  （该段最高速度 ~847 单位/s），同步误差 mean 0.46 / p90 0.87 / max 2.34；root-stock 差 mean 0.06 / p99 1.65 / max 5.12。
- 部署：临时 trace 构建（含 snap 720）`stage5-trace-heading-server` SHA-256
  `AFDFE4E536BF70701230F0372D0021F0A61B6727B6F1951EC40BE6D53DCFE663`，13:10:52 部署，
  trace enable 仍存在；上一版 trace `689123C7…` 备份 `server.exe.bak_before_snap_20261230_131052`。
  干净构建（无 trace）`stage5-root-ab-server` SHA-256
  `5EB136BDB5AE7A25018689B6BB0894D7AC4785EC2CED6660E9B4E343F9D7A4E0` 已就绪，确认后再部署并删除 enable。
- **仍待实机验收**：起步/掉头是否不再出现船头反向；旗子同步与长路线滞后仍待看。

### 2026-12-30 13:29 下河单位显示单艘运输船（controller 也换单成员 row）

- 12:06 的 SQL art row 修复生效（重启后 `Civ5DebugDatabase.db` 有 5 行 SP row，Database.log 无
  XMLSerializer 错误），但 `12:23` 运行出现新拒绝：`UnitRefused: unit (0,155665) UNIT_SPARTAN300:
  BadInput: figure 1 of 1 (ART_DEF_UNIT_SP_RIVER_TRANSPORT_GALLEY)`（`render.log` 12:25:49，
  `refused=9420`）。原因是 `UnitsCore::inputOf()`（动画 controller 输入）仍用 stock 两成员 row
  → controller 生成 figure 0/1；`buildList()` 只换了自己的 `ui.art_row` 为单成员 SP row →
  `draw.cpp::prepare` 报 `figure 1 of 1`，整只单位不画。5A 只换了绘制侧。
- 修复提交 `771221b3`：`RiverTransportArtRow()` 共用 helper；`inputOf()` 与 `buildList()` 在
  `embarked && plot 的 riverAnchors 有效 && m_art->has_row(sp)` 时都换成单成员 SP row（缺行时
  两边都保留 stock row=两艘船）；`build()` 记录 `m_frameGrid` 供同帧 `inputOf()` 使用；
  `extraOverride()` 缩放 key 仍用 stock row。
- 构建/部署：HEAD `771221b3` 干净 worktree release 构建 `stage5-rivertransport-server`，SHA-256
  `A245D818654F5299881A4A1525ED8C83C5967A3F2DF6451A8A91617F816C1D0B`，13:29:13 部署；旧 trace
  构建 `AFDFE4E5…` 备份 `server.exe.bak_before_rivertransport_20261230_132913`；本次构建无 trace
  钩子，`river-ship-trace.enable` 已删；SQL/modinfo 保持 12:06 状态。
- **待实机验收**：单位下大河显示一艘运输船，`render.log` 不再出现 `BadInput: figure 1 of 1`。

### 2026-12-30 19:45 水域↔大河跨界时重建 controller 单位（单/双船 art row 跟随）

- 实机反馈（`362D30BC…`）：① 大河下水一条船，进水域后没船，回大河一条船；② 水域下水两条船，
  进大河只有移动时一条船、停下没船。日志（19:26 与 19:34 运行）：`figure 1 of 1
  (ART_DEF_UNIT_SP_RIVER_TRANSPORT_GALLEY)`（`UNIT_SPARTAN300`/`UNIT_SPEARMAN`/`UNIT_TASKFORCE_141`，
  totals `UnitRefused=18837`）与 `no pose program ... figure 1`（`UNIT_MILITIA_ANCIENT`，
  totals `UnitRefused=20823`）。
- 原因：controller 的 art row 在创建时定下（`AnimFeed::doCreate` → `core.inputOf`），跨大河边界
  只改 plot、不改 `kFlagEmbarked`，已有的“embarked 位变化才重读”不会触发。大河上创建（SP 单成员
  →1 figure）进水域后 draw 用 stock 两成员 → `no pose program ... figure 1`；水域创建（stock
  2 figures）进大河后 draw 用 SP 单成员 → `figure 1 of 1`（移动时 figure 1 不是 single 不出现在
  `u.figures`，所以偶尔能画 1 条；停下后触发拒绝）。
- 修复提交 `2bb19b6b`：`AnimFeed` 记录每个 held unit 创建时的 `art_row`（`m_heldArt`）；每帧
  `close()` 用 `core.inputOf(r, fresh)` 重算（`m_frameGrid` 已由同帧 `build()` 设置），
  art row 变化就 `doRemove` + `doCreate` 重建（跳过战斗/走回中的单位）；embarked 位/era 等已有
  重读逻辑保留。
- 构建/部署：HEAD `2bb19b6b` 干净 worktree release 构建 `stage5-rivertransport3-server`，
  SHA-256 `22D5DD80D6B29C5187236D635581611395A0A1B532F70B6F446497DF759E65A0`，19:45:20 部署；
  旧 `362D30BC…` 备份 `server.exe.bak_before_rivertransport2_20261230_194418`；无 trace 钩子；
  SQL/modinfo 不变。
- **待实机验收**：大河上移动/静止都 1 条船；水域 2 条；水域↔大河往返后仍正确；
  `render.log` 不再有 `figure 1 of 1` / `no pose program ... figure 1`。
