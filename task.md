# SiliFlow 10 天开发计划

> 2026-12-01 · 逐日排期版。`D1`~`D10` 为连续工作日，不虚构日历日期。
> 主线沿用中期答辩口径：**画布与编辑体验 → 仿真闭环 → 演示与交付**；Verilog / VCD 不进本轮。
> 状态记号：`[x]` 已完成 · `[~]` 半成品 · `[ ]` 未开始 · 勾选框 `- [ ]` 逐项打勾

---

## 0. 起点：现状实测（2026-12-01）

| 项 | 实测值 |
| --- | --- |
| 规模 | 约 15,800 行 / 74 个 `.h` `.cpp`（不含 3rd） |
| 已完成 | M0 底座、M1 数据层、U0 总线、S1 组合实时仿真、S2 五步时序、S3 真值表、Apple HIG 自绘 UI 套件 |
| 自检 | 156 项（P1）→ 217 项（加入 S2/S3 与元件库断言）；D9 收尾复测 217 项全过 |
| 元件库 | 36 个内置条目，`Library::CreateBuiltin()` 代码构造（逻辑门 / 时序 / 组合 / I/O / 布线） |
| 已验收 | M2 画布（D1 基线 + D9 全链路 14 步人工验收，见 `docs/D9-全链路验收.md`） |
| 空壳占位 | Verilog 导出导入、VCD 波形面板 |

**容易看错的两处**：

- `main/verilog/`、`main/panels/io/` 是**空目录**；菜单项存在 ≠ 功能存在。
- U0 之后位宽在**引脚**上：`Pin::width` / `ComponentInstance::width`，`Wire` 只有 `strokeWidth`（描边粗细，`core/Wire.h:75`）；导线位宽由两端引脚推出，上限 `kMaxBusWidth = 32`（`core/Logic.h`）。**不要写 `Wire::bits`，没有这个字段。**

---

## 1. 10 天边界（先定死，避免中途膨胀）

1. **本轮交付**：`T0 人工验收` + `U1 手感包` + `U2 仿真闭环（S2 / S3 / 元件库）` + 一个能演示的工程 + 同步后的文档。
2. **不做**：子电路（T3）、Verilog 导入导出、VCD 波形、真值表综合（S4）、ROM/RAM、暗色模式、i18n。理由见第 7 节。
3. **口径**：10-29 中期答辩按你的要求去掉了 Verilog / VCD / 波形，PPT 的 U3 已改为子电路、讲稿同步精简。本轮不加回来；若结题要求必须覆盖，另开专案并同步回改 PPT + 讲稿。
4. **每天的默认节奏**：上午写实现、下午接线与自测、收尾过第 2 节门槛。任何一天没过门槛，第二天先补，不带着坏基线上新功能。

---

## 2. 每日收尾硬门槛（10 天里每天都跑，不攒到最后）

1. `bash .workbuddy/buildcheck/build.sh` —— 全量重编 **0 告警**（本机安全策略拦 `MSBuild.exe`，交付构建仍是 `main/main.vcxproj`）。
2. `SiliFlow.exe --selfcheck` —— 退出码 0、断言全过，结果看 `selfcheck.log`。
3. `timeout 6 ./SiliFlow.exe` —— 退出码 124（活过窗口构造，没崩）。
4. **新增源文件同步改三处**：`main/main.vcxproj`、`main/main.vcxproj.filters`、`.workbuddy/buildcheck/CMakeLists.txt`。
5. **四条不变量**：依赖只向下、L3 之间不横向依赖（跨模块走 `core/Services.h` 的回调）；仿真值绝不写回 `ComponentInstance` / `Wire`；翻转电平与单步 tick 不进撤销栈；颜色字号尺寸只从 `ui::` 令牌取且过 `FromDIP()`。
6. 新命令行开关必须在 `main/cMain.cpp` 的 `OnInitCmdLine()` 里 `AddSwitch`；新程序入口最前面调 `sf::UseUtf8NarrowStrings()`。

---

## 3. 逐日计划

### D1 · 基线固化：M2 人工验收 + 缺陷清单

- [ ] **当日完成**
- **目标**：把「代码写完待人工验收」的 M2 变成可签字的状态，同时固化构建基线。后面 9 天都站在这个基线上。
- **上午 · 建基线**
  1. 跑第 2 节 1/2/3 三项，把 `build.log`、`selfcheck.log`、自检项数（71）、编译单元数记进验收记录。
  2. 记录当前 `git status`，确认工作树干净，作为回滚点。
