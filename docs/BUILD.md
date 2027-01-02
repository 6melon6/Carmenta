# 构建与复现

## 工具链

| 组件 | 本次使用版本 |
| --- | --- |
| 主机 | Windows 11 x64，64 位 PowerShell |
| 编译器 | Visual Studio 2022 17.14.47，MSVC 14.44.35207，cl 19.44.35230，C++20，/MD |
| Windows SDK | 10.0.26100.0 x64，含 rc、mt、UCRT |
| 生成与构建 | CMake 3.31.6、Ninja 1.11.1.4 |
| Qt | 6.8.3 LTS，msvc2022_64，qtbase 和 qtdeclarative 的 6.8.3-0-202503201308 构建 |
| 播放引擎 | shinchiro 20261210，mpv-dev-x86_64-20261210-git-afd386480c.7z，libmpv-2.dll |
| 打包附带 | Microsoft.VC143.CRT 14.44.35211.0、Khronos Vulkan Loader 1.4.341.0 x64 |

播放器使用 OpenGL。Vulkan Loader 是该 libmpv 构建的导入依赖。CMake 检测不到可选的 Vulkan 开发头不影响构建。mpv.def 只列出 libmpv 的导出符号，构建时 lib.exe 生成 MSVC 导入库。可执行文件使用 Windows 子系统，无命令行窗口。

## 一键构建

从源码包目录在 x64 PowerShell 执行。预备条件为 Visual Studio 2022 的桌面 C++ 工作负载、Windows SDK 和可分发的 x64 vulkan-1.dll。脚本不会替你安装 Visual Studio 或更改系统设置。Windows 上建议在较短路径解压，便于编译器处理 Qt 的深层目录。

~~~powershell
.\build.ps1 -Download -Test
~~~

- 运行程序始终离线。只有开发者主动使用 -Download 时，脚本会为缺失组件下载便携依赖并校验内置 SHA-256。使用现有 CMake/Ninja 时会沿用本地工具，可用 cmake --version 和 ninja --version 核对版本。未指定 -Download 时不会获取依赖。
- 默认生成 build 目录、dist\Carmenta\Carmenta.exe 及 dist\Carmenta-win-x64.zip。-Test 执行 CTest。-NoPackage 只编译，-NoZip 只部署目录。不要将工作源媒体目录设为构建、报告或输出目录。
- 找不到编译器时可通过 -DevCmd 指定 VsDevCmd.bat、vcvarsall.bat 或自备的 x64 环境批处理。-CrtDir 指向 x64\Microsoft.VC143.CRT，-VulkanDll 可指定已获许可的 Khronos Loader。脚本不复制显卡驱动。
- 依赖已备齐时可用 -QtRoot、-MpvRoot 或 -Dependencies 指定目录。Qt 根目录下应包含 bin、include、qml、lib、plugins，bin\qt.conf 的 Paths 段使用 Prefix=..。mpv 根目录下应有 include\mpv 和 libmpv-2.dll。

## 测试

单元测试只有 Qt、MSVC 和 libmpv 依赖。运行 build 目录内的测试程序时先让 Qt 的 bin 位于当前进程 PATH。发布目录已备好 DLL。以下为源码目录的开发命令，建议使用 Python 3.13 x64、psutil 7.2.1、FFmpeg/ffprobe 8.0.1 full。生成目录必须全新且在本地 NTFS，预留约 200 MB。脚本从数学曲线和纯色图层生成测试画面，以低电平正弦波区分音轨。同目录大量条目复用生成文件的 NTFS 硬链接，不提交成千上万个视频。

~~~powershell
python -B tools/fixtures.py build .\qa-data
$env:PATH = "$PWD\dist\Carmenta;$env:PATH"
.\build\library_test.exe .\qa-data\flat .\qa-data\nested
.\build\state_test.exe
python -B tools/verify.py --exe .\dist\Carmenta\Carmenta.exe --root .\qa-data --out .\qa-results
~~~

