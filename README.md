# YACReader Uni

YACReader Uni 是上游 YACReader 的 Windows x64 非官方分支。它保留上游原有的书库和阅读能力，重点补充漫画整理、阅读辅助和中文界面方面的功能。

**非官方版本。** 只支持 Windows 10/11 x64，只发布 Windows x64 版本，二进制没有代码签名；与上游作者无关，上游项目也不提供支持。可以和官方 YACReader 安装在同一台机器上，设置和书库数据各自独立。

## 本分支新增或增强的功能

### 书库管理

- **统一书库**：把多个已添加的书库合成一个入口，可按 All libraries 或 All directories 浏览；搜索、排序和文件夹面板共用同一套视图。
- **回收站**：删除的漫画移进书库自己的回收站，保留元数据和封面，可以恢复或彻底删除；回收站页面的右键菜单可以把待处理漫画移入系统回收站或永久删除；也可以把删除策略改为系统回收站。
- **阅读器设置**：在书库的「选项」里直接修改阅读器的 OCR、随机漫画与显示、跨页拼接、条漫处理和常用阅读偏好，无需先打开阅读器。
- **书库类型**：给书库、文件夹或单本漫画指定阅读类型（漫画、日漫、西式漫画、条漫、四格），打开时自动套用对应的阅读方式。
- **缺失漫画处理**：点击文件已不在的漫画时给出提示，可以选择更新文件夹、更新书库，或者暂时忽略。
- **在书库中定位**：在阅读器里右键选择 Locate in library，书库窗口会切到对应书库并选中这本漫画。

### 阅读

- **条漫切分**：自动按画面把长条切成页；处理模式里可以手动增删切分线、合并或丢弃片段、调整方向，并支持撤销和重做。
- **页面切分**：在普通页面上画入点/出点，预览后存成新文件；支持成对页面和撤销。
- **跨页拼接**：自动检测扫描时被切成两半的跨页，也可以手动纠正配对、调整灵敏度，再合成一页。
- **对照阅读**：两本漫画并排阅读，支持联动翻页、交换左右、叠加对比和独立工具面板。
- **重复页检测**：在对照视图里扫描两本漫画的重复页，列出成对页面和差异；可以按键标记保留或删除的页面，预览合并顺序并导出标记页。
- **OCR 注记**：框选页面文字识别，翻页后在页边显示注记。
- **随机漫画**：在阅读器里随机跳到当前列表中的另一本漫画，按阅读状态加权，支持最近更新加权、历史记录和均匀模式。
- **页面信息与跳页**：角落显示当前页码和页面文件信息；`G` 打开跳页窗口，并记住上次的输入。
- **浮动工具面板**：阅读器的工具窗口可以拖动、折叠、贴边，位置和大小会被记住。

### 其他

- 简体中文、繁体中文（TW/HK）随新增功能同步维护。
- 关于对话框（F1）的 **Features** 页列出阅读器功能和当前快捷键。
- 「关于」和「选项」里的检查更新：只查询公开发布源并在浏览器打开发布页面，不自动下载或安装。

## 沿用上游的功能

上游 YACReader 原有的书库和阅读能力都保留，主要包括：

- **阅读器**：常见漫画压缩包、PDF 和图片文件夹阅读；单页/双页、日漫模式、连续滚动、适合宽度/高度/整页、缩放、旋转、自动滚动、全屏、书签和阅读历史。
- **书库**：多书库管理、文件夹浏览、搜索、排序、标签、阅读列表、阅读进度、元数据编辑（Comic Vine）等。
- **其他**：主题和书库服务器等上游组件。

## 和官方版一起安装

| 项目 | YACReader Uni |
| --- | --- |
| 安装包 | `YACReaderUni-v<version>-upstream-<upstream>.<build>-winx64-7z-qt6.exe` |
| 便携包 | `YACReaderUni-<version>-upstream-<upstream>-winx64-portable.zip`（解压后是单个 `YACReader Uni\` 文件夹） |
| 阅读器设置 | `%LOCALAPPDATA%\YACReader\YACReaderUni` |
| 书库程序设置 | `%LOCALAPPDATA%\YACReader\YACReaderLibraryUni` |
| 共享设置 | `%LOCALAPPDATA%\YACReaderUni`（删除策略、插件、随机漫画历史等） |
| 书库数据 | `<library>/.yacreaderunilibrary/`（数据库、封面、回收站、备份） |
| 文件关联 | 不注册 `.cbz` / `.cbr`，官方版可以继续作为默认打开方式 |
| 系统要求 | Windows 10/11 x64；安装包会装 VC++ 运行库，便携包需要机器上已有 |

第一次加入一个只含官方 `.yacreaderlibrary` 的书库时，Uni 会询问是否复制一份到 `.yacreaderunilibrary`；复制后原库不动，官方版仍可继续使用。

便携包解压后是单个 `YACReader Uni` 文件夹，直接运行其中的 `YACReaderLibrary.exe` 或 `YACReader.exe`。升级时先退出程序，再用新版本替换整个文件夹；设置和书库列表在 `%LOCALAPPDATA%`，书库数据在书库目录的 `.yacreaderunilibrary` 中，不会随程序文件夹替换而丢失。

## 从源码构建

需要 Windows 10/11、MSVC 2022、Qt 6.9+（CI 使用 Qt 6.9.3）、CMake 和 Ninja；请在 VS 2022 开发者命令行中执行（或先运行 `vcvars64.bat`）。7zip 解压后端和 pdfium 是默认配置，依赖二进制已经在仓库里。

```bat
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DDECOMPRESSION_BACKEND=7zip -DPDF_BACKEND=pdfium ^
  -DCMAKE_PREFIX_PATH=<Qt6>
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

