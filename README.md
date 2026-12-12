# markdownview--

**在 notepad-- 中，一边写 Markdown，一边看预览。**

在 [notepad--](https://gitee.com/cxasm/notepad--) 中打开 Markdown 文件，按 **`Ctrl+Shift+M`** 就可以在侧栏查看排版效果。点击大纲跳转到章节，选中预览文字按 `Ctrl+F` 查找，写完后可以导出带图片的 HTML。

[下载 Windows x64 插件](https://github.com/jiy29104983/markdownviewdd/releases/latest) · [v0.2.12 版本说明](docs/releases/v0.2.12.md) · [使用指南](docs/usage.md) · [问题反馈](https://github.com/jiy29104983/markdownviewdd/issues)

[![左侧编辑一篇介绍阅读时长计算的 Markdown，右侧显示标题大纲、Python 代码复制按钮和表格](docs/images/markdown-preview.png)](docs/images/markdown-preview.png)

*图为 v0.2.12 插件在 Qt 与 QScintilla 测试窗口中的实际界面。点击查看原图。Windows 下的字体和控件外观取决于宿主主题。*

## 功能亮点

- **边写边看**。输入停顿后自动更新，切换到手动模式可以继续阅读上一次预览。侧栏支持左右停靠和浮动。
- **阅读长文**。按关键词筛选大纲，展开或折叠章节。阅读时可同步滚动两侧内容，也可以独立浏览。
- **查找与复制**。预览内查找会高亮匹配项并显示计数。代码块右上角可一键复制，自动换行不改变复制内容。
- **调整排版**。跟随宿主明暗配色和已保存的 Markdown 字体，也可以选用无衬线字体、舒适行距、标题缩进和阅读限宽。
- **导出 HTML**。默认嵌入文档目录和子目录中的图片。若文档引用了其他目录的图片，在保存窗口的“文件类型”中选择“嵌入全部本地图片”。

支持 `.md`、`.markdown`、`.mdown`、`.mkd`、`.mkdn` 和 `.mdwn` 文件。

## 安装与开始使用

### 运行要求

| 项目 | 要求 |
| --- | --- |
| 编辑器 | notepad-- v3.8.3 插件版，x64 |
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

发布包同时提供 SHA256 校验文件，校验方法见[版本说明](docs/releases/v0.2.12.md)。图片与完整文档可在[项目主页](https://github.com/jiy29104983/markdownviewdd#readme)在线查看。

## 常用操作

从 **插件 → Markdown 预览** 打开主菜单。侧栏右上角的**设置**按钮可以调整阅读排版、切换大纲位置和导出 HTML。

| 插件菜单 | 侧栏设置 |
| :---: | :---: |
| [![插件菜单中的刷新模式、查找、同步滚动和导出命令](docs/images/markdown-preview-menu.png)](docs/images/markdown-preview-menu.png) | [![侧栏设置中的大纲位置和五项阅读选项](docs/images/markdown-preview-settings.png)](docs/images/markdown-preview-settings.png) |

| 操作 | 使用方式 |
| --- | --- |
| 显示／隐藏预览 | `Ctrl+Shift+M`，或插件菜单中的“显示预览” |
| 从编辑区打开预览 | 右键菜单中的“在侧边栏预览 Markdown” |
| 刷新内容 | 工具栏刷新按钮，或插件菜单中的“立即刷新” |
| 切换自动／手动刷新 | 工具栏的刷新模式菜单，或插件菜单中的“刷新模式” |
| 定位章节 | 点击大纲标题，或用方向键选择后按 `Enter` |
| 查找预览内容 | 在预览内按 `Ctrl+F`，用 `F3`／`Shift+F3` 前后跳转，`Esc` 关闭 |
| 复制代码块 | 点击代码块右上角的复制按钮，或在代码内使用右键菜单 |
| 调整预览字号 | `Ctrl` + 滚轮或 `Ctrl++`／`Ctrl+-` 缩放，点击底栏百分比或按 `Ctrl+0` 重置 |
| 导出 HTML | 插件菜单中的“导出 HTML” |

<details>
<summary>查看预览内查找示例</summary>

选中“阅读时长”后按 `Ctrl+F`，搜索栏会自动带入选中的文字。图中共找到 3 处，当前停在第 1 处。查找高亮不会写入导出的 HTML。

[![查找栏显示 1/3，标题和表格内的“阅读时长”均有高亮](docs/images/markdown-preview-search.png)](docs/images/markdown-preview-search.png)

</details>

刷新模式、同步滚动、停靠位置、大纲布局和排版偏好会跨重启保留。临时缩放在重启后恢复为 100%。更多操作见[使用指南](docs/usage.md)。

## 兼容性与限制

- 当前适配基线为 **notepad-- v3.8.3 x64**；其他版本的兼容性请参阅[宿主兼容性说明](docs/host-compatibility.md)。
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

本项目采用 [GNU GPL v3.0 or later](LICENSE) 许可。感谢 [notepad--](https://gitee.com/cxasm/notepad--) 提供编辑器与原生 Markdown 渲染能力。
