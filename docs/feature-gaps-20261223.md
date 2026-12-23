# NotepadSharp 与 Notepad++、Notepad-- 的当前功能差异

2026-12-23 更新：已按用户授权将应用许可证改为 `GPL-3.0-only`，移植 Notepad-- 的第 1～3 项，并接入工具菜单与真实窗口。最终版本三个目标编译通过，新增核心/窗口单项验收通过（20.19 秒）；同版 47/47 项专项（587.01 秒）、完整磁盘（62.61 秒）和完整编辑器（454.81 秒）全部通过。528 个源码/构建配置文件及三个二进制的前后指纹一致，20 秒采样存储峰值 882.04 MiB，包内 8 份许可/来源文件逐字节核对通过。第 4～8 项仍未处理；尚未提交或推送。详细来源、限制与验收见 [GPLv3 批处理移植记录](gpl-batch-verification.md)。以下最初的盘点基线仍保留，用于区分原始差距与本轮修改。

本次核对基于已推送的 NotepadSharp `43a693aab8dceaa7531922ab7bb399cf919cdd1c`。主要编辑、搜索、宏、编码、工作区、恢复、大文件和比较能力均已有实现；当前重点差距是批处理工具、实例管理以及部分偏好行为。以下是源码核对所得，尚不代表穷尽，也不代表两个原版发布包的逐项 UI 差分验收。

沿用之前的范围：插件生态不计入核心功能缺口；Windows/Linux 系统验收单列，不混入未实现功能。最初盘点只做了分析和核验；本轮已修改产品代码，尚未提交或推送。

## 建议优先处理的功能

| 编号 | 优先级 | 对照对象 | 范围 | 当前差异与状态 |
|---|---|---|---|---|
| 1 | P1 | Notepad-- | 多规则批量查找/替换 | 已移植两列表格、空白分词、导入/导出、交换、按顺序原文查找/替换、批量标记和清除；工具菜单可直接操作当前普通/分页文档，替换可整次撤销。新增真实窗口验收通过。 |
| 2 | P1 | Notepad-- | 目录批量重命名 | 已移植名称前后缀、Unicode 大小写、扩展名替换、文件筛选与子目录处理，新增预览、冲突与源文件检查。单文件最多 16 MiB，已打开文件需先关闭；新增真实窗口验收通过。 |
| 3 | P1 | Notepad-- | 目录批量转码 | 已新增目录选择、文件筛选、源编码扫描/手动指定、目标编码及逐文件结果窗口；拒绝不确定检测、有损编码和超过 16 MiB 的文件。原有全部打开文档转换保留；新增核心与窗口入口验收通过。 |
| 4 | P1 | Notepad++ | 单实例复用与多实例策略 | 原版默认可将新启动进程的文件和参数交给既有窗口，并按设置切换实例策略。我们的进程启动直接创建主窗口，`-multiInst` 没有对应的默认实例转发策略；`multiInst` 偏好未迁移。macOS 系统传来的 `MacOpenFile(s)` 已接入，不将系统再次打开文件整体说成未实现。 |
| 5 | P2 | Notepad++ | 文档悬停预览 | 原版有 `docPeekOnTab` 和 `docPeekOnMap`。我们有文档地图、标签提示和 Markdown 预览，但缺少标签/地图的对应悬停预览行为；这两个偏好也未迁移。 |
| 6 | P2 | Notepad++ | 系统托盘 | 原版有 TrayIcon 配置及托盘激活、新建、新建并粘贴、打开文件和关闭托盘图标等入口。我们没有同等托盘控制器，`TrayIcon` 偏好未迁移。 |
| 7 | P2 | Notepad++ | 剩余偏好迁移 | 明确未迁移 `langsExcluded` 的语言菜单排除/紧凑设置、`MISC.fileSwitcherNoGroups`、深色自定义配色等。已支持的功能不应因少量属性遗漏整体判为缺失；其中一些是原版偏好的迁移不足，一些还缺对应行为。 |
| 8 | P2 | Notepad++ | 定期更新与发布交付 | 已有手动检查、代理、下载校验和打开安装包。没有原版 `noUpdate` 的定期检查配置与调度；本仓库 GitHub Releases 当前为空，线上 `stable.xml` 已存在但没有安装包条目，完整升级交付仍缺实际包发布和安装验收。 |

第 **1～3** 项已完成本轮移植；剩余建议按 **4 → 5 → 6 → 7 → 8** 推进。此顺序是后续建议，本轮没有继续修改这些项。

## 需要继续核验的部分

