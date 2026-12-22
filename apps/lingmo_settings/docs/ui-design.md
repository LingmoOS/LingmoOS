# 设置 UI：macOS 参考设计（2026-12-23）

参考用户提供的设计截图，使用 Lingmo SDK 原生控件、系统主题色和真实系统数据，不引入平台专属的占位功能、虚构账号或重复条目。

## 窗口与侧栏

- 窗口保留左侧玻璃导航、右侧实色内容。浅色主题采用白色内容画布与浅灰分组卡片；深色主题使用主题背景层次。保留 `Window::setBackgroundGlass`、模糊、活动/非活动状态与无玻璃降级。
- 侧栏宽 246px，行高 40px，条目文字约 13px；搜索框保持 34px 高的胶囊形。顶部大标题约 21pt，位于 y≈16，搜索框 y≈60。
- 标题与搜索框下方是可滚动的侧栏列表，当前登录用户身份区作为该列表的第一行（初始位于 y≈106、高 56px，与条目同宽 x=12、宽 222px）随列表一起滚动，不再固定在侧栏标题下方：主行显示系统账户的真实用户名（`getpwuid(getuid())`，缺失时回退到 `USER` 环境变量），副行显示 `/etc/os-release` 中的真实系统产品名，不依赖仅 About 页编译的 `aboutinfo.cpp`；点击该区域进入“用户”页面并显示当前选中态。头像与用户页共用 `UserAvatar` 组件：从 AccountsService 读取当前登录账户的真实头像，无头像或尚未加载时显示用户名首字母大写的圆形占位，账户变化时同步刷新；选中时首字母在强调色背景上使用高亮文字，不使用虚构账户照片。
- “系统”分类下不再重复列出“用户”条目：`PageInfo::listedInSidebar` 为 false 的用户页不参与侧栏列表绘制，但仍是可用的根页面；搜索仍能匹配并打开用户页，导航历史也会保留它。
- 分类标题保留，但移除分类面板底色、阴影与行内缩进，使条目与搜索胶囊左右对齐（x=12、宽 222px），图标与标题左边缘对齐（x=20）。
- 侧栏图标块统一使用各页面注册的 `PageInfo::iconColor` 分页着色；当前条目继续保留 `SidebarItemCurrent` 强调色选中背景。统一侧栏模型、稳定 ID、分类、搜索、键盘/焦点/选择/历史行为不变。
- 页面标题栏高 56px；标题、后退/前进按钮组与窗口控制按钮在标题栏内垂直居中，不再依赖侧栏大标题的基线。

## 关于页

- 顶部居中 Hero：当前真实壁纸缩略图（圆角、细边框与轻阴影，无壁纸时由后端返回占位），下方为真实计算机型号标题（型号为空时回退为“计算机”），并保留真实系统产品名与 Linux 内核版本副标题行。Hero 不再响应点击或键盘切换，而是自动循环播放：先在单壁纸视图停留，随后用 Lingmo SDK `Animation` 的非线性缓动 `Easing::InOutCubic` 把壁纸右移缩小并淡入原始“Lingmo OS 标识 + 分隔线 + 壁纸”卡片视图；位移与缩放约 1150ms、卡片背景/Logo/分隔线淡入约 850ms，使这一过渡更慢、更细腻且无生硬线性速度；在标识+壁纸视图停留后，将标识、分隔线、卡片背景与壁纸组成的整块一起淡出，随后把壁纸重置到居中位置并单独淡入单壁纸视图，停留后再次循环；标题与副标题保持不变。原有点击/键盘切换与反向弹簧滑回代码按需求以注释保留。
- `Device` 分组只保留 `PC Name` 一行（含真实重命名对话框）；`System Type` 移至下方软件信息网格，仍显示真实架构。
- `System Information` 分组保留三张摘要卡片：左侧显示真实系统名称（`/etc/os-release` 的 `NAME`）与版本号（`VERSION_ID`，回退 `VERSION`），使用 Lingmo 标记 `images/logo-notext.svg`；中间显示 Aurora Version，使用 Aurora 图标 `images/aurora.png`；右侧显示 Debian Version，使用 Debian 图标 `images/debian.svg`；缺失时显示“未知”，三张卡片各自使用 32px 产品图标而非分色图标块。
- `Hardware Information` 分组使用真实数据渲染硬件与软件信息网格：硬件行包含 CPU、RAM、Disk；分隔线下方为 System Type 与 Kernel Build（内核版本已放在 Hero 副标题中，Debian 与 Aurora 版本已放在上方摘要卡片）。信息单元使用无背景的单色 20px 图标、键名与次级值文本，窄宽度自动换行。
- 计算机型号只出现在 Hero，内核版本只在 Hero 副标题；硬件与软件网格展示 CPU、RAM、Disk、System Type 与 Kernel Build；Debian 与 Aurora 版本在摘要卡片展示；Session、Uptime 与 Firmware 保留在系统详情对话框中。
- 保留 `More system information` 链接及其系统详情对话框，以及全宽 `Copy System Information` 按钮、复制反馈与 `about:copy-info`/`about:more-info` 等既有测试名称。
- 页面只显示真实数据与已有真实功能，不复制截图中的重复侧栏项、品牌名、重复卡片、虚构账户或中文界面英文占位。

