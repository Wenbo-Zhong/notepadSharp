# 文件变量名称拆分核验

2026-12-15：第 5 项已在主工作区修复，并完成 macOS 验收。共享 `originalFileNameParts` 接入工具展开和打印变量，50 组输入在三个入口全部通过；三个目标编译、3 项关联测试、全部 47 项专项、完整磁盘及完整编辑器回归均通过。尚未提交、推送。下面保留 2026-12-14 的修改前对照结果。

2026-12-14，核验基线：`7e768e97c5337f50469df73f3abaa9fcf41704b9`。

**修改前，第 5 项确认存在差异。** 当时 `NAME_PART` / `EXT_PART` 使用 C++ 文件系统的拆分规则，与原版调用的 Windows API 在点开头名称、扩展部分包含普通空格时不同。常见文件名、多点扩展名、Unicode，以及空格后再次出现扩展名的样例一致。

2026-12-14 仅核验和记录，没有修改产品或测试源码，没有提交、推送。这是局部核验，不代表非插件功能的全量审计。

## 修改前的具体结果

下表左侧来自实际编译执行本项目的 `expandTool`；右侧来自固定原版源码与微软 DLL 的静态分析，**不是 Windows 原生执行结果**。“空”表示空字符串，扩展名包含前导点。

| 名称 | 当前 NAME_PART / EXT_PART | 原版规则所得 NAME_PART / EXT_PART | 结论 |
|---|---|---|---|
| `file` | `file` / 空 | `file` / 空 | 一致 |
| `file.cpp` | `file` / `.cpp` | `file` / `.cpp` | 一致 |
| `file.test.cpp` | `file.test` / `.cpp` | `file.test` / `.cpp` | 一致 |
| `.profile` | `.profile` / 空 | 空 / `.profile` | 差异 |
| `.gitignore` | `.gitignore` / 空 | 空 / `.gitignore` | 差异 |
| `.profile.txt` | `.profile` / `.txt` | `.profile` / `.txt` | 一致 |
| `..profile` | `.` / `.profile` | `.` / `.profile` | 一致 |
| `...` | `..` / `.` | `..` / `.` | 一致 |
| `file.` | `file` / `.` | `file` / `.` | 一致 |
| `file..cpp` | `file.` / `.cpp` | `file.` / `.cpp` | 一致 |
| `.` | `.` / 空 | 空 / `.` | 诊断差异 |
| `..` | `..` / 空 | `.` / `.` | 诊断差异 |
| `draft.a b` | `draft` / `.a b` | `draft.a b` / 空 | 差异 |
| `draft.a b.txt` | `draft.a b` / `.txt` | `draft.a b` / `.txt` | 一致 |
| `draft. a` | `draft` / `. a` | `draft. a` / 空 | 差异 |
| `draft.a  b` | `draft` / `.a  b` | `draft.a  b` / 空 | 差异 |
| `sample with space.cpp` | `sample with space` / `.cpp` | `sample with space` / `.cpp` | 一致 |
| `sample with space` | `sample with space` / 空 | `sample with space` / 空 | 一致 |
| `.配置` | `.配置` / 空 | 空 / `.配置` | 差异 |
| `报告.最终 版` | `报告` / `.最终 版` | `报告.最终 版` / 空 | 差异 |
| `报告.最终 版.txt` | `报告.最终 版` / `.txt` | `报告.最终 版` / `.txt` | 一致 |
| `报告.最终.txt` | `报告.最终` / `.txt` | `报告.最终` / `.txt` | 一致 |

22 个名称各输入两次：一次作为未保存缓冲区名称，一次作为含点父目录下的文件路径，合计 44 组；两种输入上下文的拆分结果相同。26 组一致、18 组不同。其中 14 组对应上述 7 个特殊名称，另 4 组为 `.`、`..` 的诊断输入。

路径组是直接设置 `ToolContext.file` 的字符串输入，没有创建或保存文件，也未执行 Windows 的文件名合法性或路径规范化检查；不能把这 44 组说成真实窗口、真实磁盘文件的验收。`.`、`..` 不计为可保存文件名，`...`、`file.` 也不据此宣称 Windows 磁盘保存可用。

## 判断依据