- **上午 · 交互逐项手点**
  3. 元件放置：`ToolboxPanel` → `Services::cmdBeginPlacement` → 画布落点，检查旋转/镜像后引脚坐标（`ComponentInstance::TransformLocal`）。
  4. 连线与吸附：`CanvasEventHandler::SnappedPoint` → `CanvasPanel::Snap` → `CircuitSheet::SnapToPin`，检查引脚命中、折线控制点、删元件时 `SyncWireEndpoints` 级联删线。
  5. 框选 / 移动 / 删除 / 撤销重做：`SelectInRect`、`SnapshotCommand` + `ScopeTransaction`（`core/Command.h:94`），重点看**一次拖动是否只记一步撤销**。
  6. 属性面板改标签 / 值 / 位宽 → `Services::editComponent` → 画布刷新；旋转镜像按钮走 `Services::Rotate/Mirror`。
  7. 存盘重开：`Project::Save` / `Load` → `CircuitSheet::ToJson()`，比对元件数、导线数、引脚坐标、JSON 逐字段一致。
- **下午 · 仿真闭环手点**
  8. 画半加器：`and` + `xor` + 2 个 `input` 端口 + 2 个 `output` 端口 + `led`；单击翻转输入（位移 ≤3px，走 `Services::cmdSimTogglePin`），看导线着色与 LED 立即变化。
  9. 故意制造 `X`（输入悬空、`Z` 进引脚按 `X`）与多驱动冲突，确认状态栏提示而非静默判 0。
- **下午 · 归档**
  10. 新建 `docs/M2-人工验收记录.md`：逐项结论 + 缺陷清单，按 **阻塞 / 体验 / 可延后** 三级分类，阻塞项当天修掉或调整 D2 顺序。
- **涉及文件**：`docs/M2-人工验收记录.md`（新建）、`main/canvas/CanvasEventHandler.cpp`、`main/canvas/CanvasPanel.cpp`、`main/core/Command.cpp`、`main/core/Circuit.cpp`、`main/app/MainFrame.cpp`
- **产出**：可复现的基线日志 + 缺陷清单 + M2 状态结论。
- **当日验收**：第 2 节六项全过；半加器 4 种输入组合输出正确；存盘重开 JSON 一致；缺陷清单里无「阻塞」级未处理项。
- **依赖 / 风险**：无。若发现撤销栈或命中测试有系统性错误，**D2 必须顺延**，不能带着坏画布做剪贴板。

---

### D2 · E1 剪贴板：剪切 / 复制 / 粘贴 / 克隆

- [ ] **当日完成**
- **目标**：Ctrl+C / Ctrl+V 真能用，且粘贴不破坏 id 唯一性、位宽信息和撤销栈。
- **上午 · 纯逻辑（放 `core/`，不碰 wx）**
  1. 定义剪贴板片段格式：选中元件 + **两端都在选中集内的导线** + 悬空端点，序列化为 JSON 片段；字段必须带全 `defType` / `pos` / `rotation` / `mirrored` / `label` / `value` / `width`（元件位宽）、`Wire::strokeWidth`、控制点。
  2. 实现 id 重编与偏移：用 `CircuitSheet::nextCompId` / `nextWireId` 分配新 id，建立「旧 id → 新 id」映射，导线两端 `WireEndpoint` 的 `compId` / `pinIndex` 全部重写；粘贴位置带网格偏移（默认 `grid::kFine` 的整数倍），避免与原图完全重叠。
  3. 整批插入用**一个** `ScopeTransaction tx(sheet, undo, library, "粘贴")` 包住，保证一次 Ctrl+Z 全退；剪切 = 复制 + 删除，同样只记一步。
  4. 补 3 条自检到 `core/SelfCheck.cpp`：复制后 id 不冲突、内部导线连接关系保持、粘贴含 4 位元件时位宽不丢。
- **下午 · 接线（放 `app/`）**
  5. `MainFrame.cpp:877-879` 三个 `Bind` 从 `OnEditNotImplemented` 改到 `OnEditCut` / `OnEditCopy` / `OnEditPaste`；`MainMenuBar.cpp:29-31` 菜单项已有，只需补 Enable 状态（无选中时禁用）。
  6. `wxClipboard` 存取放 `app/`，`core/` 只吃/吐 JSON 字符串 —— 守住依赖方向。
  7. 加就地克隆（Ctrl+D）：复用同一段逻辑、不进系统剪贴板。
  8. 顺手把 `OnEditNotImplemented` 里对应的提示文案删掉，避免菜单显示「未实现」但功能已通。
