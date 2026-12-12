# v0.2.12 发布前验证记录

2026 年 12 月 12 日核对了 [候选提交 `3a3adc5`](https://github.com/jiy29104983/markdownviewdd/commit/3a3adc54a8b50fc17be8b64f704ee67a1cd406e1) 和 [Windows 构建记录](https://github.com/jiy29104983/markdownviewdd/actions/runs/48921192400)。

| 验证项 | 结果 | 范围 |
| --- | --- | --- |
| 版本与文档 | passed | CMake、qmake、插件元数据均为 0.2.12。已核对 README、发布说明、四张截图的仓库对象和页面内的本地链接 |
| Qt 回归测试 | passed | Windows x64 与 Linux ARM64 各 9 组、319 个测试用例，均无失败或跳过。统计不含每组的初始化和清理 |
| 编辑器控件 | passed | 固定版本 QScintilla 源码导航 13 个场景、渲染与编辑回调 42 项检查。另以 96、100、120、144、192 DPI 检查阅读限宽、图片适配和滚动条稳定性 |
| Windows Release 编译 | passed | GitHub Actions Windows Server 2022、Qt 5.15.2、Visual Studio 2022、MSVC v142，目标 x64 |
| 发布脚本 | passed | 本地和 Windows 工作流内的离线发布测试 |
| 候选包校验 | passed | 已下载并核对 GitHub Artifact 和内层 ZIP 的 SHA256。核对 README、许可证、DLL 的 PE32+ AMD64 格式及插件入口 |
| 真实宿主 | passed | 维护者确认已在真实 Windows 版 notepad-- 中手测通过。各专项测试的范围以上述自动化记录为准 |

## 候选包

`markdownviewdd-v0.2.12-windows-x64-3a3adc5.zip` 的 SHA256 为

```text
efe74a4f8601f374d72815e58095722b9c8a20cf790c15698ff30cca778b472d
```

ZIP 包含 `plugin/markdownviewdd.dll`（455,680 字节）、`README.md` 和 `LICENSE`。标签工作流会重新构建并打包。校验公开发布包时，请使用[正式发布页](https://github.com/jiy29104983/markdownviewdd/releases/tag/v0.2.12)所附的同名 `.zip.sha256` 文件。
