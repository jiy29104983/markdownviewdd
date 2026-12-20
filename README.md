# markdownview--

**在 notepad-- 中，一边写 Markdown，一边看预览。**

在 [notepad--](https://gitee.com/cxasm/notepad--) 中打开 Markdown 文件，按 **`Ctrl+Shift+M`** 就可以在侧栏查看排版效果。点击大纲跳转到章节，选中预览文字按 `Ctrl+F` 查找，写完后可以导出带图片的 HTML。

[下载 Windows x64 插件](https://github.com/jiy29104983/markdownviewdd/releases/latest) · [v0.3.1 版本说明](docs/releases/v0.3.1.md) · [使用指南](docs/usage.md) · [问题反馈](https://github.com/jiy29104983/markdownviewdd/issues)

## 原生预览与插件功能对比

临时查看 Markdown 排版，可以直接用 notepad-- 的 **工具 → Markdown 预览**。如果经常边写边看、对照源码或在长文中查找代码，可以用插件把预览停靠在编辑区旁边。

| 功能 | notepad-- 3.9.3 原生预览 | markdownview-- 插件 |
| --- | --- | --- |
| 基础排版 | 标题、列表、引用、表格、任务列表、图片和链接 | 支持相同的基础语法 |
| 预览窗口 | 独立窗口 | 左右停靠的侧栏，也可浮动成独立窗口 |
| 刷新与滚动 | 公开源码中的右键预览随编辑更新。刷新模式切换和双向滚动未确认 | 自动／手动刷新，编辑区与预览按滚动比例双向同步 |
| 章节导航 | 未确认 | 筛选标题大纲、跟踪当前章节、复制标题链接，能匹配源码时同步跳转 |
| 预览内查找 | 未确认 | `Ctrl+F` 查找，显示匹配数量和命中分布，跳转时自动展开折叠代码 |
| 代码块 | 显示代码，未确认语法高亮和逐块操作 | 常用语言语法高亮、可选行号，逐块折叠和完整复制 |
| GitHub 风格提醒 | 未确认 | 用图标和颜色区分 Note、Tip、Important、Warning、Caution |
| 阅读配色 | 适配明暗主题 | 跟随宿主、纸白、深色、暖纸，可单独调整字体、行距和正文宽度 |
| 专注阅读与统计 | 未确认 | 收起大纲和底栏，显示阅读进度，常规模式还提供字数和预计阅读时间 |
| 图片与表格操作 | 未确认 | 独立查看和缩放原图，打开固定表头的表格窗口，复制 TSV |
| 导出 HTML | Windows 发行包中可见“Markdown 转 Html”命令，具体选项未确认 | 可嵌入文档目录内图片、全部本地图片，或只保留链接 |
| 大文件 | 官方说明中超过 10M 的文件不显示预览 | 达到 1 MiB 或 100 万字符时暂停后续自动刷新。v0.3.1 起，超过 10 MiB 或 1,000 万字符时可确认后加载 |

“未确认”表示[官方说明](https://gitee.com/cxasm/notepad--/releases/tag/v3.9.3)、公开源码和 Windows 发行包提供的信息不足以判断该功能。表格只比较预览功能，不包含编辑器本身的查找和语法高亮。

**v0.3.1 适配了 notepad-- 3.9.3 的主题字体设置。** 编辑器右键菜单保留原生预览命令，另有“在侧边栏预览 Markdown”可直接打开插件。详见[宿主兼容性说明](docs/host-compatibility.md)。

[![左侧编辑一篇介绍阅读时长计算的 Markdown，右侧显示标题大纲、带页头的 Python 代码块与表格](docs/images/markdown-preview.png)](docs/images/markdown-preview.png)

*截图使用 v0.3.0 插件和 Qt／QScintilla 测试窗口，开启了无衬线阅读字体。点击可查看原图。Windows 下的字体和控件外观取决于宿主主题。*

## 安装与开始使用

支持 `.md`、`.markdown`、`.mdown`、`.mkd`、`.mkdn` 和 `.mdwn` 文件。

### 运行要求

| 项目 | 要求 |
| --- | --- |
| 编辑器 | notepad-- 插件版，x64。回归基线为 v3.8.3，v3.9.3 的适配范围见[宿主兼容性](docs/host-compatibility.md) |
| 操作系统 | Windows 10、Windows 11，或带桌面体验的 Windows Server 2016 |
| 运行库 | 使用 notepad-- 安装目录自带的 Qt 5.15.2，无需另行安装 Qt 开发环境 |

### 安装插件

1. 前往 [Releases](https://github.com/jiy29104983/markdownviewdd/releases)，下载 Windows x64 的 ZIP 发布包。
2. 关闭 notepad--，解压发布包。
3. 将包内的 `plugin/markdownviewdd.dll` 复制到 `Notepad--.exe` 同级的 `plugin` 目录；若旧版本留下了 `markdownview.dll`，请先移除该旧文件。
4. 重新启动 notepad--，打开一个 Markdown 文件。
5. 按 `Ctrl+Shift+M`，或选择 **插件 → Markdown 预览 → 显示预览**，打开预览侧栏。

安装后的目录结构如下：

```text
Notepad--/
├── Notepad--.exe
└── plugin/
    └── markdownviewdd.dll
```

发布包同时提供 SHA256 校验文件，校验方法见[版本说明](docs/releases/v0.3.1.md)。图片与完整文档可在[项目主页](https://github.com/jiy29104983/markdownviewdd#readme)在线查看。

## 社区

- [LINUX DO - 新的理想型社区](https://linux.do/)

## 常用操作

从 **插件 → Markdown 预览** 打开主菜单。侧栏右上角的**设置**按钮可以调整阅读排版、切换大纲位置和导出 HTML。

| 插件菜单 | 侧栏设置 |
| :---: | :---: |
| [![插件菜单中的刷新模式、查找、同步滚动和导出命令](docs/images/markdown-preview-menu.png)](docs/images/markdown-preview-menu.png) | [![侧栏的阅读配色、专注阅读、大纲、正文排版和代码块设置](docs/images/markdown-preview-settings.png)](docs/images/markdown-preview-settings.png) |

| 操作 | 使用方式 |
| --- | --- |
| 显示／隐藏预览 | `Ctrl+Shift+M`，或插件菜单中的“显示预览” |
| 从编辑区打开预览 | 右键菜单中的“在侧边栏预览 Markdown” |
| 刷新内容 | 工具栏刷新按钮，或插件菜单中的“立即刷新” |
| 切换自动／手动刷新 | 工具栏的刷新模式菜单，或插件菜单中的“刷新模式” |
| 定位章节 | 点击大纲标题，或用方向键选择后按 `Enter` |
| 复制标题链接 | 鼠标移到正文标题上，点击右侧的链接图标 |
| 查找预览内容 | 在预览内按 `Ctrl+F`，用 `F3`／`Shift+F3` 前后跳转，`Esc` 关闭 |
| 复制完整代码块 | 点击该块右上角的复制按钮，或在代码内右键选择“复制完整代码块” |
| 折叠或展开代码块 | 点击该块左上角的折叠按钮，或在代码内右键选择相应命令 |
| 查看原图或表格 | 鼠标移到图片或表格上点击工具按钮，或使用右键菜单 |
| 专注阅读 | 选择“设置 → 专注阅读”，点击“退出专注”或在预览内按 `Esc` 返回 |
| 调整预览字号 | `Ctrl` + 滚轮或 `Ctrl++`／`Ctrl+-` 缩放，点击底栏百分比或按 `Ctrl+0` 重置 |
| 导出 HTML | 插件菜单中的“导出 HTML” |

<details>
<summary>查看深色、暖纸和代码块折叠示例</summary>

在“设置 → 阅读配色”切换主题。预览配色只影响插件。

| 深色 | 暖纸 |
| :---: | :---: |
| [![深色模式](docs/images/markdown-preview-dark.png)](docs/images/markdown-preview-dark.png) | [![暖纸模式](docs/images/markdown-preview-warm.png)](docs/images/markdown-preview-warm.png) |

打开“设置 → 代码块 → 显示行号”可核对代码行。每个代码块都可以独立折叠。点击任意一块右上角的复制按钮，即可复制该块的完整内容，包括已折叠的行。

[![同一篇文档中的多个代码块，各自显示语言、折叠状态和复制按钮](docs/images/markdown-preview-code.png)](docs/images/markdown-preview-code.png)

</details>

<details>
<summary>查看提醒、任务列表和标题链接</summary>

引用以 `[!NOTE]`、`[!TIP]`、`[!IMPORTANT]`、`[!WARNING]` 或 `[!CAUTION]` 开头时，会显示对应的图标和颜色。任务框反映源码中的勾选状态。鼠标移到标题上可以复制页内链接。

[![纸白主题中的五种提醒、任务框和标题链接](docs/images/markdown-preview-alerts.png)](docs/images/markdown-preview-alerts.png)

</details>

<details>
<summary>查看预览内查找示例</summary>

选中“阅读时长”后按 `Ctrl+F`，搜索栏会自动带入选中的文字。图中共找到 3 处，当前停在第 1 处。查找高亮不会写入导出的 HTML。

[![查找栏显示 1/3，标题和表格内的“阅读时长”均有高亮](docs/images/markdown-preview-search.png)](docs/images/markdown-preview-search.png)

</details>

刷新模式、同步滚动、停靠位置、大纲布局和排版偏好会跨重启保留。临时缩放在重启后恢复为 100%。更多操作见[使用指南](docs/usage.md)。

## 兼容性与限制

- 预览沿用 Qt 5.15 的 Markdown 渲染，不支持 Mermaid、数学公式、JavaScript 和复杂网页样式。
- 连续滚动同步按两侧滚动位置的比例估算；复杂标题可能只支持在预览内定位。
- 大文件或渲染较慢时，插件会暂停后续自动刷新，可通过“立即刷新”更新内容。
- 尚未刷新的预览仍可阅读、查找和复制；同步滚动会等待刷新成功后恢复。
- HTML 导出默认嵌入文档目录及子目录下的图片。单图上限 8 MiB，累计上限 32 MiB。可在保存时选择全部本地图片或只保留链接。

## 从源码构建

准备以下 Windows 构建环境：

- Visual Studio 2019 或 Build Tools 2019，安装 **MSVC v142 x64** 工具集。
- **Qt 5.15.2 `msvc2019_64`**（含 Qt Test 模块）。
- **CMake 3.16+**。

下载源码后，在仓库根目录运行 `build-windows.bat`。脚本默认使用 `C:\Qt\5.15.2\msvc2019_64`；也可以在 PowerShell 中指定 Qt 路径：

```powershell
.\scripts\build-windows.ps1 -QtRoot "D:\Qt\5.15.2\msvc2019_64"
```

构建产物为 `build\plugin\markdownviewdd.dll`，按上文步骤安装即可。手动 CMake、qmake 和 Visual Studio 2022 的构建方法见[构建指南](docs/building.md)。

## 参与贡献

欢迎通过 [Issues](https://github.com/jiy29104983/markdownviewdd/issues) 提交问题和建议，或通过 Pull Request 改进代码与文档。反馈问题时，请附上插件版本、notepad-- 版本、Windows 版本和复现步骤；涉及显示问题时，可附上截图和最小 Markdown 示例。

| 文档 | 内容 |
| --- | --- |
| [使用指南](docs/usage.md) | 刷新模式、大纲、搜索、代码块、字体与 HTML 导出 |
| [构建指南](docs/building.md) | Windows 构建依赖、脚本与手动构建命令 |
| [架构说明](docs/architecture.md) | 插件结构与宿主集成方式 |
| [测试指南](docs/testing.md) | 回归测试命令与真实宿主检查步骤 |
| [宿主兼容性](docs/host-compatibility.md) | 适配版本与接口约束 |
| [发布指南](docs/releasing.md) | GitHub Actions 构建、打包与发布流程 |

提交功能修改前，请运行[测试指南](docs/testing.md)中的相关检查，并在目标 notepad-- 版本中验证实际效果。

## 许可证

本项目的原创内容采用 [MIT + NO CLAUDE License（MITNC-1.0）](LICENSE)。
这份源码可用许可证允许商业使用，但不向 Anthropic 及第 2 条列出的其他对象授权，因此不符合 OSI 的开源定义。

分发副本时须保留版权声明、许可声明和第 2 条。再许可和衍生作品也须遵守第 2 条。

此前发布的版本仍适用各自随附的许可证。notepad--、Qt 及其他第三方内容的许可条款不变。

感谢 [notepad--](https://gitee.com/cxasm/notepad--) 提供编辑器与原生 Markdown 渲染能力。