- **涉及文件**：`main/core/Clipboard.h` / `Clipboard.cpp`（新建）、`main/core/Circuit.cpp`、`main/core/SelfCheck.cpp`、`main/app/MainFrame.cpp` / `.h`、`main/app/MainMenuBar.cpp`、`main/main.vcxproj` + `.filters` + `.workbuddy/buildcheck/CMakeLists.txt`（**三处都要加新文件**）
- **产出**：可用的剪贴板 + 3 条新自检。
- **当日验收**：框选 5 个元件（含一个 4 位元件及内部连线）→ Ctrl+C → 空白处 Ctrl+V，id 不冲突、连线不断、位置有偏移、位宽保留；**一步 Ctrl+Z 全部退回**；Ctrl+X 后再 Ctrl+V 同样成立；第 2 节六项全过。
- **依赖 / 风险**：D1 通过。风险是 `nextCompId` 与片段内旧 id 撞车 —— 粘贴前先取快照，插入后再校验全图 id 唯一（写进自检）。

---

### D3 · E3 / E4 / E5 + 偏好：对齐、编号、网格

- [ ] **当日完成**
- **目标**：把「固定 10px 网格 + 手工摆位」变成可配置、可批量的编辑体验。
- **上午 · 对齐与分布**
  1. 在 `core/Services.h` 加 `cmdAlign(mode)` / `cmdDistribute(mode)` 回调，由 `app/MainFrame` 注入、转发到当前画布；**不要在 panels 里 include canvas**（L3 不横向依赖）。
  2. 实现左 / 中 / 右对齐、上 / 中 / 下对齐、水平 / 垂直等距：基于 `SelectedComponents()` 的包围盒算偏移，整批移动同样用一个 `ScopeTransaction` 包成一步撤销。
  3. 菜单 / 工具栏入口加到 `MainMenuBar.cpp`、`MainFrame.h` 的 ID 枚举；尺寸图标只从 `ui::` 取、过 `FromDIP()`。
- **上午 · 标签自动编号**
  4. 放置与粘贴时按类型分配 `U1 U2…`（元件）/ `n1 n2…`（网络），扫描现有 `ComponentInstance::label` 找最大序号 +1；提供「批量重编当前图纸」命令，跳号不复用。
- **下午 · 网格与吸附**
  5. 当前吸附写死 `grid::kFine = 10`（`core/Types.h:36-40`、`CanvasPanel::Snap` 第 166 行）。改成运行时偏好：5 / 10 / 20 三档 + 吸附开关（复用 `CanvasPanel::SetSnapEnabled` / `m_snapEnabled`）+ 网格显示密度（复用 `CanvasRenderer::showGrid`），Shift 临时关吸附的行为保持不变。
  6. `MainFrame.cpp:880` 的 `wxID_PREFERENCES` 从 `OnEditNotImplemented` 改成真正的偏好对话框：网格档、吸附开关、自动保存间隔（D4 用）；用 `ui/UiKit.h` 的控件，别另画一套。
  7. `PropertyPanel.cpp:267` 的多选页目前是只读分类，补上「多选批量改标签/位宽」的最小编辑能力（走 `Services::editComponent`，一次事务）。
- **涉及文件**：`main/core/Services.h`、`main/core/Types.h`、`main/canvas/CanvasPanel.cpp` / `.h`、`main/canvas/CanvasEventHandler.cpp`、`main/canvas/CanvasRenderer.cpp`、`main/panels/PropertyPanel.cpp`、`main/app/MainFrame.cpp` / `.h`、`main/app/MainMenuBar.cpp` / `.h`
- **产出**：对齐/分布命令、自动编号、可配置网格与偏好对话框。
- **当日验收**：框选 5 个元件执行「水平等距」，间距一致且一步撤销；改网格为 20px 后拖元件只落在 20 的倍数上；关吸附可自由落点；偏好关闭重开仍生效；第 2 节六项全过。
- **依赖 / 风险**：D2。风险是网格档改动波及命中测试（`SnapToPin` 半径、`HitComponent` 容差），改完必须手点一次 D1 的连线用例。**本日下午的第 7 项是可砍项**（见第 5 节）。

---

### D4 · F1 自动保存 + F2 示例工程 + T1 阶段收尾

- [ ] **P1 人工验收**：实现与命令行回归已完成。按 [D4 验收清单](docs/D4-工程恢复与P1验收.md) 检查界面和强制退出恢复后，再确认封板。
- **目标**：交互层（U1 手感包）整体封板，跑一次完整阶段验收。
- **上午 · 自动保存 / 崩溃恢复**
  1. `MainFrame.h` 已有 `wxTimer m_simTimer`，另起一个 `m_autoSaveTimer`（-app 层持有，不进 `core/`）；间隔读 D3 的偏好值。
  2. 定时把 `Project::ToJson()` 快照写到工程同目录的 `.sfproj.autosave`，只在 `Project::dirty` 为真时写；正常保存成功后删掉临时文件。
  3. 启动时从用户恢复目录发现快照，提供恢复、放弃和稍后处理。恢复与正式加载共用 `Project::FromJson`，成功后保留正式路径并标记未保存。未命名工程的快照保存于用户恢复目录。
