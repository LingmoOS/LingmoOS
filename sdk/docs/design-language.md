# 流光设计语言（Aurora Design Language）

制定日期：2026-11-29  
适用范围：`lingmo-sdk` 的全部控件与令牌；`lingmo-compositor` 的 Shell 界面（任务栏、控制中心、启动器、状态栏、OSD）；所有使用 SDK 的应用。  
状态：v0。本文按**既有实现**提取，凡与代码不符者以代码为准，并应修订本文。

“必须”表示一致性要求，违反即视为缺陷；“应”表示默认设计方向，偏离需在提交说明中写明理由；“可以”表示可选能力。  
视觉风格档位沿用 `Theme::controlStyle`：`0` 为 **Aurora Classic**（实色控件），`1` 为 **Aurora Glass**（玻璃控件）。

## 一句话原则

> 界面是一层有质量的薄玻璃，光在它上面流动。

三条规则都从这一句推出，不为“像苹果”或“像 Material”而单独存在：

| 状态 | 规则 | 物理依据 |
| --- | --- | --- |
| 静止 | 光停在**边缘**。靠玻璃的斜面折射与一圈描边体现，面板本体不加镜面高光 | 镜面高光铺在整块面板上会读成塑料，见 `render/glass.h:48` 的注释判断 |
| 交互 | 光从**触点**向外扩散：触点处一枚脉冲随即变淡，按压的分量由平铺状态层承担 | 浅色玻璃只能靠压暗表达涟漪，而铺满整块的暗块必定在某处收边，那道收边就是污渍 |
| 转场 | 光**有质量**。空间位置走临界阻尼弹簧，只有颜色与透明度走定时曲线 | 有质量的东西不会匀速启停 |

## 1. 令牌层

规范只允许在令牌层表达风格差异。控件绘制代码中出现风格分支即为待偿技术债（现状见第 4 节）。

### 1.1 颜色

已有 `ColorId` 77 项语义色（`src/ui/color_id.h`），由 `ColorProvider` 按主题求值，应用可注册自己的 mixer 配方。新增颜色必须先进 `ColorId`，不得在控件里写字面量。

本设计语言新增以下令牌（v0 未落地，标记为新增）：

| 令牌 | 用途 | 取值 |
| --- | --- | --- |
| `ColorId::StateLayerHover` | 悬停叠加 | `highlight` @ 8% |
| `ColorId::StateLayerPressed` | 按压叠加 | `highlight` @ 12% |
| `ColorId::RippleBody` | 涟漪本体 | Glass 层：浅色压暗 7%、深色提亮 10%，随扩散衰减为 `(1-p)^1.5`；Classic 层 `highlight` @ 16% |
| `ColorId::RippleWavefront` | 涟漪前沿弧 | 白色 @ 55%（浅色）/ 40%（深色） |
| `ColorId::SpecularRim` | 玻璃边缘描边 | 见下表随交互变化 |

玻璃边缘描边已按交互状态变化，属既有行为，应固化为令牌（现值来自 `src/ui/button.cpp:97`）：

| 状态 | 描边不透明度 |
| --- | --- |
| 静止 | 0.24 |
| 悬停 | 0.32 → 0.44（随悬停进度插值） |
| 按压 | 0.18（压下去，光被推出边缘） |
| 禁用 | 0.10 |

### 1.2 动效

`ui::Animation` 提供 7 条曲线与 `loops`/`alternating`；合成器另有 `LauncherTween`（曲线函数指针 + 区间）与 `LauncherSpring`（临界阻尼）。以下数值为现值，应收进 `ui/motion.h` 的 `ui::Motion` 命名空间，控件不得自造时长。

