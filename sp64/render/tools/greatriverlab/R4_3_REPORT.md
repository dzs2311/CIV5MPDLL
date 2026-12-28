# R4.3 旧贴花区域重烘焙与 dock/源端匹配报告

日期：2026-12-28  
提交：`407961e0`（`fix(sp64): rebake moved river decals and harden dock/source matching (R4.3)`）  
干净回归目录：`BuildTemp/R4-runs/20261228-R4.3-final/`  
服务端构建目录：`BuildTemp/R4-runs/20261228-R4.3-server/`  
构建日志：`BuildTemp/R4-runs/20261228-R4.3-server-build.log`

## 1. 本阶段改动

### 1.1 `NearStockDock` 改用世界坐标（含 X 环绕）

`srv_greatriver_decals.h` 新增 `NearStockDock(x, y, docks, grid)`：

- dock 与贴花矩形都在高度场样本坐标中，但距离判定改按世界单位
  （`dx = (x - dock.x) * grid->sx`、`dy = (y - dock.y) * grid->sy`），
  阈值仍是 30 世界单位；
- `grid->wrapX` 时对 `dx` 做 `period * round(dx / period)` 环绕修正，
  修复横跨地图接缝的 dock 附近 endcap 漏判。

`offline_lab.cpp` 增加对应断言（`samplesX=8192`、dock 在 `8190` 附近）：
环绕时 `(1,134)` 命中、`(1,135)` 不命中；关闭环绕时 `(1,100)` 不命中；
失败分别返回 31/32。

### 1.2 源端上游对边允许共享一岸

`srv_greatriver.h` 的 `otherRiverAtVertex` 原来要求 `A != skip && B != skip`
才检查 `(A,B)` 对边；现在只排除 `(tile,skip)` 边本身：

```cpp
// Only (tile,skip) is excluded. The opposite edge (A,B)
// necessarily shares one bank with it and can carry the upstream.
if (dAB >= 0 && edgeRiver(A, dAB)) return true;
```

这与生成器保留源细河边的行为配套，修复源端上游方向选择。

### 1.3 `MergeBankDecals` 返回实际改动的贴花区域

- 新增可选输出参数 `affected`（`std::vector<DecalRect>`），记录：
  - 被抑制/折叠的 dock 附近 `riverbank endcap`；
  - 在河口/湖口被裁剪（`clipped`）的 coast/shore/beach 贴花。
- 无 bank 且无 docks/mouths 时直接返回；`bank->decals` 非空时仍校验
  bank 顶点与贴图；endcap 边界检查改用 `tap->vertices.size()`（endcap 来自
  tap，而不是追加后的 `m`）。
- `Scene::composeGreatRiverDecals` 每次清空 `m_riverComposedRects`，
  合并成功后保存本次最终组成的贴花矩形（含被折叠/裁剪的原版贴花范围）。
- `Scene::greatRiverDecalPoll` 把当前 `m_riverComposedRects` 与上一轮
  `m_riverBakedRects` 合并、排序去重后一起提交烘焙；提交后把
  `m_riverBakedRects` 更新为当前范围。这样河道移动、贴花被抑制或消失时，
  旧位置也会重新烘焙，不再残留旧贴花或漏掉被改动的地形区域。

### 1.4 测试补充

- `offline_lab.cpp` 新增 `source` 场景：把源端外部上游边镜像到源格东侧
  两侧，断言上游方向改变时 dock 移到另一端，而前一格 Great River 与
  preserved edge 不动（dock offset 分别为 `+15.48` / `-15.48`）。

## 2. 验证

### 2.1 干净 R4.3 基线（`20261228-R4.3-final`）

`manifest.json`：

- `git_head=407961e0`，`git_status=''`（干净工作区）
- lab 构建 `rc=0`，exe SHA-256
  `67d26b6a033e667b4f6fc2b6406ea5a3e5656b5e8db9afb39e80aac1f2675aa6`
- 12 个合成场景全部 `rc=0`，`finished=2026-12-28 22:36:41`

| 指标 | A (152724) | B (173657) |
|---|---:|---:|
| mode 0 退出码 | 0 | 0 |
| mode 1 退出码 | 0 | 0 |
| 大河格附近水面顶点 | 29/29 | 43/43 |
| 原版细河共享边 | 8/8 docks | 9/9 docks |
| 主干与支流共享边 | 45 | 36 |
| 最大生成三角形面积 | 18.73 | 19.31 |
| mode 1 统一 docks / front / back | 8 / 8 / 0 | 9 / 9 / 0 |

与 R4.0/R4.1/R4.2 对比：上述指标全部一致，无回归。

### 2.2 新断言输出

`scenarios/scenario-source.log`：