- **上午 · 文档同步**
  4. `README.md` 自检数 51 → 71（或 D4 当天的实际项数）；进度段改成真实状态。
  5. `docs/SiliFlow-自研EDA-设计方案.md` 第 10 章里程碑表：M2 状态按 D1 结论更新，S2/S3 状态按后续进展预留；第 12 章「待确认」里与本次决策冲突的条目标注结论。
- **下午 · 示例工程**
  6. 新建 `examples/` 放纯 JSON `.sfproj`：半加器、全加器、门级组合示例各一个（**4 位计数器和七段数码管示例要等 D6/D7，今天先放占位说明，D9 补齐**）。
  7. 每个示例都用 GUI 打开跑一遍，确认格式 v2 能被 `Project::Load` 正确读入、位宽字段没丢。
- **下午 · 阶段验收（T1 封板）**
  8. 完整走一遍：新建 → 放 5 个元件 → 连线 → Ctrl+C/V → 对齐 → 改标签 → 自动保存触发 → 强制结束进程 → 重启恢复 → 存盘重开逐字段一致。
  9. 第 2 节六项全过；新增源文件三处清单核对；更新本文件勾选项与第 0 节状态表。
- **涉及文件**：`main/app/MainFrame.cpp` / `.h`、`main/core/Project.cpp` / `.h`、`examples/*.sfproj`（新建）、`README.md`、`docs/SiliFlow-自研EDA-设计方案.md`、`task.md`
- **产出**：自动保存能力、3 个示例工程、同步后的文档、T1 阶段验收记录。
- **当日验收**： kill 进程后重启能恢复未保存内容；示例工程打开即可仿真；README 数字与 `--selfcheck` 输出一致；第 2 节六项全过。
- **依赖 / 风险**：D2、D3。风险是 autosave 与用户手动保存并发写同一文件 —— 用「先写临时名再原子替换」，并在正常保存路径里先停计时器，保存结束或取消后按偏好重启。

---

### D5 · S2 内核：五步 tick + 时序状态

- [x] **当日完成**
- **目标**：让 `Tick()` 从「只是计数」变成真正推动时序元件，且状态隔离不被撤销污染。
- **上午 · 状态结构**
  1. `core/sim/SimEngine.h:35` 的 `CompState` 现在只有 `eval` / `pinNet` / `outPins`。给它加时序槽位（寄存器锁存值、上一拍时钟值），**只放 `SimState` 体系内**，绝不写回 `ComponentInstance` / `Wire`。
  2. `Attach()` / `Reset()` / `MarkDirty()` 三条路径都要正确清/重建新槽位；`m_forced` 强制电平表在重建后不丢（既有不变量）。
  3. `GateEval.cpp:16` 的 `EvalKind::Dff` 目前只做分派；补「时钟上升沿采样输入 → 锁存 → 输出 Q」的行为，`KindOf()` 扩到 `dffe`（带使能）/ `register` / `counter`。
- **下午 · 五步时序（顺序不可换）**
  4. 重写 `SimEngine.cpp:608` 的 `Tick()`：时钟置高 → 组合 `Evaluate()` → 时序元件采样锁存 → 时钟置低 → 再 `Evaluate()`。先做**上升沿触发**，属性面板留出可扩展入口（设计方案 12 章第 7 条）。
  5. 组合环检测仍按结构找（DFS 三色标记，**D 触发器算打断点**），`DetectLoops()` 与时钟置高这一步不能互相干扰。
  6. 自检扩充到 `core/SelfCheck.cpp`：`clock → dff → dff` 2 位移位寄存器，单步 4 拍看到数据右移、复位归零；再加一组 4 位寄存器用例；**1 位与 4 位两组都要跑**（U0 的回归网）。
- **涉及文件**：`main/core/sim/SimEngine.cpp` / `.h`、`main/core/sim/GateEval.cpp` / `.h`、`main/core/sim/SimTypes.h`、`main/core/SelfCheck.cpp`
- **产出**：可用的五步 tick + 时序状态 + 新增自检用例。
- **当日验收**：`--selfcheck` 里移位寄存器 4 拍结果逐拍正确、复位归零；翻输入 / 单步 tick **不产生任何撤销记录**；`ComponentInstance` / `Wire` 在 tick 前后 `ToJson()` 逐字节相同（这条直接写成自检）；第 2 节六项全过。
- **依赖 / 风险**：D1 基线。最大风险是把状态写回图纸数据导致「撤销往回撤电平」—— 上面第 6 条的逐字节断言就是防这个的，**不能省**。

