# Notepad-- 代码复用

上游：[cxasm/notepad--](https://github.com/cxasm/notepad--)。
固定提交：`13aa4d74dbb614aca6e2061013ac7f98c0ca5da0`。
许可：GNU GPL version 3；完整正文见项目根目录 `COPYING`。
原作者：Notepad-- 项目的 cxasm 及贡献者；以下上游文件没有单独的版权头，保留仓库署名，不冒称为 NotepadSharp 原创。

本次复用仅涉及上游明确公开的批处理源码，不包含商业比较插件：

| 上游源码 | 复用范围 | 本项目位置 |
|---|---|---|
| `src/batchfindreplace.cpp`、`src/findwin.cpp` | 多组查找/替换表格的数据组织、空白分词、规则交换、按顺序原文替换及非重叠匹配 | `src/NddBatch.cpp`、`platform/wx/NddBatchDialog.h`、`ui/wx/NddBatchDialog.cpp` |
| `src/renamewin.cpp` | 文件名称的前后缀操作、大小写转换、扩展名替换和目录筛选流程 | `src/NddBatch.cpp`、批处理窗口 |
| `src/encodeconvert.cpp` | 目录编码扫描、按扩展名筛选和批量转码流程 | `src/NddBatch.cpp`、批处理窗口 |

修改者：NotepadSharp contributors，2026-12-23。
适配：Qt 控件改为 wxWidgets；文件与编码操作复用项目共享内核；加入资源预算、预览和取消、源内容复核及目标冲突保护；不引入 Qt 依赖。名称操作保留多点名称的完整名称部分，并避免给无扩展名文件添加末尾点号。转码采用严格编码器，检测不确定时要求手动指定源编码；超过预算的文件保留原文并给出逐文件原因。

上游文件链接均可通过上述固定提交的 `https://github.com/cxasm/notepad--/blob/<commit>/<path>` 获取。实际交付范围与验证结果记录在 `docs/gpl-batch-verification.md`。