```text
source upstream=-1 dock offset=15.48
source upstream=1 dock offset=-15.48
paths=1 decals=42 docks=1
mesh vb=136320 ib=17040 draws=1 docks=1
```

`scenarios/scenario-trough.log`：

```text
restored material samples=282
restored normal-height stain samples=2/2
adjacent stain cleaned=29, isolated paint preserved
```

### 2.3 运行时构建与移动探针

- R4.3 服务端从已提交的干净工作区重新构建成功（56 s）：
  `BuildTemp/R4-runs/20261228-R4.3-server/bin/server.exe`，
  SHA-256 `34b9016efc4f31a5f49b5c2fbf77033b18934af5e2e4f457f02025293764a3b1`，
  12809728 字节，mtime 2026-12-28 22:37:55。
- 使用该服务端 + 部署的 x64 core DLL 在 `BuildTemp/R4-runs/R43-probe/run/`
  加载 `IGE1.Civ5Save` 副本运行 `r42_move_probe.lua`：`lua test ... ok`、
  `run_server` 退出码 0（详见 `R4_2_REPORT.md` 2.3 节）。
- 注：本阶段提交的渲染改动不影响玩法 DLL；部署目录中的
  `CvGameCore_Expansion2_x64.dll` 保持 R4.2 版本（见下）。

## 3. 部署记录（R4.3）

部署前确认没有 `CivilizationV*` / `server` / `sp64helper` 进程运行。

| 项目 | 值 |
|---|---|
| 部署位置 | `E:\Documents\My Games\Sid Meier's Civilization 5\MODS\(1) CIV5MPDLL (v 72)\DLL\SP64\server.exe` |
| 新 server.exe | `34B9016EFC4F31A5F49B5C2FBF77033B18934AF5E2E4F457F02025293764A3B1`，12809728 字节，22:37:55 |
| 备份旧 server.exe | `server.exe.bak_r4_20261228_223805`，`2DD94906B356570F79AEFDB734109C5A816E5DB1C7DF875DA5F5D966A61A3889`（R4.2） |
| core DLL（未改动） | `8B65E1B3B79A23CCCA7CF4129BAA0ECA0F270014EA2776329C983ABC3A854918`，12042752 字节，21:10:55（R4.2 玩法改动） |

部署后 `server.exe` 与构建目录的哈希一致。

另外，R4.2 在 21:40 生成的 `tag=3` 实机快照已只读保全到
`BuildTemp/R4-runs/20261228-live-214052/source/`（含 `.json/.bin/.mat/.mesh/
.post.bin/.post.mat`、`stock-river-3.txt`、`stock-river-5.txt`），
避免下次实机运行覆盖。

## 4. 视觉用例状态

- **V1 `(66,18)`/`(67,18)`**：数据已确认是大河格保留源细河边 + 相邻普通草原格；
  R4.1c（大河格内清理）、R4.2（相邻河岸旧漆恢复）、R4.3（旧贴花范围重烘焙）
  已覆盖其已知机制，等待 R4.3 实机截图确认。
- **V2 `(26,52)`**：Great River 草地；R4.1 统一几何 + R4.2 相邻河岸 + R4.3
  重烘焙后等待实机复验。
- **V3 `(113,59)`**：IGE1 中是荒漠+冲积平原普通河格，不是大河格；live R3
  与 R4.1 重建 mesh 附近没有截图的直线水带。R4.2 的邻格旧漆恢复可能改善
  其旧漆部分，但水带本身仍无法从现有数据复现。
- **V4 `(46,41)`**：IGE1 中是水域，不是“丛林、河流”，不来自这局。

## 5. 下一步

1. 实机用 R4.3 `server.exe` 加载 `IGE1.Civ5Save`，确认 V1/V2 的截图效果；
   新的 `river-snapshot-latest.json/.mat/.post.mat/.mesh` 会给出实机对比数据。
2. **R4.4 两遍河床与绿色残留**：按 `R4_HANDOFF.md` 第 6 节输出原始高度、
   旧谷恢复后高度、两遍塑形结果、原始/最终材质、移除的 stock 面、水面覆盖
   与贴花分布，区分旧谷低于全局水面、冲积平原材质、残留细河面与旧贴花。
3. **R4.5–R4.7 河岸美术/水面/UV**：Codex 已留下 R4.5 边界原型
   `BuildTemp/R45-plan/bndproto.py`（从最终水面 mesh 提取真实外岸、
   按材质/弯曲生成 bank strip 的 Python 预览）；后续应把它从原型推进为
   正式 C++ 实现，并先核对 `R4_HANDOFF.md` 第 7 节要求。
4. 源细河边保留规则仍按用户要求未改动，等待决定。
