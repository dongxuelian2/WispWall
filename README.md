<h1 align="center">WispWall</h1>

<p align="center">
  适用于 Windows 10 和 11 的原生壁纸引擎。每台显示器可以独立播放视频、动图和交互场景。
</p>

<p align="center">
  <strong><a href="https://github.com/dongxuelian2/WispWall/releases/latest/download/WispWall-win-x64.zip">下载 Windows x64 便携版</a></strong> ·
  <a href="https://github.com/dongxuelian2/WispWall/releases/latest">发行说明</a> ·
  <a href="https://github.com/dongxuelian2/WispWall-Collection">壁纸合集</a> ·
  <a href="https://github.com/dongxuelian2/WispWall/blob/main/docs/PERFORMANCE.md">性能测试</a> ·
  <a href="https://github.com/dongxuelian2/WispWall/issues">反馈问题</a>
</p>

<p align="center">
  <img src="examples/covers/pendulum.jpg" width="32%" alt="双摆在深色网格上留下的发光轨迹">
  <img src="examples/covers/turbulence.jpg" width="32%" alt="湍流中随鼠标扩散的彩墨">
  <img src="examples/covers/sunset.jpg" width="32%" alt="霓虹落日下的远山和透视网格">
  <br>
  <sub>双摆 · 湍流 · 霓虹落日</sub>
</p>

## 快速开始

1. 将 `WispWall-win-x64.zip` 完整解压到可写目录，运行 `WispWall.exe`。
2. 在窗口顶部选择显示器，然后双击「本地壁纸」中的「双摆」。
3. 回到桌面，拖动摆球后松手。单击桌面空白处可以冻结或继续摆动。

关闭壁纸库后，动态壁纸会继续播放。单击托盘图标可重新打开壁纸库，右键菜单可以暂停、继续播放或退出。

要取消某一屏的壁纸，请选中该屏和当前壁纸，再点击「✓ 已应用」。退出 WispWall 会停止所有动态壁纸，已设置的静态背景会保留。

> 想先看看效果？运行 `三款动态预览.exe`，在独立窗口中体验湍流、星屑和双摆。预览不会更改桌面，按 `Esc` 即可退出。

## 选择壁纸

