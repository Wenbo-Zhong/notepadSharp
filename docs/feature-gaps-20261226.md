# NotepadSharp 与 Notepad++、Notepad-- 的源码差异复核

## 本轮改动

基于 b82631f 的 Windows x64 工作树，以下改动尚未推送。最初的源码对照保留在后面，用来说明改动前的情况。

| 范围 | 当前行为 |
|---|---|
| 外观 | 已移除编辑器主题切换、主题导入导出和全局覆盖入口。编辑器固定为浅色，系统外观仍影响工具栏等界面元素。保留语言样式、字体、特殊字符颜色和 UDL。旧设置在载入时迁移。带导入标记的配置中，后续混入的手工配色无法单独识别，也会重置。 |
| 查找 | 替换框有交换和双向复制，精简状态可记忆。在文件中查找可取当前文件目录。 |
| 编辑 | 文档列表可关闭其他文件、复制选中项名称或路径。数字列前缀可保存、录制和回放。链接右键可复制完整地址。可选横竖标签悬停预览，普通文档最多取 2 KiB 和 8 行，不加载分页文件。 |
| 函数列表 | 固定到 [Notepad++ fcaaca3c][npp]，46 组样例精确匹配。只在内存中为内置 Fortran 77 的注释正则补上右括号。原始 XML 保持不变，用户规则优先且严格校验。 |
| 打开和保存 | Windows 默认复用同一配置、登录身份、程序和桌面的窗口，特殊启动参数或超时可另起窗口。支持文件名通配符和递归打开，交互模式超过 200 个文件询问确认。普通文件自动分页阈值可下调至 1 MiB，默认和上限 16 MiB。定时写回可选，每 3 分钟一次，仅本次运行。 |
| 批处理 | 转码和重命名支持单目录拖入预览。右键可定位结果，成功改名后定位新路径。规则改变会使已有预览失效。修复 Windows 盘符的路径检查。 |
| 监视和集成 | 区分 -monitor 与 -monitoringMode。函数列表导出及快速打印隐藏主窗口。Windows 可在视图菜单开启本次运行最小化到托盘。 |

## 仍有差异

- 文件关联管理页、可分离再合并的同进程窗口、文档地图临时预览、配置与会话分开同步、更新检查调度、部分偏好迁移和插件兼容尚未补齐。
- 普通编辑上限仍是 16 MiB，尚无超限后强制整文件载入选项。目录批处理仍按原有资源限制执行。更多哈希算法及比较工具差异见下文。
- 旧版 Windows、Linux、macOS、资源管理器托盘交互和实际打印尚未在本轮验收。

## Windows x64 验收

本轮在独立 Windows 桌面和临时配置目录中运行 Release 程序。另用测试驱动链接项目库，执行仓库里对应的测试用例。以下结果仅覆盖列出的场景。

| 入口 | 通过的检查 |
|---|---|
| 启动和文件 | 中文路径、表情、打开、编辑、保存后核对字节、退出和重开。覆盖 UTF-8 有无 BOM、UTF-16 LE 和 BE。 |
| 查找与替换 | 实际窗口中交换与双向复制、精简状态、中文属性、大小写折叠、表情字素簇、后行断言、捕获回填、零宽替换、循环查找、混合换行和仅选区替换。 |
| 文件夹替换 | 同时处理普通文档、UTF-16 分页文档和未打开文件。检查预览时的读取策略、保存结果、撤销后磁盘不变和保留未保存修改。修复了嵌套事件处理中等待分页保存不结束的问题。 |
| 编辑及文件变更 | 普通和分页列编辑、宏兼容、撤销、监视、双视图选择、UTF-16 → UTF-8 → UTF-32 外部重载、延后重载和跳至文末。 |
| 集成 | 同窗口接收带空格的中文路径和行列参数、独立实例、不同配置隔离、监视只读、通配符递归导出、右键出现链接命令且保持选区。未写系统剪贴板。 |
| 偏好及批处理 | 旧主题迁移、独立语言样式和 UDL、当前目录、精简状态、分页阈值、3 分钟定时写回和外部变化保护、拖入目录预览、UTF-16 转码、重命名冲突、结果路径和撤销。 |
| 函数列表 | 46 组样例全匹配。检验内置规则、导航面板、映射、错误导入回滚及资源预算。 |
| 窗口 | 横竖标签预览、关闭多标签窗口、重开会话、查找框等宽字体开关、普通和分页共用查找窗口。关闭项目时取消、保存失败和窗口配置无法写入时的草稿保留。 |