---

### D6 · S2 外围：时序元件库 + 节拍接线

- [x] **当日完成**
- **目标**：用户能在画布上真的摆出寄存器并看着它跑，而不是只在自检里跑。
- **上午 · 元件库扩充（B1 / B4）**
  1. `core/Library.cpp:355` 的 `CreateBuiltin()` 增加：`dff`（多位）、`dffe`（带使能）、`register`（可配位宽）、`counter`（可预置 / 可加减）、`clock` 加频率与触发沿属性、`pulse` 单脉冲。
  2. 每个新条目**必须打 `kind` 标签**，否则 `GateEval::KindOf()` 会判「未知标签」并让输出悬空（`GateEval.h` 顶部注释明确说绝不静默当 0）；引脚位宽走 `Pin::width`（0 = 跟随元件位宽参数），元件级 `ComponentInstance::width` 受 `kMaxBusWidth = 32` 钳位（`Component.cpp:413`）。
  3. 图元沿用 `MakeGate` / `MakePort` / `MakeBuffer` 那套工厂；尺寸从 `ui::` 令牌取。
- **下午 · 节拍与控制接线**
  4. `MainFrame.cpp:1132` 的 `OnSimTimer` 已调 `eng.Tick()`，接上 D5 新语义；频率档 `ID_SIM_FREQ_1`~`ID_SIM_FREQ_20`（`MainFrame.cpp:54-58` 已有映射）逐档手点，确认节拍速率正确。
  5. `ID_SIM_RUN` / `STOP` / `STEP` / `RESET` 的绑定与 `OnUpdateSim` 状态刷新逐项验证：单步只在停止态可用、运行时禁用、复位归零但**保留强制电平表** `m_forced` 的语义按设计方案确认一次。
  6. 状态栏第三栏（`Services::onSimStatus`）显示拍数 / 冲突数 / 位宽错配数；`onSimStateChanged` 触发导线重绘。
  7. 自检补「元件数量」断言：`SelfCheck.cpp:60` 现在写死 `lib->Size() >= 19`，按新库规模上调；每个新元件至少一条求值用例。
- **涉及文件**：`main/core/Library.cpp`、`main/core/sim/GateEval.cpp`、`main/app/MainFrame.cpp`、`main/app/MainMenuBar.cpp`、`main/core/SelfCheck.cpp`、`main/panels/PropertyPanel.cpp`（新属性项）
- **产出**：时序元件族 + 可操作的单步 / 自动节拍 / 复位。
- **当日验收**：画布上 `clock → dff → dff` 接成 2 位移位寄存器，单步 4 拍看到数据右移、自动节拍连续跑、复位归零；`--selfcheck` 全过；第 2 节六项全过。
- **依赖 / 风险**：D5。风险是时钟元件与自动节拍双重驱动造成一拍锁存两次 —— 明确「`clock` 元件只是图上的驱动源，实际节拍由 `wxTimer` 统一发」，别做两套时钟。

---

### D7 · B2 / B3 元件库：组合件 + I/O 件

- [x] **当日完成**
- **目标**：够画出「4 位计数器 → 七段数码管」这条演示链路所需的全部元件。
- **上午 · 组合件**
  1. `CreateBuiltin()` 增加 `mux`（多位选）、`decoder`、`comparator`、`addsub`；`GateEval` 补对应 `EvalKind` / 求值实现（按位运算，复用 `LogicVector` 与 `SimTypes.h` 的四值运算）。
  2. 已有 `splitter` 的位选/位拼接、同名 `tunnel` 合流（`SimEngine::MergeTunnels()`）保持不动，只回归验证。
- **下午 · I/O 件**
  3. 增加 `switch`（可点击保持）、`button`（点按瞬时）、`probe`（显示当前值，支持多位文本）、`7seg`、`hexdisplay`、`buspin`。
  4. 新元件的可交互行为走既有约定：单击（位移 ≤3px）= 翻转，拖动 = 移动（`CanvasEventHandler`）；`Services::cmdSimTogglePin` 复用，不要为 `switch` 单独开一套事件路径。
  5. 显示类元件的绘制遵守 GUI 规范：颜色 / 字号 / 圆角只从 `ui::` 令牌取、所有尺寸过 `FromDIP()`、自绘控件只用 `ui/UiKit.h`。
  6. 自检：元件总数断言再上调；每个新元件一条求值用例；`SelfCheck.cpp` 里 U0 的 1 位 + 4 位两组用例全过。