| 令牌 | 时长 | 曲线 | 现值出处 | 用途 |
| --- | --- | --- | --- | --- |
| `Motion::hover` | 110ms | OutCubic | `button.cpp:176`、`header_button.cpp:152` | 悬停状态层 |
| `Motion::pressIn` | 90ms | OutQuad | **新增** | 按下反馈，须快于悬停，手指不可等待 |
| `Motion::ripple` | 220ms | OutCubic | `button.cpp:199` | 涟漪扩散 |
| `Motion::rippleFade` | 150ms | OutCubic | `button.cpp:223` | 涟漪淡出，与扩散串行 |
| `Motion::wavefront` | 220ms | OutCubic | **新增** | 前沿弧，与扩散同速，半径取 65% |
| `Motion::toggleSlide` | 250ms | OutSine | `switch.cpp:43` | 开关滑块位移 |
| `Motion::toggleColour` | 125ms | InOutCubic | `switch.cpp:50` | 开关轨道变色，与位移并行 |
| `Motion::fade` | 250ms | Linear | `scroll_bar.cpp:22` | 滚动条淡入淡出 |
| `Motion::toast` | 400ms | InOutQuad | `toast.cpp:24` | 轻提示进出 |
| `Motion::indeterminate` | 1000ms | InOutCubic，`Infinite` + `alternating` | `progress_bar.cpp:43-47` | 不确定进度 |
| `Motion::spin` | 1000ms | Linear，`Infinite` | `progress_bar.cpp:126-129` | 忙碌指示旋转，可调 |

曲线选择规则：

1. 状态叠加与淡入淡出必须用 `OutCubic` 或其更快变体；不得用 `InOutCubic` 做瞬时反馈，中段减速会让点击迟滞。
2. 需要“两端都慢”的位移（面板进出、展开收起）用 `InOutCubic`。
3. 持续循环（进度、旋转）用 `Linear` 或 `InOutQuad`，不得用带回弹的曲线。
4. 位置、尺寸这类有惯性的量应优先用 `LauncherSpring`；同时长的 tween 只用于标量淡变。

### 1.3 材质

玻璃参数由合成器的 `render::GlassParams`（`src/render/glass.h:19`）驱动，SDK 通过 `Window::setBackgroundBlur(rect, radius)` 请求。已存在两份具名档位，本设计语言将其承认并扩充：

| 档位 | 定义处 | 用途 |
| --- | --- | --- |
| `fishuiGlass()` | `src/shell/shell_data.cpp:40` | 应用窗口的侧栏/标题栏材质。`bevel 14`、`depth 16`、`ior 1.7`、`profile 2.5`、`displacement 36`、`chroma 0.05`、`blurSigma 1.2`、`tintAlpha 0.12` |
| `popupGlass(r,g,b,a)` | `:66` | 菜单与下拉。在上一档基础上提高柔化（`blurSigma 6`）、降低位移（`20`）与色散（`0.03`），提高饱和度（`1.2`） |
| `panelGlass()` | `src/shell/controlcenter/panel_style.cpp:44` | Shell 面板（控制中心、任务栏）。按深浅色取不同 tint |

必须遵守：

1. 面板本体**不得**开启 `specularIntensity`；光感只能来自斜面折射（`bevel`/`depth`/`profile`）与描边。
2. `chroma` 不得高于 0.06。边缘色散是提示“这是玻璃”的线索，超过即变成彩虹描边。
3. 模糊半径与折射位移是两个量：`blurSigma` 决定背后有多糊，`displacement` 决定边缘弯折多强。加模糊不会加强玻璃感，只会让内容更难读。
4. 面板内文字若直接压在玻璃上，其对比度必须按第 6 节验证；不足时加 `tintAlpha`，不得改文字颜色。

### 1.4 形状与间距

沿用 `Theme`（`src/ui/theme.h`），不得在控件里写字面量：

| 类别 | 档位 |
| --- | --- |
| 圆角 | `smallRadius 8` / `mediumRadius 10` / `bigRadius 12` / `hugeRadius 14` / `windowRadius 14` |
| 间距 | `smallSpacing 6` / `mediumSpacing 9` / `largeSpacing 12` |

玻璃面板的圆角必须与合成器绘制的模糊形状一致（`setBackgroundBlurShape`），否则边缘会出现一圈未模糊的直角。

## 2. 组件状态矩阵

每个可交互控件必须实现下列五态；玻璃层与实心层的表达不同，但**结构必须一致**。

| 状态 | Classic 层 | Glass 层 |
| --- | --- | --- |
| 静止 | `ButtonBackground` 实色 + 1px `ButtonBorder` | 提亮背影（浅色主题白色 62%）+ 暗轮廓 + 上亮下暗的边 |
| 悬停 | `highlight` @ 8% 叠加 | 填充升至 74%，上边光升至 0.54 |
| 按压 | `highlight` @ 12% 叠加 + 涟漪 | 填充降至 50%，再叠 20/255 状态层 + 涟漪 |
| 聚焦 | `ButtonFocusRing` 2px，外扩 `kFocusInset` | 同左（聚焦环不参与折射，必须清晰） |
| 禁用 | 本体 alpha × 0.38，描边同比例减弱 | 描边 0.10，本体 alpha × 0.28 |