以上为专项验收，未跑完整测试集。此处 MinGW 的标准库无法建立符号链接，窗口配置写入失败用例改用同名目录阻止写入，未验证符号链接分支。右键结果菜单、系统托盘和打印等涉及外部程序的操作没有实际触发。

## 初始源码对照

以下记录针对改动前的版本，菜单数量、导入情况和功能缺口均为历史基线。

### 对照范围

- 本地 [NotepadSharp b82631f](https://github.com/Wenbo-Zhong/notepadSharp/tree/b82631f2ad92b416ea62ca35409011b5b2ef400c) 的 Windows Release 核心和当前工作树。已有 UTF-8 清单、位图初始化、原子写入本地修复。看的是 [实际构建的 wx 前端](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/CMakeLists.txt#L272) 和公共核心。
- [Notepad++ fcaaca3c][npp] 的 PowerEditor 源码和安装资源，[Notepad-- 13aa4d74][ndd] 的公开源码。均为本次读取的 GitHub 分支快照。[Notepad-- 说明](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/README.md#L19-L21) 提及 Gitee 同步延迟，本文不推断两边发行包完全一样。
- **实测**使用独立小程序链接现有 Release 静态库，只读上游 XML 或使用内存样本。**源码对照**核查命令入口、选项、调用和数据处理，未逐个运行两款上游 GUI。优先级是建议，未测项目不计成功率。

### 导入和导航实测

| 项目 | 本项目实测结果 | 对使用者的影响 |
|---|---|---|
| 静态主菜单 | 通过 [菜单提取器](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/tools/import_npp_menu_layout.py) 从 [上游菜单](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/Notepad_plus.rc) 重新提取，正数命令 ID 去重后 480 个，与 [本地资源](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/OriginalMenuLayout.inc) 集合相同。[nppMenuCommand](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/NppMenus.h#L6) 返回非零 478 个。未映射的是 48005 导入插件和 48014 打开插件文件夹 | 计数含语言等命令，也含动态替换的窗口占位项。未覆盖动态菜单、右键菜单、配置、快捷键和执行语义，不能换算成整体功能完成率。 |
| 原版主题 | [安装器主题目录](https://github.com/notepad-plus-plus/notepad-plus-plus/tree/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/installer/themes) 的 22 份 XML 经 当时的主题导入器 读取，**0 份成功**。单独的 [stylers.model.xml](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/stylers.model.xml) 可以读入 | 内置 Light、Dark、Solarized 仍可选。导入 Monokai、DarkModeDefault 等会失败。[设置页](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/platform/wx/SettingsDialog.h#L74) 和 [菜单](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/ui/wx/MainFrame.cpp#L4639) 均调用该函数。 |
| 界面语言 | 上游 [nativeLang](https://github.com/notepad-plus-plus/notepad-plus-plus/tree/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/installer/nativeLang) 的 96 份 XML 均经 [readNppConfiguration](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/NppImport.cpp#L173) 读取成功。另测 langs.model.xml、tabContextMenu_example.xml、toolbarButtonsConf_example.xml 均返回成功 | [现有入口](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/platform/wx/SettingsDialog.h#L350) 需要指定 XML。可改进随包提供和选择语言的体验。读取成功不保证每处翻译、布局及动态错误提示完整。 |
| 代码补全 | 用 Git blob ID 按文件名比对 [上游 APIs](https://github.com/notepad-plus-plus/notepad-plus-plus/tree/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/installer/APIs) 与 [本地词库](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/third_party/notepadplusplus-api/autoCompletion)，34 个 XML 内容完全相同 | 不应沿用早期“没有内置词库”的结论。触发、排序和提示行为没有逐项比对。 |
| 函数列表 | [上游](https://github.com/notepad-plus-plus/notepad-plus-plus/tree/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/installer/functionList) 和 [本地](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/third_party/notepadplusplus-functions) 各 48 个 XML，3 个内容不同。下表用同一 [parseDocumentSymbols](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/Navigator.cpp#L717) 切换两套规则复测 | Bash、INI、PowerShell 各有一个可复现差异。适合按版本更新数据和回归样例。 |

### 函数列表最小样本

| 上游 XML | 输入 | 使用当前内置规则 | 换用上游规则 |
|---|---|---|---|
| [bash.xml](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/installer/functionList/bash.xml#L22) | 依次四行 `cat <<'EOS'`、`phantom() { :; }`、`EOS`、`real() { :; }` | phantom、real | 只有 real，跳过 here-document 文本 |
| [ini.xml](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/installer/functionList/ini.xml#L22) | `[C++]` 和 `[normal]` 两个节 | 只有 normal | C++、normal |
| [powershell.xml](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/installer/functionList/powershell.xml#L30) | `function A+B {}` 和 `function Test {}` | 只有 Test | A+B、Test |

改动前的资源版本为 fd2f5c27。另测得 [fortran77.xml](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/installer/functionList/fortran77.xml#L14-L16) 在本地解析时报括号不匹配，两边文件相同，不能据此认定 Notepad++ 已解决。

### 日常编辑与搜索的差距

| 建议 | 用户能感知的行为 | 上游和本地证据 |
|---|---|---|
| 优先 | 再次双击文件应能复用已有窗口，传递路径和行列，显式要求新实例时再分开。还应区分不同配置目录。 | [Notepad++ 转发](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/winmain.cpp#L928-L1002) 和 [Notepad-- Windows 转发](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/src/main.cpp#L211-L258) 均有实现。[本地解析 -multiInst](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/StartupOptions.cpp#L61) 后 [直接创建窗口](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/platform/wx/Main.cpp#L28-L37)。配置目录写锁不能代替文件转发。 |
| 优先 | 普通替换框缺少交换查找和替换内容、查找复制到替换、替换复制到查找。 | [原版三种操作](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/ScintillaComponent/FindReplaceDlg.cpp#L2228-L2296) 对照 [本地普通窗口](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/ui/wx/SearchDialog.cpp#L36-L47)。[多规则批处理](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/ui/wx/NddBatchDialog.cpp#L39) 已能交换两列。 |
| 优先 | 查找框缺少精简/展开和记忆状态。文件搜索缺少随时取用当前文档目录的按钮。 | [精简](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/ScintillaComponent/FindReplaceDlg.cpp#L2993-L3011)、[取目录](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/ScintillaComponent/FindReplaceDlg.cpp#L2965-L2981)。[本地](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/ui/wx/SearchDialog.cpp#L236-L237) 有自动填充目录和浏览按钮，[显示逻辑](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/ui/wx/SearchDialog.cpp#L265-L291) 主要跟随标签页和选项。 |
| 优先 | 文档列表多选后缺少保留所选关闭其他、复制所选文件名、复制所选完整路径。 | [Notepad++ 执行逻辑](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/NppCommands.cpp#L366-L391)。[本地列表](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/platform/wx/WorkspacePanel.h#L92-L100) 可保存、关闭所选。[复制全部](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/ui/wx/MainFrame.cpp#L112-L129) 不按选择过滤。 |
| 优先 | 列编辑数字模式缺少自定义前缀，例如一次生成 `ID-001`、`ID-002`。 | Notepad-- [列选区](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/src/columnedit.cpp#L166-L180) 及 [逐行](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/src/columnedit.cpp#L248-L266) 都能加前缀。[本地](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/ColumnEditing.h#L75-L89) 支持进制、重复和补位，文本模式与数字模式分开。 |
| 后续 | 右键链接缺少直接复制完整 URL 的命令。 | [上游动态菜单](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/WinControls/ContextMenu/ContextMenu.cpp#L115-L125)、[复制逻辑](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/NppCommands.cpp#L542-L553)。[本地](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/ui/wx/MainFrame.cpp#L1029-L1037) 可识别和打开链接，未映射 42082。 |
| 后续 | 悬停其他标签时浮出预览，或让文档地图临时显示该文档，移开后恢复。 | [原版两个选项均由标签悬停触发](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/NppNotification.cpp#L690-L777)。[本地标签](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/platform/wx/VerticalTabs.h#L293-L301) 处理高亮与提示，已有文档地图。 |
| 后续 | 双击把已保存的标签分离到同进程子窗口，再双击送回主窗口。 | Notepad-- [双击逻辑](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/src/cceditor/ccnotepad.cpp#L2265-L2305) 和 [按路径重开](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/src/cceditor/ccnotepad.cpp#L2562-L2586)。本地有 [移至新实例](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/ui/wx/MainFrame.cpp#L499-L518) 及 [双击关闭](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/ui/wx/MainFrame.cpp#L4902-L4906)。上游按路径重开不保证共享撤销历史。 |

### 文件、批处理和系统集成的差距

| 范围 | 具体差距和现有替代路径 | 源码 |
|---|---|---|
| 大文件打开策略 | 本地有分页与十六进制编辑，普通模式固定 16 MiB 上限。Notepad-- 让用户设置阈值，超过阈值且低于强制分块上限时可选普通、只读大文本、超大文本和十六进制。Notepad++ 还能按大小单独限制补全、括号匹配、高亮、链接和自动换行。 | [本地分流](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/DiskDocument.cpp#L61-L71)、[上限](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/DiskDocument.h#L21)、[读取保护](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/App.cpp#L62)、[Notepad-- 设置](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/src/texteditsetwin.cpp#L82-L85) 和 [分流](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/src/cceditor/ccnotepad.cpp#L4538-L4578)、[Notepad++ 限制](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/Parameters.cpp#L6938-L6952) |
| 周期写回原文件 | Notepad-- 提供可选的 3 分钟自动保存，跳过未命名和十六进制文件。本地已有恢复快照、历史版本和分页恢复区，但不会按该设置写回原文件。若新增，建议默认关闭并检测外部修改。 | [Notepad--](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/src/cceditor/ccnotepad.cpp#L5959-L6037)、[本地快照](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/Session.cpp#L671-L682)、[分页恢复](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/platform/wx/DiskEditor.h#L226) |
| 批量转码 | 已能选目录、筛选、预览、转码和列出结果。尚缺拖目录到转码窗口和从结果右键定位文件。[当前批处理上限](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/NddBatch.h#L33) 为每文件 16 MiB、2 万条目。 | [上游拖放](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/src/encodeconvert.cpp#L687-L724)、[右键定位](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/src/encodeconvert.cpp#L81-L104)、[本地窗口](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/ui/wx/NddBatchDialog.cpp#L97-L150) |
| 哈希工具 | Notepad-- 另有 MD4、Keccak-256 选项。本地可选 MD5、SHA-1、SHA-256、SHA3-256、CRC32、SHA-512。 | [上游](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/src/md5hash.cpp#L63-L121)、[本地](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/platform/wx/HashDialog.h#L14-L23) |
| 命令行批量打开 | 本地能递归枚举目录，但缺少程序自身对 `*.cpp`、`file?.txt` 的展开和上游超过 200 个文件时的确认。上游拖入目录可选批量打开或工作区，本地拖入目录走工作区。 | [通配符与确认](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/NppIO.cpp#L513-L560)、[本地启动](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/ui/wx/MainFrame.cpp#L556-L580)、[上游拖入](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/Notepad_plus.cpp#L4745-L4774)、[本地拖入](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/ui/wx/MainFrame.cpp#L2355-L2360) 和 [分流](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/ui/wx/MainFrame.cpp#L1857-L1866) |
| 日志监控 | 本地 `-monitor` 和 `-monitoringMode` 合并为同一选项，作用于启动输入。Notepad++ 后者在恢复会话前启用，随后打开文件也走监控逻辑。 | [上游开关](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/Notepad_plus_Window.cpp#L215-L228)、[后续打开](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/NppIO.cpp#L464-L470)、[本地参数](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/StartupOptions.cpp#L61-L64) 和 [调用](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/ui/wx/MainFrame.cpp#L583-L592) |
| 无界面自动化 | 已有快速打印和函数列表导出，启动时仍先显示主窗口。原版将主窗口隐藏。 | [上游](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/Notepad_plus_Window.cpp#L230-L234)、[本地](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/platform/wx/Main.cpp#L35-L37) |
| Windows 集成 | 未找到同等的文件关联管理页、托盘控制器和托盘菜单。原版托盘支持恢复窗口、新建、新建并粘贴、打开文件及关闭托盘图标。文件关联指系统文件类型注册，与本地语法的扩展名设置不同。 | [上游文件关联](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/MISC/RegExt/regExtDlg.cpp#L375-L458)、[托盘](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/NppCommands.cpp#L4233-L4294)、[本地设置](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/platform/wx/SettingsDialog.h)、[本地启动参数](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/StartupOptions.cpp#L5-L36) |
| 同步配置与本机会话分离 | 原版可指定外部同步文件夹存配置，同时留本机会话路径。这里没有云服务账户功能的推断。本地 `--state-dir` 同时决定配置和恢复数据的位置。 | [上游](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/Parameters.cpp#L1376-L1405)、[本地配置](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/ui/wx/MainFrame.cpp#L1733)、[本地会话](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/Session.cpp#L671-L686) |
| 更新 | 已有手动检查、代理、校验下载并打开安装包。缺少按天调度及启动/退出检查策略。仓库内 stable.xml 仅声明版本，未列安装包。 | [上游调度](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/winmain.cpp#L470-L486)、[启动/退出](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/winmain.cpp#L1028-L1115)、[本地](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/ui/wx/MainFrame.cpp#L4216-L4253)、[清单](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/updates/stable.xml) |

### 偏好迁移实测

使用 [readNppPreferences](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/NppPreferences.cpp#L108) 读取构造的 GUIConfigs，深色启用和文档列表扩展名列宽 120 两个对照值正确生效。以下值进入 omitted，表示此次导入未消费。某个字段未迁移并不能证明本地编辑器完全没有相应能力。

- 整组未接收的样本包括 `multiInst`、`TrayIcon`、`langsExcluded`、`FindWindowPosition`、`noUpdate`、`largeFileRestriction`。
- [MISC](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/Parameters.cpp#L7021-L7050) 样本跳过标签与地图预览、拖入文件夹行为、SQL 反斜杠转义、静音、隐藏菜单右侧快捷键、文档列表不分组。[本地逻辑](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/NppPreferences.cpp#L210-L216) 已支持扩展名列、路径列及函数排序。
- [DarkMode](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/Parameters.cpp#L7055-L7068) 样本跳过 `colorTone` 和 `customColorTop`。[本地](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/NppPreferences.cpp#L376) 已读 `enable`。

### 插件和许可范围

- [本地 Lua 插件](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/ScriptPlugins.cpp#L107-L116) 有独立的脚本 API。Notepad++ 的 [DLL 加载与回调](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/MISC/PluginsManager/PluginsManager.cpp#L130-L166)、[消息接口](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/NppBigSwitch.cpp#L1289)、[安装、更新和移除](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/src/WinControls/PluginsAdmin/pluginsAdmin.cpp#L460-L490) 是另一套机制。Notepad-- 也有 [可选构建](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/CMakeLists.txt#L22-L27) 的 [Qt 动态插件](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/src/plugin.cpp#L8-L31)。若目标是直接运行现成插件，需单独评估宿主接口、平台和版本，移植菜单不够。
- Notepad-- 的 [文件、目录和二进制比较入口](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/src/cceditor/ccnotepad.cpp#L7835-L7854) 是空函数，注释明确注明商业插件。本地已有 [文本比较](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/Comparison.cpp) 和 [目录同步](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/src/DirectorySync.cpp)。不将未公开引擎列作可直接复用的代码，也不据此给两边比较质量排名。
- [本项目 GPL-3.0-only](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/LICENSE.txt)、[Notepad++ 许可](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/LICENSE) 及 [Notepad-- 许可](https://github.com/cxasm/notepad--/blob/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0/LICENSE) 支持复用相容的公开部分。优先同步函数规则等数据，UI 部分按当前 wxWidgets 实现适配。在具体文件上复核版权和第三方声明，例如 [Monokai 的独立声明](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb/PowerEditor/installer/themes/Monokai.xml#L4-L20)。分发时保留相应版权、许可和免责声明，标注修改及日期，并按 [GPLv3 第 4–6 节](https://opensource.org/license/gpl-3.0) 提供对应源码。可沿用 [已移植批处理的来源记录](https://github.com/Wenbo-Zhong/notepadSharp/blob/b82631f2ad92b416ea62ca35409011b5b2ef400c/third_party/notepad-minus-minus/NOTICE.md)。

[npp]: https://github.com/notepad-plus-plus/notepad-plus-plus/tree/fcaaca3cb333f3e0fb0188d44a2c371df2ef0bfb
[ndd]: https://github.com/cxasm/notepad--/tree/13aa4d74dbb614aca6e2061013ac7f98c0ca5da0
