# GPLv3 与 Notepad-- 批处理移植

本轮按“复用上游代码，应用许可证改为 GPL 3”的授权执行。Notepad-- 固定提交为 `13aa4d74dbb614aca6e2061013ac7f98c0ca5da0`；原作者 cxasm 及贡献者。根目录 `COPYING` 是未经修改的 GPLv3 正文，`LICENSE.txt` 声明 `GPL-3.0-only`，README 与关于窗口同步；第三方组件保留各自许可证。应用构建将正文、应用声明及 Notepad-- 来源说明放入 `licenses`。

Scintilla/Lexilla 原始许可继续保留；已补入当前构建环境 wxWidgets 3.3.4 的官方 wxWindows Library Licence 3.1 与 LGPLv2 正文，仅保存许可证，不引入新的 wxWidgets 源码或二进制。打包规则保留这些组件许可，安装器许可页使用 GPLv3 正文；构建完成后核验包内文件。

## 实际移植范围

| 功能 | 上游代码 | 本项目入口与实现 |
|---|---|---|
| 多规则查找、替换和标记 | `batchfindreplace.cpp`、`findwin.cpp` 的空白分词、两列表格、交换、INI 导入导出、按表格顺序原文替换、按关键词长度推进的非重叠匹配 | 工具 → 多规则查找与替换；`src/NddBatch.cpp`、`ui/wx/NddBatch.cpp`、`ui/wx/NddBatchDialog.cpp` |
| 目录批量重命名 | `renamewin.cpp` 的增加/删除前后缀、Unicode 大小写、扩展名替换、过滤及子目录处理 | 工具 → 目录批量重命名；上述共享内核与窗口 |
| 目录批量转码 | `encodeconvert.cpp` 的目录扫描、扩展名筛选、源编码与目标编码比较及逐文件转换流程 | 工具 → 目录批量转码；使用项目 `TextEncoding` 严格编解码及 `AtomicFile` 检查后发布 |

Qt 控件与事件改为 wxWidgets，未增加 Qt 依赖。上游的规则判断和顺序已移入实际编译、实际调用的共享代码；没有将未接入的上游文件作为功能交付。

普通文档替换在最多 8 MiB 的快照上完成，整批成功后应用，可一次撤销；分页文档使用磁盘快照与现有全文替换内核，整批成功后一次接纳，保留撤销。查找结果接入搜索结果面板；标记接入普通/分页编辑区，窗口提供清除入口。匹配为原文、区分大小写，不解释正则或替换格式。

目录写操作先展示预览，再由窗口执行。拒绝覆盖已存在的目标；预览和执行均排除已打开文件；重新核对源文件大小、时间与 SHA-256；不遍历符号链接目录；资源不足、检测不确定、有损编码或取消均给出原因。单文件与转换结果最多 16 MiB，目录最多 20000 个条目、累计读取最多 1 GiB。目录执行按文件独立完成；取消保留已完成的操作，不承诺整目录回滚。

与上游的明确适配差异：完整保留多点文件名称；无扩展名文件不附加尾点；目标名冲突不覆盖；编码不确定时可指定源编码；严格拒绝不可表示字符。原版商业比较插件未复用。

## 验证

新增 `tests/NddBatchTests.h` 随 `additional_parity_acceptance` 与完整编辑器回归执行，覆盖真实表格按钮、三项主菜单窗口入口、普通与分页替换及整次撤销、标记与清除、INI、Unicode 名称、冲突、源内容变化、过滤、递归、取消和无损转码。

最终版本三个目标 `notepadSharp`、`editor_tests`、`disk_tests` 编译通过；新增批处理验收所在的 `additional_parity_acceptance` 单独执行通过（20.19 秒）。同一版本随后完成全部 49 项 CTest，结果如下；耗时取验收脚本记录的命令实际耗时。

| 回归组 | 结果 | 耗时 |
|---|---|---|
| 专项 | 47/47 通过，包含批处理核心与真实窗口验收 | 587.01 秒 |
| 完整磁盘 `disk_documents` | 通过 | 62.61 秒 |
| 完整编辑器 `editor_behavior` | 通过 | 454.81 秒 |

三组累计命令耗时 1104.43 秒。验收前后核对 `src`、`platform`、`ui`、`tests`、`cmake` 与 `CMakeLists.txt` 中共 528 个文件及三个可执行文件的 SHA-256，全部一致。每 20 秒采样工作区、既有构建、任务产物和测试临时目录，合计峰值为 903212 KiB（882.04 MiB），低于 2 GiB；收尾时任务产物为 3152 KiB。全程复用既有构建，没有创建构建副本。

应用包内 GPLv3 正文、应用声明、Notepad-- 来源说明、Scintilla 与 Lexilla 许可、wxWidgets 两份许可正文及来源说明，共 8 份文件与源码逐字节一致。`CPackConfig.cmake` 的安装器许可页指向根目录 `COPYING`。已用实际应用二进制的符号表确认包含 `NddBatch::preview/execute/processText/processDisk` 与 `MainFrame::RunBatchRules`，动态依赖未出现 Qt。

最终代码将查找结果的全文哈希固定为每次操作只计算一次；窗口说明分行显示；菜单编号使用 9000～9002，避免与 wxWidgets 系统编号重叠。上述修改均包含在本次完整回归版本中；此前中止的回归不计为通过。

完整证据位于 `/Users/bytedance/.local/state/notepadsharp-feature-audit-20261223/`：`build-gpl-final2.log`、`focused-gpl-final2.log`、`validation-gpl-final2.log`、`gpl-{specials,disk,editor}.log`、各组 `*-result.json`、总结果 `gpl-result.json`、前后 `gpl-{start,end}-hashes.json` 及采样记录 `gpl-size.jsonl`。代码与文档尚未提交或推送。

## 仍未处理

`docs/feature-gaps-20261223.md` 的第 4～8 项仍保留：单实例策略、文档悬停预览、托盘、剩余偏好迁移、定期更新与安装包发布。Windows/Linux 系统验收不在本轮 macOS 结果中。
