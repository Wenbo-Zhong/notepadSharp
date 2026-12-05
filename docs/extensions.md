# 自定义语言与脚本插件

Windows、Linux、macOS 使用同一实现和菜单。配置保存在 `--state-dir` 所指定的目录，默认使用各系统的用户配置目录。

## 自定义语言

“语言 → 定义自定义语言”可以新增、更新、删除、导入和导出语言库。点击“更新条目 / 预览”更新窗口内的条目，确认窗口后保存。取消不改写配置。扩展名以空格分隔，例如 `.dsl .规则`；两个语言不能占用相同扩展名。

每个语言支持八组关键字、八组配对分隔符、行/块注释、多字符运算符、数字前后缀/额外字符/范围和三种折叠组。UDL 2.0/2.1 XML 可导入/导出前缀关键字、跨词/跨行关键字、嵌套掩码、续行和独立字体样式。主窗口提供预览，“高级规则 / 样式与嵌套”编辑完整配置。Languages3 原子保存，读取旧 Languages1/2。

双引号中的关键字允许空格、Tab 和换行；单引号中的关键字仅允许空格和 Tab。`((a b))` 定义一个分支内的多个匹配项，`((EOL))` 定义行尾；多个起止分支按顺序配对。24 个独立样式含行/块注释、三种折叠组，可分别设置颜色、字体、字号、字重、斜体和下划线。旧库默认保持行/块注释共用样式。

着色和折叠独立实现，限制为单行 1 MiB、跨词前看/回看 64 KiB、256 层嵌套、65536 种行状态；单行、嵌套或状态超限通过 Scintilla 失败状态反馈。未配对分支、损坏 XML 或未知嵌套位拒绝导入，保留现有库。具体兼容范围与真实控件验证见 `non-plugin-parity.md`。

最多 64 个语言；每组关键字最多 32 KiB。语言库格式为 `NotepadSharpLanguages1`，扩展名 `.nsu`，完整校验后原子保存。自动语言按扩展名应用；手动选择随会话恢复。删除语言后对应文档回到自动识别。

## Lua 文档插件 API v1

插件源码必须返回带 `api_version=1` 和 `run` 函数的表：

```lua
return {
  api_version = 1,
  run = function()
    local selected, start_byte, end_byte = editor.selection()
    editor.replace(start_byte, end_byte, string.upper(selected))
    editor.log("选区处理完成")
  end
}
```

只有点击“运行”才执行源码和 `run`。载入配置、导入 `.lua`、打开普通文档和应用启动都不执行。窗口可新增、更新、删除源码、导入/导出单个 `.lua`，确认后保存插件库。

| API | 行为 |
| --- | --- |
| `editor.api_version` | 整数 1 |
| `editor.text()` | 返回当前工作快照的全部 UTF-8 字节，可包含 NUL |
| `editor.selection()` | 返回普通选区文本、起始偏移、结束偏移 |
| `editor.replace(start, end, text)` | 替换 `[start,end)`，偏移从 0 开始，以 UTF-8 字节计算，不得切开字符；选区更新为插入范围 |
| `editor.set_text(text)` | 替换工作快照全文，选区归零 |
| `editor.path()` | 返回当前文档路径，未保存文档为空 |
| `editor.log(text)` | 将 UTF-8 日志附加到插件窗口 |

快照每次修改可被后续 API 调用读取；只有整个执行成功才提交编辑器。提交前检查源内容仍与快照相同及只读状态，编辑为一次撤销动作。它不保存文件，不调用任意 Scintilla 消息，不注册开文件/保存文件等自动事件。

运行库提供 base、table、string、math、utf8 的常用函数。`io`、`os`、`package`、`require`、`debug`、`coroutine`、`load`、`loadfile`、`dofile`、`collectgarbage`、`pcall` 和 `xpcall` 不提供。为使执行预算可约束，`string.find/match/gmatch/gsub` 也不提供；当前没有正则脚本 API。`string.upper/lower` 按 Lua 的字节规则处理，Unicode 大小写转换仍使用编辑器菜单。

每插件源码最多 1 MiB，最多 64 个插件、源码合计 8 MiB。文档和输出文本最多 8 MiB，日志最多 64 KiB，Lua 分配最多 64 MiB；每 1000 条 VM 指令检查，累计最多 200 万指令或 500 ms。预算不能精确抢占单次 C 库函数，允许的接口已去除不受 VM 指令约束的模式匹配。失败不提交任何部分修改。

本接口不兼容 Notepad++ DLL、PythonScript、NppExec，也没有第三方插件市场、原生动态库 ABI 或自动事件插件。
