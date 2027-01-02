# WispWall

从 [GitHub Releases](https://github.com/dongxuelian2/WispWall/releases/latest) 下载 Windows x64 压缩包，完整解压后运行 **WispWall.exe**。在线壁纸和网页壁纸需要 Microsoft Edge WebView2 运行时。

Windows 10 / 11 原生壁纸引擎。双击 **WispWall.exe** 打开壁纸库，选择显示器。单击卡片查看大图和参数，双击或点击「应用壁纸」切换。应用成功后按钮变为绿色「✓ 已应用」，再点一次即可取消所选屏幕上的壁纸。窗口会保持打开。关闭窗口会释放缩略图和库数据，动态壁纸继续播放。单击托盘图标重新打开壁纸库。

静态图片会更改 Windows 背景。取消时会尝试恢复该屏幕首次换图前的背景。若原图不可用、没有恢复记录或桌面已被其他程序更改，程序会保留现状。在没有动态壁纸且未启用每日随机时，关闭库窗口会退出程序。动态壁纸挂在图标下方，退出后露出原来的背景。右键托盘图标可暂停、继续或退出。

## 管理与启动

- 「设置 → 自动检查更新」默认开启。程序启动后在后台检查 GitHub 正式版，成功后 24 小时内不重复自动检查，连接失败一小时后重试。关闭开关后仍可手动检查。发现新版时，设置标签出现绿点，托盘菜单也会标出新版本。
- 点击「立即更新」并确认后，程序下载并校验 Windows x64 便携包，替换主程序并重启。保留壁纸库、下载文件、各屏幕的动态壁纸、播放设置和暂停状态，视频从头播放。安装需要程序目录可写和系统自带的 `tar.exe`。旧版首次升级到 v0.3.0 需手动下载。
- 拖动窗口边缘或四角调整长宽，双击标题栏最大化或还原。窗口默认记住上次大小和最大化状态。在「设置」中可关闭记忆，或点击「默认大小」重置。
- 「每日随机」默认关闭。开启时使用顶部选择的显示器，从下一个本地零点开始每天切换一次。休眠、锁屏、暂停或退出期间错过的切换会在恢复或下次启动时补一次。每日随机不会同时开启登录自启动。
- 设置页和托盘都可以随机换一张，开启自动轮换前也能使用。随机只选仍在库中、位于程序旁的 `wallpapers` 或「图片」下 `WispWall` 目录中的图片、动图和视频。跳过当前壁纸、内置场景和失效文件，没有其他可用项时保持原样。上一张壁纸仍可用时，可以在本次会话中恢复。多屏原来使用不同壁纸时，不提供批量恢复。
- 「使用电池时暂停」默认关闭。接通电源会解除电池暂停，手动暂停、遮挡与锁屏仍然生效。
- 点击「添加壁纸」或按 Ctrl+O 可多选，也可以拖入文件或已解压的壁纸包目录。库只记录本机文件路径，不复制或删除源文件。移动源文件后请重新添加。视频可在同一目录放置同名封面，例如 `夏夜.mp4.jpg`。没有封面时会尝试读取系统缩略图。
- 按 Ctrl+F 搜索名称或类型。选择「自定义顺序」并清除搜索后，拖动卡片时其他卡片会实时让位，松手放到标记的位置。用滚轮或拖动滚动条即可连续浏览，右侧预览保持不变。拖动卡片时可以滚动滚轮，或在上、下边缘停留让列表自动滚动。按 Esc、右键或拖出卡片区松手可取消。方向键移动选择，Ctrl+方向键移动壁纸，回车应用。按名称或类型排序时保留原来的自定义顺序。
- 「移出库」或 Delete 会将所选壁纸移出库，并停止在所有显示器上播放该动态壁纸，原文件和 Windows 静态背景保留。窗口关闭前可按 Ctrl+Z 撤销最近一次移除。「恢复内置」可补回隐藏的内置壁纸。库最多保存 512 项，位置为 `%LOCALAPPDATA%\WispWall\library.v1`。
- 「开机自启动」默认关闭。在「设置」页开启后，仅为当前 Windows 用户注册登录启动。登录后后台恢复上次应用的动态壁纸、对应显示器和播放参数，不弹出库窗口。缺失的文件和显示器会跳过。关闭开关会移除本程序的启动项和恢复记录。更改后可在开关旁撤销。托盘菜单中的「设置」可直达这一页。
- Ctrl+1、Ctrl+2、Ctrl+3 可在本地、在线和设置之间切换。点击「调整参数」可修改所选壁纸的帧率、渲染比例、鼠标响应和音频选项，应用后生效。多屏同步暂停开关立即生效。
- 应用会遵循 Windows 的动画效果设置。拖动排序时跟随指针，卡片平滑让位，松手吸附或取消回弹。结束后释放临时绘制层并停止计时。

## 在线壁纸

「在线壁纸」将各站的壁纸混排在同一窗口。用「全部 / 动态 / 静态」和题材筛选，或输入「伊蕾娜」「星空」等关键词跨站搜索。向下滚动接近底部时会自动加载下一批，向上滚动可回看。只渲染视口附近的卡片，最多同时发出三个列表请求，预留一个请求位置给预览详情。

- 动态壁纸来自 [MotionBGs](https://motionbgs.com/)、[DesktopHut](https://www.desktophut.com/)、[Wallpaper Waves](https://wallpaperwaves.com/) 和 [LiveWallpapers4Free](https://livewallpapers4free.com/)。
- 静态壁纸来自 [Wallhaven](https://wallhaven.cc/)、[Wallpapers.com](https://wallpapers.com/)、[AniBG](https://anibg.com/)、[Safebooru](https://safebooru.org/) 和 [Konachan.net](https://konachan.net/)。[NASA 影像库](https://images.nasa.gov/) 在推荐、太空和相关搜索中提供天文摄影。
- Wallhaven 仅查询安全分级，Safebooru 仅查询通用分级，Konachan.net 仅查询安全分级的无人物背景。第三方站点的标签和分级可能不完整。[Wallpapers.com 接口](https://wallpapers.com/api) 每个关键词只返回一批，详情页可打开图片来源和作品原页。

[Wallpaper Engine Space](https://www.wallpaperengine.space/) 的[窗边伊蕾娜](https://www.wallpaperengine.space/zh-cn/wallpaper/elaina-window-day-night-wandering-witch) 以及本次会话中打开且识别到的公开预览视频也会混入列表。搜索框接受站点作品链接或公开 MP4 链接，详情中的「查看原站」可在窗口内浏览。标有「预览版」的 MP4 按站点提供的预览规格保存。Steam 创意工坊的交互工程需另行获取。程序不批量索引该站目录。请遵守作者及站点的使用条款。

搜索支持「FGO」和「命运冠位指定」。浏览首批结果时切换媒体类型会复用已加载或正在加载的同一批结果。点击刷新可重新查询。连接暂时中断时，程序会沿用系统代理设置，对失败的列表或详情请求重新连接一次。单个站点不可用时，仍会显示其他站点的结果。将鼠标悬停在结果数量或空白页的状态文字上可查看错误详情。

点卡片可预览，悬停或键盘聚焦时可直接下载并应用。视频预览默认静音，一次只播放一张。切换标签会暂停预览并保留浏览进度。在线列表空闲隐藏 30 秒后释放 WebView2，返回时恢复列表。切换到本地页不会打断混排列表中的下载，关闭整个壁纸库会取消未完成的下载。

文件保存在程序旁的 `wallpapers`，不可写时尝试「图片」下的 `WispWall`。单个文件上限 1 GiB。相同下载优先复用本地文件。MotionBGs 优先使用站点提供的 4K 桌面版。第三方站点可能调整页面、限制访问或下架作品。

## 内置场景

| 名称 | 选择器 | 交互 |
| --- | --- | --- |
| 双摆 | `:pendulum` | 单击空白处冻结或继续，拖动摆球后松手可抛出。冻结、拖住不动或自然停稳后消除残影，鼠标仍能点亮网格。点时钟展开读数，拖动时钟可移动面板 |
| 元素周期表 | `:elements` | 悬停放大并查看中英文名和原子量。单击展开装饰轨道，再次单击收起。悬停顶部分组联动高亮，单击固定或取消。拖动表格可临时调整位置。静止时不设帧定时器 |
| 数字雨 | `:matrix` | 两层下落的发光字符随鼠标改变颜色和位置 |
| 霓虹落日 | `:sunset` | 地平线、远山与移动网格随鼠标产生视差 |
| 湍流 | `:turbulence` | 初始静止。划过桌面空白处即可搅动彩墨，单击可增加扰动。停手后涡旋继续扩散，约 9 秒后休眠 |
| 星屑 | `:starlight` | 鼠标拨开 3,072 个粒子。GPU 一次实例化绘制插画和粒子 |
| 极光 | `:aurora` | 不同深度的山脊、月亮和极光随鼠标产生视差 |

场景默认按 **60 帧和 100% 分辨率** 渲染，鼠标移动采样上限 120 Hz。程序不会根据负载自动降低分辨率。双摆使用每秒 180 步的四阶 Runge–Kutta 积分，物理步长不随渲染帧率变化。Direct2D 在全分辨率的缓存上逐帧叠加辉光和速度变色拖尾，每帧衰减 7%。时钟面板单独绘制。冻结后无操作时只在秒数变化时更新。

湍流使用 Direct3D 11，在独立的速度网格上计算平流、涡量和压力投影，按输出分辨率输运彩墨。静止时不设帧定时器，涡旋消散后释放模拟纹理。原生着色器可选系统播放音量响应，默认关闭，暂停后释放音频采集，不录制文件。

**三款动态预览.exe** 在普通窗口依次演示湍流、星屑、双摆，35 秒后自动关闭。按 1、2、3 分别切到双摆、湍流、星屑，Esc 退出。预览与壁纸共用渲染代码，不会更改桌面。使用默认构建选项时，构建目录中的预览程序名为 `showcase.exe`。

## 使用本地内容

| 类型 | 支持与限制 |
| --- | --- |
| 静态图 | JPEG、PNG、BMP 由 Windows 的 IDesktopWallpaper 设置 |
| 视频 | 本地 MP4 / H.264 静音循环，按画面比例居中裁切。由 Media Foundation 调度解码和呈现，实际硬解取决于系统与驱动。M4V、MOV、MKV、WebM、AVI、WMV 还需相应系统解码器 |
| 动图 | GIF 使用 WIC，动画 WebP 使用 libwebp。依照帧延时播放，透明部分为黑底。文件上限 128 MiB，画布总像素不超过 4096 × 2304，最多 30,000 帧，不缓存整条动画 |
| 网页 | 本地 HTML、Canvas、WebGL，打开网页或在线库时按需启动 WebView2。网页自管帧率，默认静音。需要较新的 Microsoft Edge WebView2 Runtime 和随附的 WebView2Loader.dll |
| 着色器 | Direct3D 11 像素着色器，见 `examples/ripple.hlsl`。入口 `main`，常量缓冲区 `b0` 依次为 `float2 resolution, float time, float audio, float2 mouse`。文件不超过 256 KiB，不支持外部 include |

目录按 `wispwall.json`、`project.json` 的顺序查找清单。清单使用 UTF-8，最大 1 MiB。例如 `{"type":"video","file":"media/loop.mp4"}`。支持 `image`、`video`、`animation`、`web` 和 `shader`。程序校验相对路径和资源头，拒绝越界路径、网络路径、重解析点和包内可执行文件。专有 `scene.pkg`、材质及场景脚本需要原运行时，不在兼容范围内。

**只打开可信的网页和着色器。** 网页可运行脚本并访问所在目录的资源。宿主限制导航、弹窗、下载、权限和外部资源请求，不提供系统级网络隔离。建议每个网页使用独立文件夹。通过桌面空白区转发鼠标移动、左键和滚轮，桌面图标、框选、拖放和右键菜单仍交给资源管理器，壁纸不会抢键盘焦点。

## 命令行

```powershell
.\WispWall.exe :pendulum --fps 60 --scale 100 --input-hz 120
.\WispWall.exe :turbulence --monitor 2
.\WispWall.exe :elements
.\WispWall.exe :matrix
.\WispWall.exe :sunset
.\WispWall.exe :starlight --all --global-pause
.\WispWall.exe .\examples
.\WispWall.exe "D:\Wallpapers\lake.mp4"
.\WispWall.exe --status | Out-String
.\WispWall.exe --pause
.\WispWall.exe --resume
.\WispWall.exe --stop --monitor 2
.\WispWall.exe --stop
```

- 默认应用到主屏，即 `--monitor 1`。其余屏按设置窗口的顺序编号。`--all` 会替换所有屏幕的壁纸。再次启动通过同一会话的实例切换内容。
- 场景帧率 `--fps` 可选 1–240，`--scale` 为 25–100，`--input-hz` 为 1–120。`--audio` 为着色器启用 WASAPI 回环采样。
- 默认各屏独立检测工作区遮挡，`--global-pause` 改为任一活动屏被完全遮挡时全部暂停。`--pause` 和 `--resume` 控制全部屏幕。`--stop` 不带屏幕参数时退出程序。
- `--status` 输出监视器编号、状态、帧数、丢帧计数和时间。视频帧计数可能随循环归零，网页只报告累计可见运行时间。`covered` 表示工作区被遮挡，若启动时已被遮挡则延迟创建渲染器。

## 调度和边界

- 单个 Win32 消息循环管理托盘和各屏幕。设置窗口关闭即释放预览。显示器、会话和前台窗口变化由系统事件驱动，不常驻轮询桌面。原生场景用单次定时器，暂停时取消计时，不修改全局计时分辨率。
- 多窗口拼合可触发完全遮挡。对不规则区域、透明、特殊工具窗和复杂分区采用保守判断，可能多播放一段时间。系统报告锁屏、会话断开、熄屏或睡眠时全局暂停。单个外接屏通过物理按键断电且系统仍报告在线时，无法单独感知。
- 短时暂停保留已创建的渲染资源和播放位置，恢复时不补算后台时间。切换内容或退出会销毁旧窗口和对应后端。Explorer 重启后尝试重新挂载，重新创建的实例从头播放。桌面层依赖 Explorer 的非公开窗口结构，其他 Shell 及未来 Windows 构建可能不兼容。

## 构建与校验

在 Windows x64 使用 LLVM-MinGW、CMake 3.24+ 和 Ninja。首次配置下载固定版本并校验 SHA-256。仅构建主程序可加 `-DBUILD_TESTING=OFF`。

```powershell
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
.\package.ps1 -Build build
```

- 离线配置可指定 `-DFETCHCONTENT_SOURCE_DIR_WISP_WEBP=解压后的libwebp目录` 和 `-DWISPWALL_WEBVIEW2_PACKAGE=本地nupkg路径`。`WISPWALL_WEBP` 和 `WISPWALL_WEB` 可按需关闭。打包脚本面向完整版 LLVM-MinGW x64。
- 发布时保持 CMake 项目版本、`src/app.manifest` 和 Git 标签 `v主版本.次版本.修订号` 一致。将 `dist/WispWall-win-x64.zip` 和打包脚本生成的同名 `.zip.sha256` 一起上传至 GitHub 正式版。更新器优先读取校验文件，从重定向路径提取版本，必要时使用 Releases API。发布后在构建目录运行 `./update_feed_test.exe --published` 可核对线上包和本地 EXE。
- 应用内更新只取 ZIP 中的 `WispWall/WispWall.exe`。发布前需确认现有的 WebView2 加载器和示例仍然兼容。修改依赖或交接数据结构时，需先提供兼容旧安装的升级路径。
- `tests/compare.ps1` 用给定双摆 HTML 生成带帧计数的临时副本，对照原生场景并记录进程树。`benchmark.exe <PID> <秒数>` 输出 CPU、私有工作集、提交量、线程、句柄、GPU 引擎、显存与 DWM 数据。采不到的列标记为 NA。
- `sample.exe output.mp4 1920 1080 30` 生成三秒无音频 H.264 测试片，`playback_test.exe output.mp4` 检查循环、暂停和恢复。具体测试方法与限制见源码仓库的 `docs/PERFORMANCE.md`。

## 素材与第三方组件

周期表的视觉和交互参考 Lively 收录的 [Mike Golus 的作品](https://codepen.io/mikegolus/pen/OwrPgB)，使用原生绘制。元素中文名参考[中国化学会](https://www.chemsoc.org.cn/library/a2611.html)，简化标准原子量参考 [CIAAW](https://ciaaw.org/abridged-atomic-weights.htm)。无标准原子量的元素显示横线。系统缺少部分生僻字时，表格会显示字形部件。

星屑插画来自 GDJ 的 [Purple Haired Anime Girl With Star Background](https://commons.wikimedia.org/wiki/File:Purple_Haired_Anime_Girl_With_Star_Background.svg)，按 CC0 1.0 提供。星芒、粒子和交互为程序实时生成。发布包包含 libwebp 1.6.0 解码器、WebView2 SDK 1.0.2903.40 加载器及相应许可文件。