verify.py 调用 audit.py、privacy.py、benchmark.py 和 visible.py，按顺序启动真实 GUI 窗口。用 --stress 增加 1800 秒测试。--skip-visible 仅适用于不能观察屏幕的机器，需注明该项未验证。脚本的 checks.json 只验证事件和数据一致性，不会把耗时或内存超标自动判作合格。private-baseline.json 包含本机历史的加盐摘要，留在私有测试目录。不要发布它。主文件夹实际界面还要单独刷新检查。

### 全屏与画质专项

~~~powershell
$player = ".\dist\Carmenta\Carmenta.exe"
python -B tools/verify.py --exe $player --root .\qa-data --out .\qa-playback --playback
python -B tools/benchmark.py --exe $player --fixture .\qa-data\flat --mode fullscreen --out fullscreen.json --verbose
python -B tools/benchmark.py --exe $player --fixture .\qa-data\flat --mode quality --out quality.json --verbose
~~~

专项覆盖隐私、快捷键、全屏、画质、进度条、两种队列视图、切换和帧间隔。测试使用本程序窗口，运行时请勿操作鼠标或键盘。全屏场景核对慢双击、按键连发、普通与最大化窗口、最小化、还原后位置尺寸和暂停状态。画质场景核对暂停启用、强力预设、对比分界线、全屏、静止隐藏和返回原画。控件检查不直接判断每个像素是否改善。可在模糊测试片上暂停，按 C 拖动分界线扫过小字和建筑轮廓，检查原画侧保持不变，增强侧无大面积亮边。

为复查全屏只出现局部画面的问题，可对带有彩色边框的 30 秒 16∶9 动态测试视频单独运行 --mode screen。在测试目录放这一份视频即可。1、2 为播放及暂停，3、4 为暂停时全屏，5 为等比铺满，6 为恢复完整画面，7 为回到普通窗口，8 至 12 为全屏播放、增强和跳转，13 至 15 为再次切换窗口。阶段编号在 --verbose 输出中标为 screen。使用窗口级捕获检查四周边框，暂停时同一位置像素稳定，播放时动态区域有变化。不能仅凭时间进度和窗口状态判断画面已经更新。

### AI 超分专项

在单独文件夹中准备一段自制的 30 秒以上低分辨率测试片，例如 480×270、30 fps 的本地 H.264 MP4。只放一个视频，避免顺序影响结果。下列命令在全新测试配置中运行，不写入用户设置。

~~~powershell
python -B tools/benchmark.py --exe $player --fixture .\qa-data\low --mode ai --out ai.json --verbose
python -B tools/benchmark.py --exe $player --fixture .\qa-data\low --mode aiMotion --out motion.json --verbose
~~~

ai 在暂停时依次检查普通增强、I 开启超分、C 对比、强力、E 原画和恢复。aiMotion 检查播放、跳转、进入全屏和返回窗口。查看 JSON 的 events 中 ai-state 和 ai-ms。状态 0 代表关闭，1 运行中，2 片源或放大倍率不适合，3 负载回退，4 设备不支持，5 准备中。ai-ms 仅为 GPU 执行网络的时间，单位为毫秒，不含解码、显示合成或驱动首次编译。还应检查跳转前后的 frame-drop-count 与 decoder-frame-drop-count，跳转可能清零计数。在可运行超分的设备上，给低清测试命令附加 --expect-ai 1 可检查各个阶段是否确实启用模型。用 1080p 片源和 --expect-ai 2 可以检查像素上限。脚本在检查失败时以非零代码退出。

同一段片源还可用 --mode aiArt 检查动画模型。用 --mode models 测试实际点击选择、暂停时调整强度、切换模型、640×400 下的操作和暂停进度。ai-reuse 标记表示使用了同一帧的预测结果。

### 重命名专项

新建 .\qa-data\rename 文件夹，仅放一段自己生成的 12 秒以上视频，命名为 Example.MOV，小于 16 MiB，放在正常可见的本地路径。运行以下命令，报告所在目录也要可见、可写。

~~~powershell
python -B tools/benchmark.py --exe $player --fixture .\qa-data\rename --mode rename --out rename.json --verbose
~~~