## 用户页

- 顶部“当前用户”资料卡：使用 72px `UserAvatar`（点击可更换头像），显示真实姓名（回退用户名）、`@用户名`、`Logged in` 徽章以及真实账户类型与邮箱；无头像时使用与侧栏一致的首字母圆形占位。
- 当前用户快捷操作卡：`Change picture…`、`Change password…`、`Account details` 三行分别连接真实头像文件选择器、修改密码对话框与账户详情对话框。
- “所有账户”分组：保留真实账户列表（当前登录账户排第一，含头像、用户名、真实姓名、已登录状态与详情按钮），下方为 `Add user` 按钮与账户说明；头像组件 `UserAvatar` 同时供用户页和侧栏身份行使用，显示内容保持一致。

## 软件更新页

- 顶部更新 Hero 卡片保留 `update:header`：左侧为随状态着色的柔和光晕徽标（蓝=检查/可用/更新中，绿=已是最新/需要重启，红=失败，灰=服务不可用），中间为更醒目的状态标题、真实检查时间副标题与真实元数据胶囊（版本、必需更新、待更新软件包数量），下方按需显示不确定或确定进度条与百分比；右侧为主操作按钮与下方水平居中的“重新检查”链接 `update:recheck`，保持原有检查/更新/重启请求、错误重试及 `update:status`/`update:action` 测试契约。
- `update:infocard` 信息卡显示真实更新详情：标题与状态着色图标、数量胶囊，版本/构建版本/发布日期三列事实，真实待更新软件包列表（最多显示前 12 个并标注剩余数量），“查看发行说明”链接直接打开服务返回的 `releaseNotes`，以及保留可点击链接的更新日志或错误日志。
- “Update overview” 概览分组使用三张摘要卡片展示真实服务属性：发布渠道（稳定版/测试版/每日构建版及简短说明）、自动检查（关闭/每 N 小时/每天 HH:MM/每 N 分钟及后台运行说明）与待更新软件包数量（无则显示“无”）；服务不可用时均显示破折号，不伪造数据。
- “More options” 分组保留 `update:options` 与 `update:advanced`，在“高级设置”行右侧显示当前发布渠道；进入高级设置仍可操作真实渠道、自动检查、频率与检查时间。所有更新状态、动作与进度阶段行为保持不变，仅使用现有 `org.lingmo.Services.Update` 数据。

## 其他页面与共享控件