`build\bin` 里的程序需要 Qt 的 `bin` 目录和 `dependencies\pdfium\win\x64` 在 `PATH` 上。更完整的构建、测试和打包说明见 [INSTALL.md](./INSTALL.md)，开发约定见 [AGENTS.md](./AGENTS.md)。`INSTALL.md` 来自上游，若与本文或 `CMakeLists.txt` 冲突，以后两者为准。

## 版本与发布

- 版本号来自根目录的 [VERSION](./VERSION)，当前集成的上游版本号来自 [UPSTREAM_VERSION](./UPSTREAM_VERSION)。软件内显示和发布包名使用 `<version>-upstream-<upstream>`，例如 `10.7.2-upstream-10.6.0`；Git 标签和 `CHANGELOG.md` 章节仍使用纯数字的 `<version>`。
- 发布的是 Windows x64 版本（安装包和便携包），没有代码签名。Windows SmartScreen 可能提示“Windows 已保护你的电脑”，选择“更多信息 → 仍要运行”。

## 许可

YACReader Uni 和上游一样按 GPLv3 发布，见 [COPYING.txt](./COPYING.txt)。上游作者和贡献者见下方原样复制的 README；本分支的修改同样按 GPLv3 提供。

---

## 上游 README（原样复制）

> **以下内容原样复制自上游 YACReader 的 `README.md`，未作改写。** 它描述的是上游项目本身：其中的下载链接、徽章、联系方式、捐助、贡献方式和开发说明都属于上游，而不是本分支。因为是纯复制，部分内容可能与实际情况不符（例如构建步骤、平台支持或功能列表）。本分支的说明以上半部分为准。

<!-- 上游原文开始：同步上游时整段替换，不要修改。 -->