矩阵的适用范围：`Button`、`HeaderButton`、`RoundImageButton`、`CheckBox`/`RadioButton`、`Switch`、`Slider`、`SegmentedControl`、`ToggleControl`、`Sidebar` 条目、`ListView` 行、`MenuItem`。新增控件必须给出本表的一行，缺行即视为未完成。

## 3. 玻璃层与实心层

1. 同一窗口内不得出现两层玻璃叠置（玻璃面板上再放玻璃控件）。玻璃上的控件必须使用实心或纯文字表达。
2. 玻璃面板**必须**有不透明兜底。合成器不可用模糊时（如高效模式禁用壁纸模糊、软件渲染回退），面板回退为主题实色，不得留下透明洞。
3. 玻璃面板的动画必须走“透明度 + 变换”通道，不得靠逐帧重绘模拟（见第 5 节）。
4. **阴影只能画在表面之外**：用 `Painter::drawOuterShadow()`，不得用 `drawShadow()` 垫在带透明度的填充下面。`drawShadow` 是整块模糊实心矩形，会连内部一起涂黑；不透明填充能盖住它，而玻璃填充会把那层黑透出来，表面因此读成灰色而不是玻璃。判据很简单：表面 alpha < 255 就必须用 `drawOuterShadow`。
5. **玻璃抬升、凹槽下沉**：可点的表面（按钮、下拉触发器、分段选中片）用比背景**更亮**的填充；只承接内容的凹槽（搜索框、分段轨道、进度条轨道）才允许比背景更暗，且差值不超过 10 级灰度。
6. **凹槽的光自上而下**：凡是“某物在里面移动”的轨道（`Switch`、`Slider`、`ProgressBar`），内缘必须是**顶暗底亮**的纵向渐变，叠在填充之上而不是之下——被强调色盖住的那一段同样是轨道，不能是另一件浮在上面的东西。判据：轨道上下边缘的灰度差应在 8–25 级之间；为 0 就是贴纸。
7. **强调色表面同样有光**：选中态的复选框、单选环、开关轨道不是纯色块，必须带上与轨道同一套渐变（黑 10 / 白 26）。纯色强调面在浅色页面上读作贴纸。
8. **边是全周的，光是有方向的**：玻璃表面的描边必须用 `Painter::strokeLitRim()` —— 顶亮底暗，先描一道暗轮廓压住外缘；凹槽则反过来，顶暗底亮。单色全周描边不论多白，都读作边框而不是受光的边。同理，**整块面板不得叠一条“顶部白横带”**当镜面高光（旧 `Slider::paint` 的做法）：横带的直边会与圆角或填充边缘交出一条台阶，正确做法是第 6、7 条的纵向渐变。
9. **按压不能用色块收边**：浅色玻璃面只能靠压暗表达涟漪，而“铺满整块”的暗盘必然在某处收边——那道直边就是污渍。按压的分量交给平铺状态层（浅色黑 14/255，深色降低白色不透明度），触点处只留一枚随扩散变淡的脉冲（浅色半径 = 1.2×高、压暗 7%；深色提亮 10%）。脉冲永远不铺满整块，因此没有边。
10. **字段与轨道同属凹槽**：`TextField`、`SearchField` 的框与进度条轨道一样向下受光——顶暗底亮、外缘暗轮廓，且**不得**在未聚焦时投外阴影（投影等于宣称它浮在页面上）。聚焦时才用外阴影与强调色环，作为“正在输入”的强提示。

## 4. 三条不得

1. **不得**用不透明色块做涟漪或状态层。任何大于 20% 的不透明度叠加都会在玻璃上读成污渍。
2. **不得**在面板本体加镜面高光。光属于边缘与交互波前，不属于面板表面。
3. **不得**让风格差异进入 `paint()` 分支。风格差异只能出现在令牌取值上。