- **涉及文件**：`main/core/Library.cpp`、`main/core/sim/GateEval.cpp` / `.h`、`main/core/sim/SimTypes.cpp`、`main/canvas/CanvasRenderer.cpp`、`main/canvas/CanvasEventHandler.cpp`、`main/core/SelfCheck.cpp`
- **产出**：组合 + I/O 元件族，元件库从 25 扩到 40+。
- **当日验收**：新元件全部能在库面板找到、能放置、能连线、仿真有确定值且无「未知标签」提示；`--selfcheck` 全过；第 2 节六项全过。
- **依赖 / 风险**：D5、D6。风险是元件库膨胀时漏打标签 —— 加一条自检「每个 `ComponentDef` 必须有 `gate` 或 `kind`」，一次性堵住。**本日范围是可压缩项**（见第 5 节）。

---

### D8 · S3 真值表 + T2 阶段收尾

- [x] **当日完成**
- **目标**：电路 → 真值表 → CSV 闭环可用，仿真线整体封板。
- **上午 · 求值层**
  1. 在 `core/sim/` 新增真值表求值：穷举 2ⁿ 组合，**必须用 `SimEngine` 的独立副本**跑组合求值，不能污染当前图纸的运行时状态；输入总位宽上限 12（4096 行），超限明确拒绝并提示原因。
  2. 生成前校验图纸上有 `input` / `output` 端口，缺失时给出明确提示并指出该放什么（设计方案 R13）；注意引脚约定：`input` 端口 = 输出引脚（向外驱动），`output` 端口 = 输入引脚（只观察），别搞反。
  3. 多位输入按位展开，`LogicVector` 值以文本呈现；`X` / `Z` 行的显示沿用四值语义。
- **下午 · 面板与导出**
  4. 替换 `MainFrame.cpp:1124` 的 `OnSimTruthTable` 消息框；菜单项 `ID_SIM_TRUTH_TABLE`（Ctrl+U，`MainMenuBar.cpp:100`）已存在，直接接上。
  5. 新增 `panels/TruthTablePanel.h` / `.cpp`（或复用 `WavePanel` 空壳）：表格展示 + 导出 CSV + 空状态引导（`ui::DrawEmptyState`）。**新增源文件同步改三处清单**（`main.vcxproj` / `.filters` / `buildcheck/CMakeLists.txt`）。
  6. 自检：全加器（3 输入 2 输出）8 行真值表逐行正确；超 12 输入拒绝；生成前后当前图纸 `ToJson()` 不变（独立副本的回归网）。
- **下午 · 阶段验收（T2 封板）**
  7. `clock → 4 位计数器 → 七段数码管` 单步跑起来数字递增、复位归零；探针显示值正确。
  8. 全加器真值表 8 行正确、CSV 能打开；第 2 节六项全过；更新勾选与状态表。
- **涉及文件**：`main/core/sim/TruthTable.h` / `.cpp`（新建）、`main/core/sim/SimEngine.cpp` / `.h`、`main/panels/TruthTablePanel.h` / `.cpp`（新建）、`main/app/MainFrame.cpp`、`main/core/SelfCheck.cpp`、**三处源文件清单**
- **产出**：真值表引擎 + 面板 + CSV 导出 + T2 阶段验收记录。
- **当日验收**：全加器 8 行逐行对；13 个输入时明确拒绝而不是卡死；生成真值表后撤销栈没有多出记录；第 2 节六项全过。
- **依赖 / 风险**：D5~D7。风险是穷举时复用当前 `SimEngine` 把强制电平 / tick 计数改掉 —— 独立副本是硬要求，第 6 条断言专门盯这个。

---

### D9 · 演示工程 + 全链路人工验收 + 缺陷收尾

- [x] **当日完成**：示例与示例说明齐备（`examples/README.md`）；全链路 14 步人工验收通过
  （`docs/D9-全链路验收.md`）；缺陷收尾修 6 条、留 2 条已知限制；已留 1000 元件 / 2000 导线压测基线。
- **目标**：产出一条从头到尾能演示、能复现的完整链路，并清掉 D1 清单里剩下的「体验」级缺陷。
- **上午 · 演示工程**
  1. 补齐 D4 预留的 `examples/4位计数器.sfproj`：`clock → counter → 7seg / hexdisplay`，配好频率与位宽；另做一个「半加器 + 真值表」的对照示例。
  2. 每个示例写一段一页说明（放 `examples/README.md`）：打开后点哪里、预期看到什么、常见误操作怎么回退。