- **本地壁纸**　将图片、动图、视频或已解压的壁纸包拖入窗口，也可以按 `Ctrl+O` 多选文件。单击卡片预览，双击应用。壁纸库只记录文件路径，移动文件后需要重新添加。
- **在线壁纸**　输入关键词跨站搜索，按动态、静态或题材筛选。点开卡片预览，选择「下载并应用」。下载期间可以切换标签页，关闭整个壁纸库会取消未完成的下载。
- **壁纸合集**　按 `Ctrl+3` 浏览 [WispWall Collection](https://github.com/dongxuelian2/WispWall-Collection)。点击「下载到本地」后，WispWall 会校验文件大小和 SHA-256，再将作品加入本地库。当前桌面保持不变，选好显示器后点击「应用壁纸」即可切换。
- **交互场景**　WispWall 内置七款场景。试着划过「湍流」搅动彩墨，或在「元素周期表」上悬停查看原子量。点击「调整参数」可设置帧率、渲染比例和鼠标采样频率。

在线壁纸和本地网页需要 [Microsoft Edge WebView2 运行时](https://developer.microsoft.com/en-us/microsoft-edge/webview2/#download-section)。请将压缩包中的 `WebView2Loader.dll` 与 `WispWall.exe` 放在同一目录。

<details>
<summary>浏览合集与离线使用</summary>

新壁纸及其封面、素材和生成工具统一放在独立的 [WispWall Collection](https://github.com/dongxuelian2/WispWall-Collection) 仓库。打开「在线壁纸」旁的「壁纸合集」时才读取清单，点击「刷新」即可查看新作品。合集页使用 Windows 原生控件，无需 WebView2。

下载期间可以切换标签页。关闭壁纸库前，程序会询问是否取消下载。壁纸和封面优先保存在程序旁的 `wallpapers\Collection`，无法写入时尝试保存到「图片」下的 `WispWall\Collection`。下载完成后，可从「本地壁纸」离线播放。

</details>

<details>
<summary>支持的文件格式和壁纸包</summary>

| 类型 | 格式与播放方式 |
| --- | --- |
| 图片 | JPEG、PNG、BMP。直接设置 Windows 桌面背景，退出后保留 |
| 动图 | GIF、动画 WebP。按原始帧延时播放，透明区域显示为黑色 |
| 视频 | 推荐 H.264 编码的 MP4。静音循环，等比裁切填满屏幕。M4V、MOV、MKV、WebM、AVI 和 WMV 需要相应的系统解码器 |
| 网页 | 本地 HTML、Canvas、WebGL。默认静音，由网页控制帧率 |
| 着色器 | Direct3D 11 HLSL 像素着色器。参见 [ripple.hlsl](examples/ripple.hlsl) |
| 粒子 | [WWP1 点阵壁纸](https://github.com/dongxuelian2/WispWall-Collection/blob/main/docs/point-scene.md)（`.wwp`），最大 8 MiB。Direct3D 11 实时绘制，支持调整帧率和渲染比例，无需 Python 或 WebView2 |

取消静态图片时，WispWall 会尝试恢复该屏幕首次换图前的背景。如果原图已丢失、没有恢复记录或其他程序已改动背景，桌面保持原样。

动图文件最大为 128 MiB，画布总像素不超过 4096 × 2304，最多支持 30,000 帧。视频可使用同目录的同名封面，例如为 `lake.mp4` 添加 `lake.mp4.jpg`。

**壁纸包**在根目录提供 UTF-8 清单 `wispwall.json` 或 `project.json`，前者优先。以下示例会播放包内的 `media/loop.mp4`。

```json
{
  "type": "video",
  "file": "media/loop.mp4"
}
```

`type` 支持 `image`、`animation`、`video`、`web` 和 `shader`。清单最大为 1 MiB，文件路径须指向包内资源。Wallpaper Engine 的 `scene.pkg`、专有材质和场景脚本需要原运行时。

可以直接拖入 `星云.wwp`，同目录的封面命名为 `星云.wwp.jpg`。打包时在 `wispwall.json` 中填写 `{"type":"shader","file":"星云.wwp"}`。粒子壁纸不采集鼠标或音频。

只打开可信来源的网页、着色器和粒子文件。`.wwp` 内含着色器源码，应用时会编译并运行。网页脚本可读取所在目录的资源，建议为每个网页单独建一个文件夹。WispWall 限制网页导航、弹窗和外部请求，无法提供系统级网络隔离。

</details>

<details>
<summary>在线来源和下载位置</summary>

- 动态壁纸来自 MotionBGs、DesktopHut、Wallpaper Waves 和 LiveWallpapers4Free。
- 静态壁纸来自 Wallhaven、Wallpapers.com、AniBG、Safebooru、Konachan.net 和 NASA 影像库。第三方站点的内容和分级可能变化。
- 搜索框也接受公开 MP4 地址和 Wallpaper Engine Space 作品链接。标有「预览版」的项目只保存站点提供的 MP4 预览，完整交互工程需另行获取。

点击「下载目录」可打开保存位置。WispWall 优先将文件保存到程序旁的 `wallpapers` 文件夹，无法写入时尝试保存到「图片」下的 `WispWall` 文件夹。单个文件最大为 1 GiB。

</details>

<details>
<summary>快捷键和壁纸库管理</summary>

| 快捷键 | 操作 |
| --- | --- |
| `Ctrl+1` 至 `Ctrl+4` | 依次打开本地壁纸、在线壁纸、壁纸合集、设置 |
| `Ctrl+Tab` / `Ctrl+Shift+Tab` | 切换到下一页 / 上一页 |
| `Ctrl+O` / `Ctrl+F` | 添加文件 / 搜索本地壁纸 |
| 方向键 / `Enter` | 选择卡片 / 应用壁纸 |
| `Ctrl` + 方向键 | 在自定义顺序中移动卡片 |
| `Delete` / `Ctrl+Z` | 移出库 / 在关闭窗口前撤销最近一次移除 |

选择「自定义顺序」并清空搜索框后，也可以拖动卡片排序。移出库会停止该动态壁纸在所有屏幕上的播放，保留源文件和 Windows 静态背景。「恢复内置」可以找回移除的内置场景。

壁纸库最多保存 512 项，索引位于 `%LOCALAPPDATA%\WispWall\library.v2`。首次升级时读取旧版 `library.v1`，保留原有顺序和隐藏项。之后只写入新版索引，旧文件保留。

</details>

## 多屏与自动播放

默认情况下，主屏工作区被窗口完全遮挡时，主屏壁纸暂停，副屏上可见的壁纸继续播放。锁屏、熄屏或睡眠时，所有屏幕一起暂停。可在「设置」中开启以下选项。

| 选项 | 开启后的行为 |
| --- | --- |
| 多屏同步暂停 | 任一播放壁纸的屏幕被完全遮挡时，暂停所有屏幕 |
| 使用电池时暂停 | 拔掉电源后暂停，重新接通后解除电池暂停 |
| 开机自启动 | 当前用户登录时，在后台恢复各屏幕的动态壁纸和播放参数 |
| 每日随机 | 从下一个本地零点开始，每天为所选显示器更换一次壁纸 |

每日随机只从程序旁的 `wallpapers` 和「图片」下的 `WispWall` 文件夹中选取仍在库中的图片、动图和视频。错过零点时，恢复播放或下次启动后补换一次。开启每日随机不会同时开启自启动。

## 更新

打开「设置」→「检查更新」。如有新版本，点击「立即更新」并确认。WispWall 会校验下载包的 SHA-256，替换主程序并重启，保留壁纸库、下载文件和播放设置。视频从头播放。

默认每天自动检查一次，可在设置中关闭。应用内更新从 v0.3.0 开始支持，需要可写的程序目录和 Windows 自带的 `tar.exe`。使用更早版本时，请先从托盘退出，手动解压新版并保留原有的 `wallpapers` 文件夹和自定义文件。

## 命令行

在程序目录打开 PowerShell，逐行运行以下命令。第一行在主屏启动双摆，第二行显示播放状态，最后一行停止主屏的动态壁纸。

```powershell
.\WispWall.exe :pendulum --fps 60 --scale 100
.\WispWall.exe --status | Out-String
.\WispWall.exe --stop --monitor 1
```

<details>
<summary>场景名称、播放参数和多屏控制</summary>

| 场景 | 参数 | 交互 |
| --- | --- | --- |
| 双摆 | `:pendulum` | 拖动摆球，点击时钟展开读数 |
| 湍流 | `:turbulence` | 移动鼠标搅动彩墨，单击增强扰动 |
| 霓虹落日 | `:sunset` | 移动鼠标改变远山和网格的视角 |
| 元素周期表 | `:elements` | 悬停放大元素，点击分组固定高亮 |
| 星屑 | `:starlight` | 移动鼠标拨开粒子 |
| 数字雨 | `:matrix` | 移动鼠标点亮字符 |
| 极光 | `:aurora` | 移动鼠标改变山脊、月亮和极光的相对位置 |

```powershell
.\WispWall.exe "D:\Wallpapers\lake.mp4" --monitor 2
.\WispWall.exe "D:\Wallpapers\星云.wwp" --fps 60 --scale 100
.\WispWall.exe :turbulence --all --global-pause
.\WispWall.exe .\examples --audio
.\WispWall.exe --pause
.\WispWall.exe --resume
.\WispWall.exe --stop
```

- `--monitor N` 按壁纸库中的顺序指定显示器，默认为主屏 `1`。`--all` 将壁纸应用到所有屏幕，`--global-pause` 开启多屏同步暂停。
- 实时场景的 `--fps` 范围为 1–240，默认 60。`--scale` 范围为 25–100，默认 100%。`--input-hz` 限制鼠标采样频率，范围为 1–120，默认 120 Hz。
- `--audio` 让支持音频响应的着色器跟随系统播放音量变化。默认关闭。
- `--pause` 和 `--resume` 控制所有屏幕。`--stop` 不指定显示器时退出程序。
- `--status` 输出显示器编号、状态、帧数、丢帧数和运行时间。`covered` 表示工作区被完全遮挡。视频帧数可能在循环时归零，网页只报告累计可见运行时间。

</details>

## 从源码构建

在 Windows x64 上安装 LLVM-MinGW、CMake 3.24 或更高版本和 Ninja，在仓库根目录运行以下命令。首次配置会下载并校验依赖。

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ `
  -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres
cmake --build build --parallel
ctest --test-dir build --output-on-failure
.\package.ps1 -Build build
```

打包脚本在 `dist` 中生成 `WispWall-win-x64.zip` 和对应的 `.sha256` 文件。

<details>
<summary>构建选项、兼容性和发布检查</summary>

- 仅构建主程序时可添加 `-DBUILD_TESTING=OFF`。离线构建可用 `FETCHCONTENT_SOURCE_DIR_WISP_WEBP` 指定解压后的 libwebp 目录，用 `WISPWALL_WEBVIEW2_PACKAGE` 指定本地 NuGet 包。
- 桌面挂载依赖 Windows 资源管理器的非公开窗口结构。资源管理器重启后，WispWall 会尝试重新挂载。其他桌面外壳和部分 Windows 版本可能不兼容。
- 自定义 HLSL 使用入口 `main`，常量缓冲区 `b0` 依次为 `float2 resolution`、`float time`、`float audio`、`float2 mouse`。文件最大为 256 KiB，不支持外部 `include`。
- 发布前同步 CMake 项目版本、`src/app.manifest` 和 Git 标签。应用内更新只替换 `WispWall.exe`，需核对旧版加载器和示例的兼容性。将 ZIP 和校验文件一起上传至 GitHub Releases，发布后在构建目录运行 `.\update_feed_test.exe --published` 核对线上包。

</details>

## 致谢与第三方组件

元素周期表的视觉与交互参考 [Mike Golus 的作品](https://codepen.io/mikegolus/pen/OwrPgB)，元素中文名和原子量分别参考[中国化学会](https://www.chemsoc.org.cn/library/a2611.html)和 [CIAAW](https://ciaaw.org/abridged-atomic-weights.htm)。星屑使用了 GDJ 的[星空插画](https://commons.wikimedia.org/wiki/File:Purple_Haired_Anime_Girl_With_Star_Background.svg)（CC0 1.0）。

发行包包含 libwebp 解码器、WebView2 加载器及相应的许可文件。
