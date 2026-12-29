# WispWall

Windows 10 / 11 原生壁纸引擎。双击 **WispWall.exe** 打开壁纸库，选择显示器。单击卡片查看大图和参数，双击或点击「应用壁纸」切换。应用后窗口保持打开。关闭窗口会释放缩略图和库数据，动态壁纸继续播放。单击托盘图标重新打开壁纸库。

静态图片会更改 Windows 背景。没有其他动态壁纸时，关闭库窗口就会退出程序。动态壁纸挂在图标下方，退出后露出原来的背景。右键托盘图标可暂停、继续或退出。

## 管理与启动

- 点击「添加壁纸」或按 Ctrl+O 可多选，也可以拖入文件或已解压的壁纸包目录。库只记录本机文件路径，不复制或删除源文件。移动源文件后请重新添加。视频可在同一目录放置同名封面，例如 `夏夜.mp4.jpg`。没有封面时会尝试读取系统缩略图。
- 按 Ctrl+F 搜索名称或类型。选择「自定义顺序」并清除搜索后，可拖动卡片或用前移、后移跨页排列。方向键移动选择，Ctrl+方向键移动壁纸，回车应用。按名称或类型排序时保留原来的自定义顺序。
- 「移除」或 Delete 会将所选壁纸移出库，并停止在所有显示器上播放该动态壁纸，原文件和 Windows 静态背景保留。窗口关闭前可按 Ctrl+Z 撤销最近一次移除。「恢复内置」可补回隐藏的内置壁纸。库最多保存 512 项，位置为 `%LOCALAPPDATA%\WispWall\library.v1`。
- 「开机自启动」默认关闭。在库窗口或托盘右键菜单中开启后，仅为当前 Windows 用户注册登录启动。登录后后台恢复上次应用的动态壁纸、对应显示器和播放参数，不弹出库窗口。缺失的文件和显示器会跳过。关闭开关会移除本程序的启动项和恢复记录。

## 内置场景

| 名称 | 选择器 | 交互 |
| --- | --- | --- |
| 双摆 | `:pendulum` | 单击空白处冻结或继续，拖动摆球后松手可抛出。冻结、拖住不动或自然停稳后消除残影，鼠标仍能点亮网格。点时钟展开读数，拖动时钟可移动面板 |
| 元素周期表 | `:elements` | 悬停查看 118 个元素的名称、分类和原子量。单击锁定，再次单击解除。静止时不设帧定时器 |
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
| 网页 | 本地 HTML、Canvas、WebGL，仅选中网页时启动 WebView2。网页自管帧率，默认静音。需要较新的 Microsoft Edge WebView2 Runtime 和随附的 WebView2Loader.dll |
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
- `tests/compare.ps1` 用给定双摆 HTML 生成带帧计数的临时副本，对照原生场景并记录进程树。`benchmark.exe <PID> <秒数>` 输出 CPU、私有工作集、提交量、线程、句柄、GPU 引擎、显存与 DWM 数据。采不到的列标记为 NA。
- `sample.exe output.mp4 1920 1080 30` 生成三秒无音频 H.264 测试片，`playback_test.exe output.mp4` 检查循环、暂停和恢复。具体测试方法与限制见源码仓库的 `docs/PERFORMANCE.md`。

## 素材与第三方组件

元素中文名参考[中国化学会](https://www.chemsoc.org.cn/library/a2611.html)，简化标准原子量参考 [CIAAW](https://ciaaw.org/abridged-atomic-weights.htm)。无标准原子量的元素显示横线。系统缺少部分生僻字时，表格会显示字形部件。

星屑插画来自 GDJ 的 [Purple Haired Anime Girl With Star Background](https://commons.wikimedia.org/wiki/File:Purple_Haired_Anime_Girl_With_Star_Background.svg)，按 CC0 1.0 提供。星芒、粒子和交互为程序实时生成。发布包包含 libwebp 1.6.0 解码器、WebView2 SDK 1.0.2903.40 加载器及相应许可文件。