| Build | Master | Develop |
|---|---|---|
|Code Validation |[![Build Status](https://dev.azure.com/luisangelsm/YACReader/_apis/build/status/YACReader.yacreader?branchName=master&jobName=CodeFormatValidation)](https://dev.azure.com/luisangelsm/YACReader/_build/latest?definitionId=1&branchName=master)|[![Build Status](https://dev.azure.com/luisangelsm/YACReader/_apis/build/status/YACReader.yacreader?branchName=develop&jobName=CodeFormatValidation)](https://dev.azure.com/luisangelsm/YACReader/_build/latest?definitionId=1&branchName=develop)|
|Linux | [![Build Status](https://dev.azure.com/luisangelsm/YACReader/_apis/build/status/YACReader.yacreader?branchName=master&jobName=Linux)](https://dev.azure.com/luisangelsm/YACReader/_build/latest?definitionId=1&branchName=master) | [![Build Status](https://dev.azure.com/luisangelsm/YACReader/_apis/build/status/YACReader.yacreader?branchName=develop&jobName=Linux)](https://dev.azure.com/luisangelsm/YACReader/_build/latest?definitionId=1&branchName=develop)|
|Windows x86| [![Build Status](https://dev.azure.com/luisangelsm/YACReader/_apis/build/status/YACReader.yacreader?branchName=master&jobName=Windows_x86)](https://dev.azure.com/luisangelsm/YACReader/_build/latest?definitionId=1&branchName=master)|[![Build Status](https://dev.azure.com/luisangelsm/YACReader/_apis/build/status/YACReader.yacreader?branchName=develop&jobName=Windows_x86)](https://dev.azure.com/luisangelsm/YACReader/_build/latest?definitionId=1&branchName=develop)|
|Windows x64| [![Build Status](https://dev.azure.com/luisangelsm/YACReader/_apis/build/status/YACReader.yacreader?branchName=master&jobName=Windows_x64)](https://dev.azure.com/luisangelsm/YACReader/_build/latest?definitionId=1&branchName=master)|[![Build Status](https://dev.azure.com/luisangelsm/YACReader/_apis/build/status/YACReader.yacreader?branchName=develop&jobName=Windows_x64)](https://dev.azure.com/luisangelsm/YACReader/_build/latest?definitionId=1&branchName=develop)|
|MacOS | [![Build Status](https://dev.azure.com/luisangelsm/YACReader/_apis/build/status/YACReader.yacreader?branchName=master&jobName=MacOS)](https://dev.azure.com/luisangelsm/YACReader/_build/latest?definitionId=1&branchName=master) | [![Build Status](https://dev.azure.com/luisangelsm/YACReader/_apis/build/status/YACReader.yacreader?branchName=develop&jobName=MacOS)](https://dev.azure.com/luisangelsm/YACReader/_build/latest?definitionId=1&branchName=develop)|
|Publish Build||[![Build Status](https://dev.azure.com/luisangelsm/YACReader/_apis/build/status/YACReader.yacreader?branchName=develop&jobName=PublishDevBuilds)](https://dev.azure.com/luisangelsm/YACReader/_build/latest?definitionId=1&branchName=develop)|

# YACReader

"Yet another comic reader"

## License
This software has been developed by Luis Ángel San Martín Rodríguez
(luisangelsm@gmail.com) under GPL v3 license
(see [COPYING.txt](./COPYING.txt)).

## Getting YACReader

### Official releases:
[https://github.com/YACReader/yacreader/releases](https://github.com/YACReader/yacreader/releases)

[<img src="https://flathub.org/assets/badges/flathub-badge-en.png" width="100"/>](https://flathub.org/apps/details/com.yacreader.YACReader)

### As a package:

[![Packaging status](https://repology.org/badge/vertical-allrepos/yacreader.svg)](https://repology.org/metapackage/yacreader)

### From OBS build service:

### Building from source:

See [INSTALL.md](./INSTALL.md)

## Contact
- Project home page : www.yacreader.com
- e-mail:
   - info@yacreader.com
   - support@yacreader.com
- Social:
   - Facebook  - http://www.facebook.com/YACReader
   - Twitter   - https://twitter.com/yacreader
   - YouTube   - https://www.youtube.com/user/yacreader
   - Instagram - https://www.instagram.com/yacreader/

If you need help or have any suggestion, please, send me an e-mail.

## Contributing
If you are interested in contributing to the project *the first step should be to contact me* so we can plan together the best approach, you can send an e-mail, joing the [Discord](https://discord.com/invite/dA5xABa85j) server or just open an issue in this repo. For tiny bug fixes it is usually ok to open a PR directly.

Contributions are not restricted to coding; you can help the project by bringing new UI/UX ideas, designing new assets, writing manuals or tutorials, translating the apps, etc. If you are interested in DevOps, YACReader uses Azure Pipelines for CI/CD, any improvements in that area are welcome. Testing pre-releases is also really appreciated.

### AI Usage
If you can't do it yourself please don't open PRs based on ideas developed using AI. If you are a software engineer it's ok to use AI as long as you know what you are doing, understanding and reviewing agent generated code before opening a PR is a must. Code that just works won't be enough to ensure I'll accept your contribution.

#### Dev Setup
YACReader is developed in *C++/Qt* and built with *CMake*. You need a *C++20* compiler and *Qt 6.9+*. In *Windows* I use *Visual Studio 2022* and in *macOS* I use Xcode, but I do all the coding using *QtCreator*.

The repo includes binaries for the dependencies needed for *Windows* (MSVC compiler) and *macOS* (clang). The *7zip* decompression backend source is downloaded automatically by CMake during configuration.

To build:
```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

See [INSTALL.md](./INSTALL.md) for detailed build options.

##### Running and debugging
YACReader needs to find its dependencies at runtime, make sure that *Qt* binaries are in your *PATH* and the third-party binaries are next to the executable. The best way to make sure you have all the third-party binaries in place is to check YACReader installation and copy the binaries in your output folder.

#### Code Format
YACReader uses `clang-format` to ensure a common style and avoid deviances from it. CI checks this and will fail if the correct format is not used. `clang-format` needs to be called recursively in all the folders because some of them have their own `.clang-format` file, mainly to exclude changing the format in third-party libraries which are included in the source code. I recommend configuring your development tools to use `clang-format`, you can try to use it manually, but please, do it always before committing changes. I recommend using QtCreator configured properly, you can find a tutorial [here]( https://www.vikingsoftware.com/using-clang-format-with-qtcreator/).

#### CI/CD
Any PR will be validated through CI, and it will not be merged if CI fails.

#### Pull Requests
The base and target branch for any PR should always be `develop`.

## Donations
YACReader is free but it needs money to keep being alive, so please, if you like YACReader, visit the home page and make a donation.

## Hacktoberfest
If you are interested in YACReader, please contact me so we can discuss your next steps.

## Sponsors 
Free code signing on Windows provided by [SignPath.io](https://signpath.io/), certificate by [SignPath Foundation](https://signpath.org/)