- 页面标题区域高 56px；分组卡片圆角 18px，常规行高 48px。分组标题与卡片文字保持同一左边缘。
- 可视化选项置于行右侧；窄窗口自动换到标签下方。预览是 SDK 绘制或项目已有 SVG，随缩放保持清晰。
- 外观页顶部模式卡片 `appearance:modes` 使用带当前强调色柔和渐洗的圆角卡片，内部为自适应的三列实时预览选择 `appearance:mode-auto`、`appearance:mode-light`、`appearance:mode-dark`：分别绘制自动（明暗分屏）、浅色与深色迷你桌面，场景包含壁纸、菜单栏、小组件、窗口和程序坞，并随当前强调色、小组件颜色风格与控件风格同步重绘；选中项显示强调色描边、右上角勾选徽标与强调色标签，支持悬停、按下、键盘焦点环与空格/回车激活，并提供无障碍名称。模式选择仍通过真实 `Appearance` 服务调用 `setDarkModeSchedule(Never/SunsetToSunrise)` 与 `setDarkMode`。
- “主题”分组 `appearance:theme`：`appearance:accent` 强调色卡片左侧为“强调色”标题与说明，右侧为七种已有强调色圆形色块 `appearance:accent-0`…`appearance:accent-6`，具有本地化颜色名称、工具提示与无障碍名称，选中、悬停和焦点态以同心圆环显示；窄窗口自动换到说明下方，点击仍调用 `Appearance::setAccentColor(int)`。小组件颜色风格卡片保留自动/单色/全彩 `ImageSelectionItem`（`appearance:widget-style-0`…`appearance:widget-style-2`）及真实 `filemanager` 配置与 `RefreshWidgets` D-Bus 调用，预览继续由 Cover 等比放大并由选择控件按与边框同心的圆角剪裁。
- “控件风格”分组 `appearance:control` 的卡片行标题为“Window style”，与分组标题区分；经典与液态玻璃预览改为随当前主题、强调色实时绘制的 `ControlStylePreview`，保留 `appearance:control-style-0` / `appearance:control-style-1` 的 `ImageSelectionItem` 契约，点击仍写入 `services` 配置 `Appearance/ControlStyle` 并通知 `org.lingmo.Services.Appearance` 的 `setControlStyle`。下方脚注说明液态玻璃材质与即时生效特性。
- “桌面界面” `appearance:surfaces` 与“文字与图标” `appearance:text-icons` 分组使用带分色 `RowIcon` 图标的真实 `NavigationItem`：`appearance:menu-bar` 进入菜单栏页，`appearance:desktop-dock` 进入桌面与程序坞页，`appearance:fonts`、`appearance:icontheme`、`appearance:cursortheme` 分别进入字体、图标主题与光标样式页；不添加无后端的虚构开关。
- 桌面与程序坞页、菜单栏页及桌面小组件页保持既有真实后端和控件；每个选项必须连接实际后端，没有后端的系统功能不显示伪开关。
- 独立 `StandardButton` 在明暗主题使用与卡片一致的表面颜色，并在 100% 与 150% 缩放下保持清晰。

## 验证与限制

- 使用临时无头构建目录编译并运行 `ctest`；更新侧栏几何、分页图标颜色、用户身份区随列表滚动及共享真实头像/首字母占位、无侧栏重复条目及搜索/历史、用户页当前用户资料卡/快捷操作/所有账户分组、关于页单 PC Name 行、三张摘要卡片及 Lingmo/Aurora/Debian 产品图标、无背景单色网格图标与架构行、Hero 副标题、Hero 自动循环进入标识+壁纸视图、整块淡出后单壁纸淡入、点击不再切换、软件更新页 Hero/概览/信息卡真实数据与各状态（不可用、空闲、已是最新、可用/系统升级、下载/安装进度、重启、失败）、原有更新动作与中文翻译测试。
- 生成浅色/深色、100%/150% 以及中文界面的关于页、软件更新页、外观页、Wi-Fi 页、声音页截图并检查侧栏、标题栏、Hero、卡片、外观页模式/强调色/小组件/控件风格预览与信息网格。外观页测试覆盖窄/宽窗口下模式网格与强调色行的自适应布局、控件风格与小组件风格写入真实配置并更新选中态、真实页面跳转，以及通过模拟 `org.lingmo.Services.Appearance` 服务验证模式与强调色的真实 D-Bus 调用和界面状态同步。无头环境没有真实壁纸与合成器，外观页迷你桌面为实时绘制预览。
- 真实桌面合成模糊/玻璃、Wayland 会话、实际硬件与整机 ISO 仍需在真实会话中验收；组件版本与变更记录同步更新到 `debian/changelog` 和根 `CHANGELOGS/unreleased.md`。