| 范围 | 已确认事实 | 不能直接下的结论 |
|---|---|---|
| Notepad-- 文本比较规则 | 公开规则窗口包含忽略空白、空行是否参与、50%/70%/90% 行匹配阈值；我们的比较接口没有这些选项，实际比较内核将空白/空行变化识别为差异块。 | 原版主程序的比较执行入口为空，源码注明属于商业插件。尚未证明该发布包/插件实际如何执行这些规则，因此只列扩展候选，不计入上述已确认核心缺口。 |
| Notepad-- 二进制比较 | 公开窗口包含左右独立起点/长度，以及最长公共串/逐字节对比模式；我们有十六进制编辑与磁盘文本比较，缺少同等二进制比较规则入口。 | 二进制比较入口同样注明商业插件，不把保留的 UI 文件当作已运行的产品证据。 |
| 多语言文字完整性 | 已有原版资源读取、自有文字目录、打开窗口刷新及方向布局；英文有常用自有文字。缺译文时保留原文，动态错误仍需显式模板。 | 机制存在不代表全部语言和全部动态文字完整；也不能据此把整个界面语言功能判为未实现。 |
| Unicode、宏及函数列表边缘行为 | 现有回归覆盖大量场景，Boost 与 ICU 是明确区分的两种语法；Bash 范例范围冲突、Fortran77 上游无效正则已有单列记录。 | 回归全绿不等于任意正则、任意宏文件及全部原版样例逐项等同。两项上游例外不算本应用新增缺陷。 |

## 本轮事实核验

对照源码固定为：

- [Notepad++ `b8038606`](https://github.com/notepad-plus-plus/notepad-plus-plus/tree/b8038606a5f26f70d7e9c3e64e7b32f59ef658ff)，提交时间 2026-12-22 UTC。
- [Notepad-- `13aa4d74`](https://github.com/cxasm/notepad--/tree/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0)，提交时间 2026-12-23 UTC；其 README 提醒 GitHub 与 Gitee 同步可能延迟，不将当前分支等同于某个发行版。

实际链接已有 NotepadSharp 核心库执行了偏好迁移和文本比较探针：

```text
原版配置已导入，迁移 1 项偏好。
以下原版配置尚未迁移，已保留当前设置：
• multiInst
• TrayIcon
• noUpdate
• langsExcluded
• MISC：docPeekOnTab、docPeekOnMap、fileSwitcherNoGroups
• DarkMode：colorTone、customColorText
whitespace-and-blank-line-diff-hunks=1
```

最初盘点重新读取了两项目主菜单与相关源码，并回读线上清单及 Release 列表，当时没有重新执行整套回归。上述探针属于原始盘点证据，本轮功能验收以文首最新记录为准。

本轮之前的既有验证：build18 的 47 项专项、完整磁盘和完整编辑器全部通过；之后圆角设置侧栏修改的相关回归 4/4 通过，当时没有在该侧栏版本上重跑完整磁盘及编辑器。本轮最终版本已包含侧栏和批处理修改，完整回归结果以文首最新记录为准。

## 关键证据位置

| 结论 | 原版证据 | 本项目证据 |
|---|---|---|
| 多规则替换 | [batchfindreplace.cpp](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/src/batchfindreplace.cpp) 的 `on_freshBtClick/on_replaceBtClick/on_import/on_export` | `src/NddBatch.cpp` 的规则导入/导出及顺序处理；`ui/wx/NddBatchDialog.cpp` 两列表格；`ui/wx/NddBatch.cpp` 普通/分页接入 |
| 批量重命名 | [renamewin.cpp](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/src/renamewin.cpp) 的 `changeFileName/changeFileExt` | `src/NddBatch.cpp` 名称操作及目录预览/执行；`ui/wx/NddBatchDialog.cpp` 预览与逐文件结果 |
| 目录转码 | [encodeconvert.cpp](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/src/encodeconvert.cpp) 和对应 `.ui` | `src/NddBatch.cpp` 目录筛选、编码检测与严格转换；`ui/wx/NddBatchDialog.cpp` 源/目标编码和结果窗口；原有打开文档转换保留 |
| 单实例转发 | [winmain.cpp:921–994](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/b8038606a5f26f70d7e9c3e64e7b32f59ef658ff/PowerEditor/src/winmain.cpp#L921-L994) | `platform/wx/Main.cpp:28–40`，启动直接构造 MainFrame；`StartupOptions.cpp:9` |
| 悬停预览 | [Parameters.cpp:7037–7038](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/b8038606a5f26f70d7e9c3e64e7b32f59ef658ff/PowerEditor/src/Parameters.cpp#L7037-L7038) | `VerticalTabs.h` 悬停改变按钮/颜色；`EditorViews.h` 地图；偏好探针显示两项未迁移 |
| 托盘 | [menuCmdID.h:638–643](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/b8038606a5f26f70d7e9c3e64e7b32f59ef658ff/PowerEditor/src/menuCmdID.h#L638-L643) | 本轮未检出托盘控制器；偏好探针显示 TrayIcon 未迁移 |
| 偏好迁移 | `Parameters.cpp` 的 `langsExcluded/MISC/DarkMode` | `NppPreferences.cpp:376–385`，仅读取 DarkMode.enable，其余遗漏逐项报告 |
| 更新交付 | `Parameters.cpp:7820–7825` 定期更新设置 | `MainFrame.cpp:4202–4238` 手动入口；`updates/stable.xml` 空包清单；GitHub Releases 回读为空 |
| 商业比较范围 | [ccnotepad.cpp:7835–7854](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/src/cceditor/ccnotepad.cpp#L7835-L7854) 注明商业代码/插件 | `Comparison.h`、`DiskComparison.h` 无对应规则参数；比较探针证实当前空白差异被保留 |

原始源码索引、下载片段、探针和输出保存在 `/Users/bytedance/.local/state/notepadsharp-feature-audit-20261223/`；没有下载或运行原版安装包，也没有新建构建副本。
