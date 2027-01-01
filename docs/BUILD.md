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
