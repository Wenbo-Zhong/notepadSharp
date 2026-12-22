# 自有界面文字

Notepad++ 原版语言资源继续按原编号读取。NotepadSharp 自有文字使用独立目录，避免冒用原版不存在的键。

在导入的 `Native-Langue` 下增加 `NotepadSharp`：

```xml
<NotepadPlus>
  <Native-Langue name="My language" RTL="yes" editZoneRTL="no">
    <NotepadSharp>
      <Text source="文件比较与合并" value="Compare and merge files"/>
      <Text source="保存左侧" value="Save left"/>
      <Text source="同步模式" value="Sync mode"/>
    </NotepadSharp>
    <MiscStrings>
      <notepadsharp-refresh value="Refresh"/>
      <notepadsharp-markdown-title value="Markdown preview"/>
      <notepadsharp-preview-title value="Print preview"/>
      <notepadsharp-preview-close value="Close"/>
      <notepadsharp-preview-first value="First page"/>
      <notepadsharp-preview-previous value="Previous page"/>
      <notepadsharp-preview-next value="Next page"/>
      <notepadsharp-preview-last value="Last page"/>
      <notepadsharp-preview-print value="Print"/>
      <notepadsharp-preview-zoom-in value="Zoom in"/>
      <notepadsharp-preview-zoom-out value="Zoom out"/>
      <notepadsharp-preview-status-pages value="Page $PAGE$ of $PAGES$"/>
      <notepadsharp-preview-status-page value="Page $PAGE$"/>
    </MiscStrings>
  </Native-Langue>
</NotepadPlus>
```

`Text` 按原始界面文字匹配标题、按钮、复选框、静态说明、列表列名、选项和提示。比较差异行、差异数量和目录比较/同步进度使用带 `$COUNT$` 等占位符的原文模板，替换值不会再次被当成占位符解释。历史列表类型及空列表提示也随语言刷新。编辑器正文、编辑框输入、历史版本内容及比较左右数据不参与通用替换。菜单及已有原版对话框仍使用原资源翻译。`showInterfaceMessage` 使用当前窗口的自有目录翻译消息标题与正文。

语言发布后会刷新已经打开的窗口。控件身份、输入、勾选、列表选择和打印缩放不因翻译改变。打印状态使用 `$PAGE$` 和 `$PAGES$` 字面占位符，允许调整顺序。比较区保持物理左右身份；其操作按钮可随界面方向排列。

自有目录经过同一元数据限额校验并随设置保存。重复或缺少原文、缺少译文的条目会拒绝导入，原设置保留。未提供译文的内容保留原文；英文界面另带常用自有静态文字。该机制不等于已提供所有语言的完整译文，动态业务错误与格式化状态仍需各功能显式提供文字模板。