- [原版 NppBigSwitch.cpp:977–1004](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fd2f5c27839e943518b5a53325ffd5e95bb3e0d9/PowerEditor/src/NppBigSwitch.cpp#L977-L1004)：`NAME_PART` 先调用 `PathFindFileName`，再调用 `PathRemoveExtension`；`EXT_PART` 调用 `PathFindExtension`。原版参考固定为 `fd2f5c27839e943518b5a53325ffd5e95bb3e0d9`。
- [微软 PathFindExtensionW 文档](https://learn.microsoft.com/en-us/windows/win32/api/shlwapi/nf-shlwapi-pathfindextensionw)明确说明有效扩展名不能包含空格。[C++ 文件系统规范](https://eel.is/c++draft/fs.path.decompose)明确将开头的点和 `.`、`..` 作特殊处理。
- 微软符号服务器下载的 `Kernelbase` 10.0.19041.207、10.0.22621.317，SHA-256 均与对应 Winbindex 索引一致。两版 `PathFindExtensionW` 和 `PathCchFindExtension` 都逐字符扫描：遇点更新候选；遇 `U+0020` 空格或反斜杠清空候选；不单独排除开头的点。`PathRemoveExtensionW` 调用 `PathCchRemoveExtension`，后者使用上述候选并写入终止字符。
- 原版 [RunDlg.cpp](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/fd2f5c27839e943518b5a53325ffd5e95bb3e0d9/PowerEditor/src/WinControls/StaticDialog/RunDlg/RunDlg.cpp#L96-L107)将变量识别为 `NAME_PART` / `EXT_PART`，随后发送对应消息。两份微软 `Shlwapi` 的导出跳转至 `api-ms-win-core-shlwapi-legacy-l1-1-0` 的同名导入；微软 `ApiSetSchema` 10.0.22621.1194 将该契约映射至 `Kernelbase.dll`，其 SHA-256 与索引一致。这补齐了静态调用链。
- 修改前的 [Tools.cpp](../src/Tools.cpp) 使用 `buffer.stem()` / `buffer.extension()`。当时探针编译实际 `Tools.cpp`、`TextEncoding.cpp`、`IcuData.cpp`，复用现有 ICU 库；运行成功且 stderr 为空。这三个源文件的 SHA-256 与核验基线 HEAD 完全相同。

两份 `Shlwapi` 实际资源版本为 10.0.19041.1001、10.0.22621.608，与请求的索引版本和 SHA-256 不同，证据中按实际资源版本及下载指纹记录，未声称索引匹配。上述 DLL 来自不同系统构建，只作静态规则与调用链佐证，不能称为同一 Windows 安装环境的执行验收。

## 2026-12-14 的影响范围与验收边界

普通文档的 `App::toolContext` 和分页文档的 `DiskEditorFrame::toolContext` 都提供文件路径、缓冲区名称，最终使用同一个 `expandTool`。两类编辑器均会受此共享拆分规则影响；本轮未启动 GUI 验证。

[Printing.h](../platform/wx/Printing.h) 的页眉页脚变量也使用 `stem()` / `extension()`，是后续修复时需要同步核对的入口。本轮只有这处源码证据，没有打印界面或原版打印流程的实际执行证据。

2026-12-14 核验时未修复、未运行完整编辑器回归，也没有运行原生 Windows API 或 Notepad++；当时将第 5 项从“兼容源码推导的待核验候选”升级为确认差异。修复与后续验收进展见本文开头和文末，不能把上述修改前结果当成当前实现输出。

## 本地证据

目录：`/Users/bytedance/.local/state/notepadsharp-file-vars-check-20261214`。

`probe-output.jsonl` 保存 44 组实际输出，`comparison.json` 保存逐项对照，`probe-source-sha256.json` 绑定编译源码，`microsoft-image-identities.json` 保存微软下载地址与指纹，`microsoft-api-chain.json` 保存导出、导入及 API-set 映射，`*.disassembly.txt` 保存 LLVM 小范围反汇编。探针程序及 Unicode 软链接在运行结束后已删除；下载的二进制和索引在收尾时清理，保留来源、输出、脚本与指纹。

收尾清理约 9.5 MiB 下载及索引产物，证据目录实际占用约 368 KiB。用户已有构建目录与 ICU 依赖保持原样。

## 2026-12-15 修复与验收

工具展开和打印页眉页脚共用 `Tools.cpp::originalFileNameParts`。它按原版规则识别最后一个点，点开头不作例外处理；遇普通空格或反斜杠清空扩展候选，之后出现点可重新形成扩展名。UTF-8 字符保持原样；Tab、非断行空格及全角空格不会被错误地当成普通空格。自有 `{name}`、`{stem}` 仍沿用原来的本机文件系统规则。

新增 `FileVariableTests.h` 覆盖原 22 个名称和 3 个空白字符边界名称，分别使用未保存名称、文件路径两个上下文，共 50 组；每组同时核对 Run 命令、结构化工具参数、打印变量。预期值为原版规则的明确样例值，没有调用新拆分函数生成预期。改前三个入口各有 18 组失败，改后全部通过；另有两条用例确认自有变量的行为不变。

真实窗口新增 `.profile`、`draft.a b` 的未保存普通标签、已保存普通文档和分页文档，以及实际子进程接收到的全部参数，真实窗口专项首验通过。打印新增内存绘制检查，分别核验只有 EXT_PART 或只有 NAME_PART 显示文字。打印像素对照首验失败、随后连续 10 次通过；首验原因未证实。两张对照页改用独立位图和绘图上下文，保留原有像素断言后，最新构建的 3 项关联测试全部通过，打印专项再次连续 10 次通过（42.06 秒），全部 47 项专项及完整编辑器回归也通过。最终结论以最新构建的整轮结果为依据。

本轮构建与日志目录：`/Users/bytedance/.local/state/notepadsharp-file-vars-fix-20261215`。`before-probe-run.log`、`after-probe-run.log` 及对应源码指纹保留改前失败、改后通过证据；探针程序与 Unicode 软链接均在退出时删除。当前没有提交、推送。

完整专项首轮 46/47 通过；文件操作专项连续三次在原生文件拖放后异常退出、未返回结果报告，均不计为通过。两次运行中采集的调用栈都停在 `NativeEditor::notification` 的超大字符串复制：Scintilla `URIDropped` 只定义 NUL 结尾的 `text`，其 `length` 只属于 `Modified` 通知，原接收层错误读取了拖放通知未初始化的长度。现仅为 `URIDropped` 跳过无效字段并按 NUL 读取文本；已有文件操作用例追加 `length = 1`，要求仍接收完整路径，同时保留真实 Cocoa 普通和分页文件拖放检查。该附带修复重新编译后，文件操作独立专项通过（20.59 秒），最新完整专项 47/47 通过（805.53 秒），其中文件操作通过（13.95 秒）。

首轮专项日志、指纹和体积记录已保留为 `specials-first-run*`；两次独立失败为 `file-operations-retry.log`、`file-operations-sampled.log`，调用栈为 `file-operations-sample-{15,55}.txt`。系统统一日志存储无法读取，且没有对应测试进程崩溃报告；不根据其它系统进程的故障报告推断本次原因。

### 最终验收结果

以下结果均来自本次修复后的同一源码和构建，未沿用上一轮的专项或完整回归成绩。

| 验收 | 结果 | 日志 |
|---|---|---|
| 应用、磁盘测试、编辑器测试三个目标编译 | 全部通过 | `final-build.log` |
| 第 5 项关联测试 | 3/3 通过，23.16 秒 | `focused.log` |
| 打印专项连续复验 | 10/10 通过，42.06 秒 | `print-isolated-repeat.log` |
| 全部专项 | 47/47 通过，805.53 秒 | `specials.log` |
| 完整磁盘回归 | 通过，82.59 秒 | `disk.log` |
| 完整编辑器回归 | 通过，1920.57 秒 | `editor.log` |

`final-results.json` 汇总上述结果；四个阶段的开始和结束指纹完全一致，共覆盖 508 个源码及构建输入文件和三个二进制。142 次空间样本的最高值为 1,701,340 KiB（约 1.62 GiB），口径为整个工作区、本轮构建与证据目录、活动测试夹具，低于 2 GiB 上限。本轮构建约 406.5 MiB，过程证据约 1.42 MiB，低于 64 MiB 上限。三次失败运行遗留的夹具各约 52 KiB，已按日志中的测试 PID 核对并清理；测试与启动器临时目录均为零。用户原有构建、IDE 配置和其它文件保留。

可运行应用：`/Users/bytedance/.local/state/notepadsharp-file-vars-fix-20261215/build/notepadSharp.app`。原版规则仍以固定源码、官方说明及微软二进制静态分析为依据，本轮未执行 Windows 原生 API、Notepad++ GUI 或实体打印机验收。其它四类差异保持原状态；第 5 项的完成不代表全部非插件功能已对齐。
