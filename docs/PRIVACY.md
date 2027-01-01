# 隐私模型与本机验收

## 适用范围

仅通过 Carmenta 自建浏览器浏览和播放本地普通文件时，播放器不向 Windows「最近使用的文件」、任务栏 Jump List 或文件资源管理器「主文件夹」的最近 / 推荐列表提交这些文件。没有恢复历史、观看记录、断点续播、云服务、遥测、更新检查或系统关联。窗口和任务栏标题只有 Carmenta。

程序没有清理系统记录的功能。从资源管理器双击、用「打开方式」启动其他程序等操作，可能在程序启动前就留下历史。本应用无法撤销这些记录。Windows 搜索索引、文件系统的访问时间处理、预取、系统事件、缩略图数据库、安全软件、驱动和内存转储可能独立留痕。画面、文件名和目录在应用内可见，屏幕共享或任务栏截图也可能显示窗口内容。这里不保证电脑上绝对零痕迹。

## 数据流

| 数据 | 存放与边界 |
| --- | --- |
| 当前路径、后退栈、文件模型、队列、当前项、进度和轨道 | 进程内，后退栈最多 64 项，关闭不序列化 |
| 视频与字幕 | 只读打开。应用不调用时间戳、属性、重命名、移动、删除、转码或 ADS 写入接口 |
| 缩略图 | 解码到内存，16 MiB LRU，QML 图像缓存关闭。委托持有的显示图像、系统缓存和解码临时缓冲另计 |
| 用户偏好 | QStandardPaths::AppLocalDataLocation 下的 options.ini，仅 width、height、volume、muted、hardware、reduced、queueGrid、enhanced、aiRequested、clarity、fill。使用 INI 后端，不改系统隐私、组策略或注册表策略 |
| 主动运行基准 | 仅显式设置 CARMENTA_PROBE 时启用。脚本在指定测试目录写入数值、状态、合成样本编号和匿名差分。录屏工具只截指定 PID 的播放器客户区，需主动运行。不要用个人文件做录屏测试 |

视频、文件夹、字幕都使用 Browser.qml 和 Library.cpp。画质处理仅使用当前视频的 GPU 纹理，AI 权重随程序内置。增强开关、超分偏好和强度与具体媒体无关。超分的中间结果只存在显存中，不缓存到文件。左右对比不生成文件，没有截图上传或在线推理。没有通用文件对话框、Shell 媒体元数据、缩略图处理器、定位文件、打开外部播放器、系统通知、文件关联、快捷方式、服务或计划任务。用盘符和直接设备映射校验本地盘，拒绝 UNC、映射网络盘、设备路径、重解析点、离线占位符和非白名单扩展名。此策略也会跳过部分云盘、挂载点和联接目录。

libmpv 关闭全局配置、脚本、在线解析、自带界面、输入控制、自动找字幕与音轨、外部引用、播放历史和磁盘缓存。主文件只能通过校验的本地路径进入 loadfile，FFmpeg 解复用器协议白名单为 none，外挂字幕靠程序内存传递。QtNetwork 是 Qt Quick 的运行时依赖，应用没有发出网络请求的业务逻辑。未做整机网络抓包或对抗恶意替换文件的安全审计。

## 验证范围

在 Windows 11 上通过内置浏览器打开合成万项目录，连续选择、切换视频，拖动和键盘重排队列，返回方格读取缩略图后退出。对比原有 Recent、AutomaticDestinations、CustomDestinations 以及 RecentDocs，四处均未观察到新增、修改或删除。源代码静态检查覆盖应用自有的 C++ 与 QML 调用，不证明第三方 DLL 不含常规 Shell 导入。未进行逐 API 拦截或独立的网络安全审计。

测试只记录匿名计数用于报告，不公开本机基线、目录名、历史摘要或注册表内容。若用户主动制作演示，画面可能显示所打开的路径和文件名，只应使用测试素材。

## 重复验证

使用全新合成目录和报告文件，避免同时运行会改动系统历史的其他程序。工作目录应在媒体目录之外。测试期间不要用资源管理器打开测试视频。

~~~powershell
python -B tools/privacy.py snapshot .\private-baseline.json
python -B tools/benchmark.py --exe .\dist\Carmenta\Carmenta.exe --fixture .\qa-data\flat --mode privacy --out .\run.json
Start-Sleep -Seconds 4
python -B tools/privacy.py compare .\private-baseline.json --out .\delta.json
python -B tools/audit.py
~~~

差分退出码 0 表示各范围无变化，2 表示发现变化，3 表示覆盖不完整。检出变化时先检查具体范围、合成标记与同时运行的程序；不能仅把时间重合当作归因。最后按 F5 刷新资源管理器主文件夹，查看「最近使用的文件」和「推荐」，核实未出现 CarmentaProbe、CarmentaMatrix、CarmentaCaption、CarmentaBroken 或三个样片的名称。切勿为测试清空历史或更改隐私设置。