第 3 条是现状的技术债：`Theme::controlStyle` 目前在 **25 处**绘制代码里被直接判断，分布在 17 个文件——`sidebar.cpp`、`check_box.cpp` 各 3 处，`window_tab_bar.cpp`、`switch.cpp`、`round_image_button.cpp`、`progress_bar.cpp` 各 2 处，其余 11 个文件各 1 处（`toolkit_colors.cpp`、`text_field.cpp`、`slider.cpp`、`segmented_control.cpp`、`search_field.cpp`、`scroll_bar.cpp`、`menu.cpp`、`header_button.cpp`、`dialog_window.cpp`、`combo_box.cpp`、`button.cpp`）。两套风格尚可维护，第三套必然发散；新代码不得再增加此类分支，存量应逐步下沉到 `ColorId` 与材质档位。

## 5. 性能约束

1. 涟漪必须是**子视图 + 独立图层**（`View::setLayered(true)`），只改 `opacity` 与 `transform`。`setLayered` 的意义在于图层纹理保留、不触发重绘（`src/ui/view.h:140-143`、`needsLayer()` :295）；若涟漪每帧 `requestPaint()`，一个带图标的按钮就会每帧重绘整块面板。
2. 前沿弧与前缀填充必须在同一图层内，否则两者相位会因重绘时机不同而错开。
3. 悬停插值只能改一个标量并触发一次重绘，不得在 `onUpdate` 里改布局。
4. 逐帧动画必须有明确的停止条件：视图不可见、窗口失焦、动画结束。`BusyIndicator` 的“不可见即 `stop()`、下次 `paint()` 再启动”是可复用的范式（`progress_bar.cpp:130` 起）。

## 6. 验收要求

### 自动检查

1. 控件状态页：`lingmo-sdk/examples/states` 必须在同一页呈现被动画驱动的控件在空闲 / 悬停 / 按压 / 聚焦 / 禁用五态与两档风格下的样子，并能 `--capture=<dir>` 无头出图（见该目录的 README）。缺状态页的控件不得标记为完成；`examples/gallery` 仍负责整页版式与像素回归。
2. 令牌越界：源码中不得出现 `Color{` 字面量形式的主题色，也不得出现 `std::chrono::milliseconds(数字)` 形式的动画时长（`ui/motion.h` 与测试除外）。此项应做成 CI 脚本。
3. 回归：改动令牌后，图鉴基准图必须人工对照一遍再更新，不得直接覆盖。

### 视觉检查

同一控件必须在三种背景下各看一次：深色壁纸、浅色壁纸、纯色桌面。波前高光在模糊表面上是对比最脆弱的一环，只在一个背景下调参必然在另一个背景下失败。

### 分层结论

编译通过、测试通过均不构成视觉验收。截图对照与真实会话中的实际渲染须分别记录，不得互相代替。

## 7. 落地顺序

| 阶段 | 内容 | 完成判据 |
| --- | --- | --- |
| 1 | `ui/motion.h`：把 1.2 节的数值收成常量，控件改为引用 | 源码中不再有裸时长字面量 |
| 2 | `examples/gallery`：全控件全状态图鉴 + 抓图 | 三种背景下各出一套基准图 |
| 3 | 涟漪子视图化，加入前沿弧与 `RippleWavefront` | 涟漪期间按钮重绘次数为 0 |
| 4 | 把 23 处 `controlStyle` 分支逐步下沉到令牌 | 分支数单调下降 |
| 5 | `lightAngle` 由指针驱动，静止 2s 回正 50° | 三种背景下无灰边 |

## 未决事项

1. 前沿弧是否只在 Glass 层出现。Classic 层若也加，会与实色按压叠加产生双重高光。
2. `lightAngle` 跟随指针需要每帧更新玻璃参数，与第 5 节的“不重绘”目标冲突，须先测量 `setBackgroundBlur` 的参数更新成本。
3. 列表行与菜单项是否使用涟漪。Material 在长列表上不启用涟漪，此处尚未定论。
4. ~~浅色玻璃上的涟漪是“暗盘”，扩散结束时盘边留有直边~~：已改为“平铺按压状态层 + 触点脉冲”（第 3.9 条），盘边不复存在。仍待做的是真正的**前沿弧**：在浅色面上它只能是一道暗弧，需要径向渐变或按弧加权的描边，`Painter` 目前只有线性渐变；做出来之前，脉冲只承担“这里被按到了”，不承担方向。
5. 是否引入统一的“海拔”概念（同一窗口内多层玻璃的层序）。当前禁止玻璃叠玻璃，尚无此需求。
