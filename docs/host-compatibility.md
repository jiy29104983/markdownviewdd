# notepad-- 宿主兼容性

## 兼容性基线

截至 2026 年 9 月 4 日，本插件兼容性基线为 notepad-- `v3.8.3`，固定提交为
`91105f68b74382128f3313ac5af8accdc77de918`。该版本于 2026 年 8 月 5 日作为预览
release 发布；截至同一日期，`v3.8.2` 是 notepad-- 的最新稳定版。

宿主源码以自主发布仓库 Gitee 的标签和提交为准。GitHub 镜像的 3.8.x 标签未同步到
相同提交，不应作为本插件的兼容性基线。上述记录是带日期的已验证基线，不代表未来
一直是 notepad-- 的最新版本。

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

前两条命令应分别返回 `v3.8.3` 和
`91105f68b74382128f3313ac5af8accdc77de918`。

## ABI 安全边界

`src/ndd_plugin_api.h`、`src/plugin_exports.cpp` 中的导出函数签名，以及对应的宿主
结构体和回调类型都属于 ABI 高风险区域。除非任务明确要求适配新的宿主版本，否则不要
改变字段顺序、字段类型、调用约定或导出签名。

notepad-- v3.8.3 会为每个 `CCNotePad` 窗口分别加载插件菜单并调用 `NDD_PROC_MAIN`。
插件因此按入口参数中的宿主窗口维护独立控制器，同一窗口重复调用时复用已有实例；快捷键
使用窗口作用域，编辑器右键菜单桥接也必须核对所属顶层窗口。不能用进程级单例跨窗口共享
控制器或 Dock。

检查兼容性时，应逐项对照 Gitee 基线中的 `src/include/pluginGl.h` 和 `src/plugin.h`，
不能只比较名称或依赖宽泛的文本差异。组件关系、宿主调用方式和当前 ABI 设计说明见
[`architecture.md`](architecture.md)。

发布 DLL 还必须匹配宿主的 CPU 架构、MSVC 工具链和运行库、Qt 主次版本，以及插件
依赖的窗口对象名和元对象槽。当前目标为 x64、Qt 5.15.2 和 MSVC v142。

默认预览通过 Qt 无障碍文本接口读取源码，使用只读 `QTextEdit::setMarkdown()` 渲染，保留编辑器自身的 `textChanged()` 连接。首次无法读取源码时才使用宿主预览槽。在这种回退环境中，宿主可能会自行逐键刷新。升级时应分别验证两条路径。

Windows 便携版 3.8.3 和 3.9.0 的字体主题编号以 [发布包样本](../tests/fixtures/host-theme-maps/) 为准。两份样本均覆盖 0～12，编号 8 对应 Monokai。3.9.0 的样本只用于主题映射测试，完整宿主的兼容性基线仍为 3.8.3。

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