- **上午 · 全链路手点（按用户视角，不按模块）**
  3. 新建工程 → 放元件 → 连线 → 复制粘贴 → 对齐 → 自动编号 → 改网格 → 自动保存 → 强制结束进程 → 重启恢复 → 单步 / 自动节拍 → 生成真值表 → 导 CSV → 存盘 → 重开逐字段一致。
  4. 每一步记录耗时与卡顿点，重点看「跨模块切换」（画布 ↔ 属性面板 ↔ 库面板 ↔ 消息面板）刷新是否及时 —— 走 `Services` 的 `onSheetChanged` / `onSelectionChanged` / `onSimStateChanged`。
- **下午 · 缺陷收尾 & 小压测**
  5. 清 D1 清单里的「体验」级缺陷；「可延后」级明确写进第 7 节，不假装做完。
  6. 脚本生成 1000 元件 + 2000 导线的 `.sfproj`，手点平移 / 缩放，记录明显卡顿的档位；不要求本轮优化，只留数据（F3 属第 7 节）。
  7. 跑一遍所有示例 + 全部自检，记录最终自检项数 N。
- **涉及文件**：`examples/*.sfproj`、`examples/README.md`（新建）、`docs/M2-人工验收记录.md`（补结论）、按需回改的模块文件
- **产出**：可演示工程 2 个、全链路验收记录、性能基线数据、缺陷清单终版。
- **当日验收**：全链路 14 步无阻塞、无崩溃；示例打开即可跑；自检 217 项全过；第 2 节六项全过。
- **依赖 / 风险**：D1~D8 全通过。风险是最后一天才发现跨模块刷新不及时 —— 这类问题若属「阻塞」级，宁可砍掉第 6 项压测也要修。

---

### D10 · 回归固化 + 文档与答辩材料同步 + 交付

- [ ] **当日完成**
- **目标**：把 10 天的成果变成可交付、可复现、口径一致的一包东西。
- **上午 · 回归**
  1. 从干净工作树跑完整三件套：全量重编 0 告警、`--selfcheck` 全过、`timeout 6` 退出码 124；顺带单编一次 `SF_CUSTOM_CHROME=0` 分支，确认 Linux/macOS 外壳也能编（改过 `MainFrame.cpp` 就必须验）。
  2. 核对新增源文件是否三处清单都登记了；核对自检项数 N 与实际断言数一致。
  3. 全局搜一次 `Wire::width` / `Wire::bits` 残留（应为 0 命中）、`OnEditNotImplemented` 剩余绑定（应只剩确实未做的项）、硬编码色值与裸尺寸（GUI 规范）。
- **上午 · 文档同步**
  4. `README.md`：进度段、自检数、示例工程路径、快捷键表（新增 Ctrl+D / 对齐 / 偏好 / Ctrl+U）。
  5. `docs/SiliFlow-自研EDA-设计方案.md` 第 10 章：M2 / S2 / S3 / M6 状态按实更新；第 12 章「待确认」把本轮已拍板的条目（剪贴板、网格、tick 不进撤销栈等）改成结论。
  6. `task.md` 勾选全部完成项、更新第 0 节状态表；`.workbuddy/memory/` 追加当日日志。
- **下午 · 答辩材料**
  7. 10-29 中期答辩 PPT / 讲稿的进度叙事按新事实更新（S2/S3 落地、剪贴板与手感包完成、自检项数演进到 N）；**保持窄口径**：仍不出现 Verilog / VCD / 波形。
  8. 核对 PPT 与讲稿的数字互相一致，避免两份材料打架。
- **下午 · 交付清单**
  9. 列一页交付清单：`SiliFlow.exe`、`examples/`、验收记录、更新后的文档与材料、已知限制清单（第 7 节）。
  10. 最终 `git status` / 提交说明整理；确认 `.workbuddy/buildcheck/` 仍被 `.gitignore` 覆盖、不进交付物。
- **涉及文件**：`README.md`、`docs/SiliFlow-自研EDA-设计方案.md`、`task.md`、`docs/M2-人工验收记录.md`、`SiliFlow中期答辩报告/*`、`.workbuddy/memory/2026-12-XX.md`
- **产出**：交付包 + 口径一致的文档与答辩材料 + 已知限制清单。
- **当日验收**：按 README 从干净目录能跑通启动、自检、示例打开与仿真；所有文档数字一致；PPT 与讲稿全文扫 `Verilog|VCD|波形|录波` 无命中；第 2 节六项全过。
- **依赖 / 风险**：D9。风险是文档口径散落多处漏改 —— 用「全文搜关键字 + 数字对照表」收口，别凭记忆改。

---

## 4. 三个封板点（不是每天，是必须停一次的地方）

