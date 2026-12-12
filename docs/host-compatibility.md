# notepad-- 宿主兼容性

## 版本范围

插件 v0.3.1 适配 notepad-- 3.9.3 的主题、右键菜单和大文件预览行为，保留 3.8.3 作为回归基线。**在 Windows 版 notepad-- 3.9.3 中加载插件和同时使用两种预览仍待实机验证。**

| notepad-- 版本 | 核对范围 |
| --- | --- |
| [v3.8.3](https://gitee.com/cxasm/notepad--/releases/tag/v3.8.3) | 插件接口和编辑器行为的回归基线。Gitee 提交 `91105f68b74382128f3313ac5af8accdc77de918` |
| [v3.9.0](https://github.com/cxasm/notepad--/releases/tag/notepad-v3.9.0)、[v3.9.1](https://github.com/cxasm/notepad--/releases/tag/notepad-v3.9.1)、[v3.9.2](https://github.com/cxasm/notepad--/releases/tag/notepad-v3.9.2) | 核对三版 Windows 便携包的主题编号。另核对 3.9.1 和 3.9.2 的 Qt 运行库，均提供 v0.3.1 候选包 d9e7200 所需的 1,561 个符号 |
| [v3.9.3](https://gitee.com/cxasm/notepad--/releases/tag/v3.9.3) | 公开源码和 Windows x64 便携版静态核对。Gitee 提交 `21a8f73d2e5a8f0df1d9351d610a669c94d8a00b` |

核对源码时以 Gitee 的标签和提交为准。GitHub 镜像的 3.8.x 标签指向不同提交。核对运行库与主题时使用对应的 Windows 发行包，公开标签和实际发布程序有差异。

## notepad-- 3.9.3 的预览与插件

[3.9.2](https://github.com/cxasm/notepad--/releases/tag/notepad-v3.9.2) 增强了预览效果和菜单入口。[3.9.3](https://gitee.com/cxasm/notepad--/releases/tag/v3.9.3) 进一步调整窗口恢复、任务框、URL 显示和大文件限制。面向使用者的[功能对照表](../README.md#原生预览与插件功能对比)只比较 Markdown 预览本身。

### 菜单与渲染

- **宿主工具菜单**在公开源码中调用 `CCNotePad::slot_markdownPreview()`，从当前编辑器取全文，经 `MdRenderer::renderToHtml()` 转换，再由独立的 `MarkdownView::viewHtml()` 显示。窗口由主窗口持有。编辑器原有的右键入口仍调用 `ScintillaEditView::on_viewMarkdown()`。
- **插件侧栏**通过 Qt 无障碍接口读取编辑器缓冲区，再由只读的 `QTextEdit::setMarkdown()` 渲染。大纲、代码块操作和任务列表依赖 Qt 的标题、围栏与列表标记。v0.3.1 在编辑器右键菜单中单独添加“在侧边栏预览 Markdown”，保留原生命令及其连接。
- **Windows 发行包**另有 `slot_renderMarkdown`、`on_markdownToHtml` 和“Markdown 转 Html”命令文本，公开标签中没有对应的完整实现。原生窗口的刷新时机和 HTML 输出选项还需在 Windows 上核对。

### 主题与字体

根据 Windows [便携版主题样本](../tests/fixtures/host-theme-maps/)，3.8.3 及 3.9.0～3.9.2 使用 13 个主题编号，3.9.3 精简为 9 个。编号 0～3 的含义相同，4～8 已变化。沿用旧表会读取其他主题的字体配置，或退回默认字号。

| `skinid` | 3.8.3、3.9.0～3.9.2 | 3.9.3 |
| --- | --- | --- |
| 4 | Choco | Deep Black |
| 5 | DansLeRuSH-Dark | Monokai |
| 6 | Deep Black | One Dark |
| 7 | HotFudgeSundae | yellow rice |
| 8 | Monokai | bean green |

v0.3.1 用宿主主程序的文件版本选择主题表，不根据升级后残留的目录推断主题。如果版本未知或读取失败，只使用各版本含义相同的编号 0～3。其他编号回退到默认字体和 12 pt。主题编号只影响读取保存的 Markdown 字体和字号，插件的阅读配色由侧栏设置控制。

3.9.3 便携版随附的五份 Markdown 主题配置均使用 Courier New 12 pt。验证时可为 Monokai 和 One Dark 分别设置不同字号，保存并重开侧栏，在 100% 缩放下核对。

### 大文件

[宿主 3.9.3 的说明](https://gitee.com/cxasm/notepad--/releases/tag/v3.9.3)列出超过 10M 的 Markdown 文档不显示原生预览。插件直接读取缓冲区时有独立的保护机制。

- **首次加载**时，磁盘文件超过 10 MiB 或可读取的缓冲区计数超过 1,000 万个 Unicode 码点，v0.3.1 会暂停排版。点击“立即刷新”或导出时才会弹出确认框。确认后如无法直接读取源码，侧栏会提示失败，避免调用受宿主大小限制的预览槽。
- **后续自动刷新**会在文件达到 1 MiB、缓冲区达到 100 万个 Unicode 码点或最近一次完整渲染达到 750 ms 时暂停。用户仍可手动刷新。

### 2026-12-12 核对记录

| 项目 | 结果 | 范围 |
| --- | --- | --- |
| 宿主源码 | passed | 与 3.8.3 对比，`pluginGl.h`、`plugin.h`、`scintillaeditview.cpp/.h`、`markdownview.ui` 和 QScintilla 源码未变 |
| [3.9.3 便携版](https://github.com/cxasm/notepad--/releases/tag/notepad-v3.9.3)与[插件 v0.3.0 正式包](https://github.com/jiy29104983/markdownviewdd/releases/tag/v0.3.0) | passed | 两份 ZIP 的 SHA256 已核对。宿主随附的 Qt 5.15.2 x64 提供该版插件引用的全部 1,528 个 Qt 符号 |
| 3.9.3 便携版与[插件 v0.3.1 候选包 d9e7200](https://github.com/jiy29104983/markdownviewdd/actions/runs/48939152555) | passed | 已核对主程序文件版本 3.9.3.0、插件 x64 架构、两个入口和 Windows 版本查询接口。Qt5Widgets、Qt5Gui 和 Qt5Core 分别提供所需的 773、328 和 460 个符号 |
| Qt 控件与源码导航 | passed | Linux Qt 5.15.18 下使用相同 QScintilla 源码对应的控件，通过 42 项适配器检查和 13 个导航场景 |
| 插件 v0.3.1 在 Windows 版 notepad-- 3.9.3 的实际加载与交互 | not verified | 需核对中英文菜单、两种预览的独立开关、窗口恢复、主题字号和大文件提示 |

符号检查覆盖表中指定的两份 DLL。v0.3.1 的构建与测试情况见[测试指南](testing.md#v031-宿主兼容性回归)。

## 本地宿主源码

`notepad--/` 是已忽略的本地宿主源码参考目录，不属于本插件的提交内容。除非任务明确
要求修改宿主，否则不要编辑或提交其中内容。

重点参考文件：

- `notepad--/src/scintillaeditview.cpp`：编辑器、右键菜单以及
  `on_viewMarkdown()`、`on_updataMarkdown()` 的实现。
- `notepad--/src/markdownview.*`：宿主原生 Markdown 预览窗口。
- `notepad--/src/include/pluginGl.h` 与 `notepad--/src/plugin.h`：插件 ABI 和加载入口
  定义。

使用以下命令确认本地参考源码和预览调用：

```bash
git -C notepad-- describe --tags --exact-match HEAD
git -C notepad-- rev-parse HEAD
rg -n "on_viewMarkdown|on_updataMarkdown" notepad--/src
```

前两条命令的结果应与[版本范围](#版本范围)中待检查版本的标签和提交一致。核对 3.9.3 的原生工具菜单时，另查 `src/cceditor/ccnotepad.cpp` 中的 `slot_markdownPreview()` 和 `src/mdrenderer.*`。

## ABI 安全边界

`src/ndd_plugin_api.h`、`src/plugin_exports.cpp` 中的导出函数签名，以及对应的宿主
结构体和回调类型都属于 ABI 高风险区域。除非任务明确要求适配新的宿主版本，否则不要
改变字段顺序、字段类型、调用约定或导出签名。

notepad-- v3.8.3 会为每个 `CCNotePad` 窗口分别加载插件菜单并调用 `NDD_PROC_MAIN`。
插件因此按入口参数中的宿主窗口维护独立控制器，同一窗口重复调用时复用已有实例。快捷键
使用窗口作用域，添加编辑器右键命令时也必须核对所属顶层窗口。不能用进程级单例跨窗口共享
控制器或 Dock。

检查兼容性时，应逐项对照 Gitee 基线中的 `src/include/pluginGl.h` 和 `src/plugin.h`，
不能只比较名称或依赖宽泛的文本差异。组件关系、宿主调用方式和当前 ABI 设计说明见
[`architecture.md`](architecture.md)。

发布 DLL 还必须匹配宿主的 CPU 架构、MSVC 工具链和运行库、Qt 主次版本，以及插件
依赖的窗口对象名和元对象槽。当前目标为 x64、Qt 5.15.2 和 MSVC v142。

默认预览通过 Qt 无障碍文本接口读取源码，使用只读 `QTextEdit::setMarkdown()` 渲染，保留编辑器自身的 `textChanged()` 连接。普通文档首次无法读取源码时才使用宿主预览槽。若编辑器的原生预览已经打开，插件复制文档供侧栏使用。若需要由插件新建宿主视图，侧栏会嵌入该视图，之后原生右键命令可能复用它，宿主也可能自行逐键刷新。升级时应分别验证这些路径。

这些宿主专用约定集中在 `src/host_adapter.cpp`：`editTabWidget`、`filePath`、
`MarkdownViewClass`、`textEdit`、`on_viewMarkdown`、`on_updataMarkdown`，以及宿主原生
预览的连接和所有权协作。适配器还负责把 `editTabWidget::currentChanged` 和当前编辑器
滚动条的数值／范围变化转换为控制器事件；若未来宿主替换标签容器或编辑器不再继承
`QAbstractScrollArea`，低频轮询只能作为可见期间的兼容兜底，升级时必须补齐新的事件绑定。
控制器和 Dock 不应重新直接探测这些名称。升级宿主基线时优先修改
并验证默认适配器；适配器返回的失败原因必须保留到诊断记录，不能静默退回另一套状态来源。
缓存淘汰同样必须经过该适配器：notepad-- v3.8.3 的 `ScintillaEditView::m_markdownWin` 是
`QPointer<MarkdownView>`，因此受控 `deleteLater()` 后能够安全归零并在下次
`on_viewMarkdown()` 时重建。若未来宿主改为裸指针、共享所有权或不允许外部销毁预览，必须
重新实现并验证 `releasePreview()`，不能沿用当前淘汰假设。

## 验证与基线更新

兼容性结论应分别记录以下证据，不得互相替代：

- 宿主源码、结构体字段、回调签名和元对象槽的静态检查。
- Windows Release DLL 编译结果。
- 打包文件、CPU 架构和依赖检查。
- DLL 在目标 notepad-- x64 宿主中的实际加载和功能测试。

升级兼容性基线时，应重新核对官方 Gitee release、标签和提交，检查上述 ABI 与宿主调用
点，并同步更新本文件、README 中的运行环境说明及受影响的构建或发布文档。不能把仅有
静态检查或编译成功的版本记录为已经完成真实宿主兼容性验证。

## REQ-003 源码读取与标题源行定位

固定基线已包含 `QsciAccessibleScintillaBase`：其构造注册路径由 QScintilla 初始化，
提供 Qt `QAccessibleTextInterface`。插件经公共 Qt 接口读取当前缓冲区，调用
`ensureLineVisible(int)` 元对象槽，再用 `scrollToSubstring()` 和 `offsetAtPoint()` 定位。
`text()`、`SendScintilla()`、`setFirstVisibleLine()` 本身不是可直接 invokeMethod 的槽，
也不能假设宿主静态链接的 QScintilla C++ 符号可由插件导入。

该基线 `SciAccessibility.cpp` 中 `characterRect()` 把位置传入错误的 Scintilla 参数，
不能作为可靠坐标来源；当前适配器不使用该方法。接口缺失、字符计数不一致或反查失败时，
源码导航明确返回失败，保留预览内导航。源码目标被折叠隐藏时会展开必要的源码祖先，
这与大纲树不自动展开的交互约定分别处理。

`tests/host_capability/` 提供可选的真实 QScintilla 控件探针：主程序链接固定宿主库，
通过独立底层行号／坐标断言验证仅依赖 Qt 的动态模块。它不加入不具备宿主源码的云端
标准 CTest，也不能替代真实 notepad-- DLL 加载、DPI、事件时序及键鼠操作验证。