脚本启动带有 --test-rename 的测试进程，复制测试片到独立的临时目录。检查双击片名、输入时快捷键隔离、取消、重名、非法名、播放中保存、全屏暂停保存和切回新文件。CTest 另在临时目录检查大小写改名、文件身份变化、占用和内容一致性。静态扫描仅为已核对的禁止覆盖的 FileRenameInfo 调用保留例外。

### 额外的大文件和拖动回归

预留至少 8 GiB 空间。生成脚本将编码一段带绝对时间码的 20 分钟 H.264 + AAC 视频，检查 4 GiB 之后关键帧的字节位置及片尾、片头、中段的随机访问。测试文件夹只能指向新建的合成数据。不要用私人媒体或已经存在的个人目录。

~~~powershell
$player = ".\dist\Carmenta\Carmenta.exe"
python -B tools/large_fixture.py .\qa-large
python -B tools/verify.py --exe $player --root .\qa-data --large-root .\qa-large --out .\qa-with-large
python -B tools/benchmark.py --exe $player --fixture .\qa-large\media --mode marathon --seconds 380 --out long-play.json
~~~

- scrub 通过 Qt 窗口内的按下、移动、释放事件验证拖动，覆盖播放、暂停、取消及单击。large 用同样动作验证实际大文件。应看到每次释放只发一个 seek-dispatch，取消后不跳转，文件大小不截断，片尾进入 Ended。
- grid 和 gridSmall 在两个窗口尺寸检查缩略图、跨行拖放、视图往返和当前项。grid 还投递鼠标移动与 Alt 组合键，检查位置变化且没有第二次加载。
- marathon 从正常播放切至 4×，记录每三秒的位置与工作集直到结束。检查 lastPhase 是否为 4 及时间是否接近 1,200 秒，脚本超时时间不代表播放完整。4× 会增加解码与显示负担，掉帧要单独查看。
- 单项示例的报告文件不能已经存在，二次测试请提供新名称。

### 单独运行场景

已备好测试集后，单独复现以下场景。每份 JSON 使用全新的输出文件名。profile 测量边播边滚动、开合面板及拖动。burst 在约一秒内发出 20 次切换，software 禁用硬解，early 在首批条目到达后激活。background 会最小化当前测试窗口并切到下一项，约 14 秒后还原。matrix 和 hdr 使用 samples 目录，nested 使用 nested 目录，其余默认 flat。

~~~powershell
$player = ".\dist\Carmenta\Carmenta.exe"
python -B tools/benchmark.py --exe $player --fixture .\qa-data\flat --mode profile --out frames.json --verbose
python -B tools/benchmark.py --exe $player --fixture .\qa-data\flat --mode stress --seconds 1800 --out stress.json
python -B tools/visible.py --exe $player --fixture .\qa-data\flat --out first-frame.json
python -B tools/visible.py --exe $player --fixture .\qa-data\flat --mode burst --out burst-screen.json
python -B tools/benchmark.py --exe $player --fixture .\qa-data\samples --mode matrix --out formats.json
~~~

可选早期渲染验证程序用 .\build.ps1 -Spike -BuildDir .\spike-build -NoPackage 构建。将 Qt 的 bin、插件、QML 路径设置在当前进程，运行 Spike.exe 并传入合成 samples 文件夹。在独立工作目录中运行，工具写入 spike.log 和 spike.png。它只用于开发期 GPU 验证。

录屏额外使用 windows-capture 2.0.1、numpy 2.4.1、opencv-python 4.13.0.92。保持测试窗口大小和位置不变，以下脚本录制播放器客户区，静音，不捕获整个桌面。

~~~powershell
python -B tools/demo.py --exe $player --fixture .\qa-data\flat --out .\demo.mp4
~~~

示例录屏可添加可关闭的中文软字幕。需要复现时可在源码根目录执行以下命令，不会覆盖原录屏。

~~~powershell
ffmpeg -n -i demo.mp4 -i tools/demo.zh.srt -map 0:v:0 -map 1:s:0 -c:v copy -c:s mov_text -metadata:s:s:0 language=zho demo-zh.mp4
~~~

Windows 应用图标用工具 tools/icon.py 的原创几何图形生成，工程已包含 carmenta.ico，只有重建图标才需要 Pillow。详见 [第三方许可](../licenses/NOTICE.md)。