| 点 | 时点 | 必须交付 | 不过怎么办 |
| --- | --- | --- | --- |
| **P1 · 交互层封板** | D4 下午 | T1 全链路可跑、文档同步、自检全过 | 顺延 D5，不带病进仿真内核 |
| **P2 · 仿真层封板** | D8 下午 | S2 五步 tick + S3 真值表 + 元件库、自检全过 | 砍 D7 元件范围，保 D8 不砍 |
| **P3 · 交付封板** | D10 下午 | 三件套回归 + 文档/答辩口径一致 | 只保交付清单，砍压测与打磨 |

---

## 5. 风险与伸缩（延误时怎么砍，先说好）

| # | 风险 | 应对 |
| --- | --- | --- |
| R1 | M2 从未人工验收，交互层可能藏系统性缺陷 | D1 单独占一天；发现阻塞项，D2 顺延 |
| R2 | 剪贴板 id / 位宽 / 撤销栈三件事一起错 | D2 的三条自检 + D4 全链路手点双保险 |
| R3 | U0 总线刚落地，改求值链路容易静默退化 | 每次动 `core/sim/` 都跑 1 位 + 4 位两组用例；`Wire::width` / `Wire::bits` 全局搜 |
| R4 | 时序状态写回图纸数据，撤销变成「往回撤电平」 | D5 第 6 条逐字节断言，硬要求 |
| R5 | 真值表穷举污染当前仿真状态 | 独立副本 + 生成前后 `ToJson()` 不变断言 |
| R6 | 子电路 / Verilog 中途被要求插队，10 天全线崩 | 明确归第 7 节，另开专案；本轮不接 |
| R7 | 一次改太多，回归无法定位 | 严格按天推进，每天过第 2 节六道门槛，不并行改同一模块 |

**延误时的砍法（按顺序砍，不砍前面）**：

1. 先砍 D9 第 6 项（性能压测，只留数据即可）→ 省半天。
2. 再砍 D3 下午第 7 项（属性面板多选编辑，保留只读）→ 省半天。
3. 再砍 D7 的 `decoder` / `comparator` / `pulse` / `buspin`，只保演示链路必需的 `mux` / `addsub` / `probe` / `7seg` / `hexdisplay` → 省半天到一天。
4. **绝不砍**：D1 人工验收、D2 剪贴板、D5 五步 tick、D8 真值表、D10 回归。这五天是本轮的骨架。

---

## 6. 跟踪方式

- 每天勾掉当天的 `- [ ] **当日完成**`，并在第 0 节状态表里更新数字（自检项数、元件数、文件数）。
- 每天收尾把第 2 节六道门槛的结果记一行到 `docs/M2-人工验收记录.md`（或单独的进度表），不攒到最后。
- 不虚构日历日期，按 `D1`~`D10` 连续推进；延误就按第 5 节砍范围，不压缩验收时间。

---

## 7. 10 天之外（明确不做，别中途插队）

| 项 | 现状 | 为什么推后 |
| --- | --- | --- |
| T3 子电路（图纸即模块） | 未开始 | 需要层次展开求值 + 每实例独立 `SimState` 槽位 + 递归检测，成本 ≥ 3 天；且推翻设计方案 v3.0 第 2 章「子电路本期不做」，要显式改文档。PPT 路线图里 U3 就是它，属于下一阶段主线。 |
| M3 / M4 Verilog 导入导出、M5 VCD 波形 | 菜单占位、空目录 | 10-29 答辩按你的要求去掉了这套叙事；恢复需另开专案，并同步回改 PPT + 讲稿。`main/verilog/` 目前是空目录。 |
| S4 真值表 → 电路（综合） | 设计方案已标「本期搁置」 | 原路径是「最小化 SOP → Verilog → 复用 M4 导入」，而导入器不存在，成本要重估。 |
| T4 导出 PNG / SVG / 打印 | 未开始 | 结题若需要贴图，可临时用截图；不做正式出图。 |
| T5 打磨：暗色模式、快捷键自定义、ROM/RAM、i18n、1000 元件性能优化、查找定位 | 未开始 | 收益分化，成本不低；压测数据 D9 先留着，优化留到下一阶段。 |
| D9 遗留的两条体验级限制：七段数码管点亮段用异常值红、`Ctrl+S` 会按内部格式重写示例工程 | 已知限制 | 见 `docs/D9-全链路验收.md` 缺陷收尾；前者与 `zNi` 分支同一行代码，合并时统一改；后者留待下一轮，`examples/README.md` 已提示验证时不要按 `Ctrl+S`。 |
| `wxID_PREFERENCES` 之外仍未实现的菜单项 | — | D10 全局搜一次 `OnEditNotImplemented`，把剩余项列进已知限制清单，别让交付时藏着。 |
