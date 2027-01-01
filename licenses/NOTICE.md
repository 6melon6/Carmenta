# Carmenta 软件许可与第三方声明

Carmenta 应用代码按 **GNU GPL 第 3 版（GPL-3.0-only）** 提供。你可以依照 [GPL 正文](GPL-3.0-only.txt) 运行、研究、修改和再分发应用。软件按现状提供，在法律许可的范围内不提供适销性或特定用途适用性担保。随附库及其他第三方内容各自保留原有许可和版权。本目录中的网络地址供人工查阅，播放器不会访问这些地址。

## ArtCNN C4F16 DS

Copyright (c) 2024 Joao Chrisostomo, Kacper Michajłow

Carmenta 1.3.0 将 [ArtCNN C4F16 DS 的 GLSL 文件](https://github.com/Artoriuz/ArtCNN/blob/30f83c014603e5a9b9f630ca17529d24c873418c/GLSL/ArtCNN_C4F16_DS.glsl) 中的参数重新排列为 src/ArtWeights.h 的常量数组，并在 src/SuperResolution.cpp 中实现分块计算、亮度处理和负载检测。原始权重及相关代码采用 [MIT 许可](ArtCNN-MIT.txt)。这些参数也包含在编译后的程序中。

## Qt 6.8.3 LTS

Copyright (C) The Qt Company Ltd. and other contributors.

应用动态链接 Qt 6.8.3 MSVC x64 的 Core、Gui、Network、OpenGL、Qml、QmlModels、QmlWorkerScript、Quick 及所需的平台与 QML 插件。如包内有 Qt SVG 或相应插件，也适用下述说明。上述 Qt 库选择 [LGPL 第 3 版](LGPL-3.0-only.txt)，应连同 [GPL 第 3 版](GPL-3.0-only.txt) 一并阅读。Windows 入口辅助代码 Qt6::EntryPoint 采用 BSD-3-Clause 选项。

你可以修改 Qt，在退出应用后以 ABI 兼容的 x64 版本替换同名 DLL 与插件，或使用附带的工程重新链接。允许为调试对这些库所做的修改而进行逆向工程。应用不校验 Qt DLL 的签名或哈希来限制替换。重新链接时，将 CMake 的 Qt6_DIR 或 CMAKE_PREFIX_PATH 指向相应 SDK，更新部署目录内配套的运行库和插件。

以下提交来自本次 Qt SDK 的 SPDX 组件清单。

| 组件 | v6.8.3 源码 | SDK 记录的提交 |
| --- | --- | --- |
| Qt Base | [qtbase](https://github.com/qt/qtbase/tree/c07c2d5a527a644d36e7853d55132ae38921682f) | c07c2d5a527a644d36e7853d55132ae38921682f |
| Qt Declarative | [qtdeclarative](https://github.com/qt/qtdeclarative/tree/2ec235a2235a119887683e55787b93f99dc5f12f) | 2ec235a2235a119887683e55787b93f99dc5f12f |
| Qt SVG（可选） | [qtsvg](https://github.com/qt/qtsvg/tree/c75099a75e81df35e7347a65e301bbf1011831a5) | c75099a75e81df35e7347a65e301bbf1011831a5 |

[Qt 6.8.3 源码包](https://download.qt.io/archive/qt/6.8/6.8.3/submodules/) 提供上述模块源码。有关许可选择，参见 [Qt 6.8 许可说明](https://doc.qt.io/qt-6.8/licensing.html) 和 [LGPL 使用说明](https://www.qt.io/development/open-source-lgpl-obligations)。

Qt 中包含的第三方版权及许可标识摘自 SDK 的 SPDX 清单，见 [Qt Base](Qt-6.8.3-qtbase.txt)、[Qt Declarative](Qt-6.8.3-qtdeclarative.txt)、[Qt SVG](Qt-6.8.3-qtsvg.txt)。[组件原文](Qt-6.8.3-Components.txt) 收录有关许可、版权声明与来源，包括 PCRE2、HarfBuzz、FreeType、zlib、libpng、QML 宏汇编器等。另附 [Unicode 许可](Unicode-3.0.txt)。部分清单也列有可选模块。其余按许可证名称与 LicenseRef 编号查找同目录正文。许可模板中的权利人以组件声明为准。

Portions of this software are copyright © 1996–2024 The FreeType Project (www.freetype.org). All rights reserved.

This software is based in part on the work of the Independent JPEG Group.

## libmpv 与 FFmpeg

Copyright © 2000–2026 mpv/MPlayer/mplayer2 projects.

| 项目 | 本次采用的版本与出处 |
| --- | --- |
| libmpv-2.dll | [shinchiro 20261210](https://github.com/shinchiro/mpv-winbuild-cmake/releases/tag/20261210)，mpv-dev-x86_64-20261210-git-afd386480c.7z |
| mpv | v0.42.0-269-gafd386480，[源码 afd386480c](https://github.com/mpv-player/mpv/tree/afd386480c27e8556e9fdef503a9ca82ab754d4f) |
| FFmpeg | N-129782-ga08586ab6，[源码 a08586ab6](https://github.com/FFmpeg/FFmpeg/tree/a08586ab61540afbf523538f6896af8969a22483) |
| 构建清单 | [工作流 48435676886](https://github.com/shinchiro/mpv-winbuild-cmake/actions/runs/48435676886)，[构建工程 75033c1](https://github.com/shinchiro/mpv-winbuild-cmake/tree/75033c1e5b207aee88d0c44a5839331ba64dfb5d) |

本次开发包 SHA-256 为 9f7cb0c52e4e1297aa5ab2e33fe59273b81646a8d93b9361042d8d4c875d3af5。解压所得 libmpv-2.dll 的 SHA-256 为 0cdea144d82472c0fa7b74e6184d30cbea123d2bcad9f4f8dec9bded4fccb62a。

mpv 默认使用 GPL 第 2 版或更新版本。本构建使用 [mpv 配置](https://github.com/shinchiro/mpv-winbuild-cmake/blob/75033c1e5b207aee88d0c44a5839331ba64dfb5d/packages/mpv.cmake) 和启用 --enable-gpl、--enable-version3 的 [FFmpeg 配置](https://github.com/shinchiro/mpv-winbuild-cmake/blob/75033c1e5b207aee88d0c44a5839331ba64dfb5d/packages/ffmpeg.cmake)，本组合按 GPL 第 3 版处理。FFmpeg 等库由该 DLL 内置，不需要启动任何其他播放器。API 头文件自身的宽松许可仅适用于相应头文件。

随附 [mpv 版权说明](mpv-Copyright.txt)、[mpv 原始 GPL 文本](mpv-LICENSE.txt)、[头文件许可](mpv-Headers.txt)、[FFmpeg 许可说明](FFmpeg-LICENSE.txt)、[LGPL 2.1](LGPL-2.1.txt) 和 [部分依赖的版权及专利声明](mpv-Components.txt)。依赖声明涵盖 libass、dav1d、libvpx、Opus、Vorbis、libjpeg-turbo、libwebp、AOM 等项目，部分按各项目上游分支获取。启用的确切组件、提交和补丁须以构建时记录核对。

## Windows 运行组件

- Microsoft Visual C++ 2022 v143 x64 运行库。Copyright © Microsoft Corporation. All rights reserved. 本次使用 VC 14.44 的 Microsoft.VC143.CRT 发行版组件，文件版本 14.44.35211.0。若包中带有 msvcp140、vcruntime140 等 DLL，原样适用微软许可。分发者须核对其 [Visual Studio 2022 授权与可分发文件清单](https://learn.microsoft.com/en-us/visualstudio/releases/2022/redistribution)。应用的 GPL 授权不另行授予微软运行库的复制权。
- Vulkan Loader 由 libmpv 导入，启动时需要 vulkan-1.dll。测试机版本为 1.4.341.0，文件版权标记为 Copyright (C) 2015-2026。若一并部署该版本，参见 [Khronos 源码 v1.4.341](https://github.com/KhronosGroup/Vulkan-Loader/tree/v1.4.341)、[上游许可](Vulkan-Loader.txt)、[Vulkan 头文件声明](Vulkan-Headers.txt)、[cJSON 许可](Vulkan-cJSON.txt) 与 [Apache 2.0](Apache-2.0.txt)。Loader 不包含显卡驱动。
- Windows、显卡驱动、系统字体及系统 UCRT 由操作系统或设备供应商提供。使用本项目的许可不会改变这些组件的授权。

## 再分发前需要完成的核对

本交付包含应用工程和上述许可证。它没有附上每个第三方二进制的完整对应源码及其构建快照，也没有核实分发者的微软产品授权。上游地址用于定位源码，部分仓库依赖会随分支变化。不能仅凭这些链接认定已满足再次分发二进制的全部条件。

1. 对照实际发布目录及 DLL 版本保留本目录和相关版权声明。确认 Visual C++ 运行库及 Vulkan Loader 的具体分发来源和权限。
2. 按 [GPL 第 3 版第 6 节](GPL-3.0-only.txt) 和 [LGPL 第 3 版第 4 节](LGPL-3.0-only.txt) 选择适用的提供方式。若从指定位置提供二进制下载，可在同处提供无需额外费用的相应源码。保留构建、安装、链接所需脚本和补丁，标明修改和日期。允许用户更换接口兼容的 Qt 库并调试修改。
3. 核对 libmpv 内嵌依赖的确切版本、编译参数、版权及专利声明，特别是 FFmpeg、着色器编译器和编解码库。若缺少预编译包的精确源码记录，公开分发前可改用自行固定提交、留存全部相应源码并验证过的构建。另按使用地区和用途核查编解码专利要求。
