#pragma once
#include "ColumnDialog.h"
#include "CaseConversion.h"
#include "LineTransforms.h"

inline bool diskNativeLineCommand(int command) { return command >= CmdSplitLines && command <= CmdDateTimeCustom; }

inline Command diskMacroCommand(const MacroStep &step) {
    if (step.kind == 1) return static_cast<Command>(step.message);
    if (step.kind != 0) return static_cast<Command>(0);
    switch (step.message) {
    case SCI_UPPERCASE: return CmdUpperCase;
    case SCI_LOWERCASE: return CmdLowerCase;
    case SCI_SELECTIONDUPLICATE: return CmdDuplicateLine;
    case SCI_LINEDELETE: return CmdDeleteLine;
    case SCI_MOVESELECTEDLINESUP: return CmdMoveLineUp;
    case SCI_MOVESELECTEDLINESDOWN: return CmdMoveLineDown;
    case SCI_CONVERTEOLS: return step.w == SC_EOL_CRLF ? CmdEolCRLF : step.w == SC_EOL_CR ? CmdEolCR : CmdEolLF;
    case SCI_SELECTALL: return CmdSelectAll;
    case SCI_CLEAR: return CmdDelete;
    case SCI_COPY: return CmdCopy;
    case SCI_CUT: return CmdCut;
    default: return static_cast<Command>(0);
    }
}
inline void DiskEditorFrame::transformText(Command command) {
    if (busy_ || !document_ || editor_->send(SCI_GETREADONLY)) return;
    if (hex_) { showError("文本处理需要文本模式。"); return; }
    if (command == CmdDuplicateLine) { nativeNavigation(SCI_SELECTIONDUPLICATE); return; }
    MacroStep step; step.kind = 1; step.message = command; appendMacro(step);
    if (diskNativeLineCommand(command)) { nativeMultiple(step); return; }
    LineOrder order; bool descending;
    if (lineSortOrder(command,order,descending) && globalSelections().ranges.size() > 1) {
        if (globalSelections().rectangular()) nativeMultiple(step);
        else showError("行排序不支持多个流式选区。");
        return;
    }
    if (selectionCaseCommand(command) ||
        (globalSelections().ranges.size() > 1 && (
             command == CmdDeleteLine || command == CmdMoveLineUp || command == CmdMoveLineDown))) {
        nativeMultiple(step); return;
    }
    DiskTransformRequest request; request.command = command; runTransform(request);
}
inline void DiskEditorFrame::insertColumn(const ColumnRequest &column) {
    if (busy_ || !document_ || column.cancelled || editor_->send(SCI_GETREADONLY)) return;
    if (hex_) { showError("列插入需要文本模式。"); return; }
    if (!multiSelections_.empty() && multiSelections_.ranges.size() > 1) {
        MacroStep step; step.kind = 3; step.column = column; appendMacro(step);
        nativeMultiple(step); return;
    }
    // Rectangular page selections retain their virtual-space coordinates.
    const auto selection = selectionRange();
    if (selection.begin >= page_.begin && selection.end <= page_.end &&
        (editor_->send(SCI_GETSELECTIONS) > 1 || editor_->send(SCI_SELECTIONISRECTANGLE))) {
        MacroStep step; step.kind = 3; step.column = column; appendMacro(step);
        std::string error;
        App::executeEditorMacro(step,[this](unsigned m,uintptr_t w,intptr_t l) { return views_->activeView()->send(m,w,l); },
            document_->path(),application_ ? application_->settings() : EditorSettings{},error,&syntaxConfiguration_);
        if (!error.empty()) showError(error);
        return;
    }
    MacroStep step; step.kind = 3; step.column = column; appendMacro(step);
    DiskTransformRequest request; request.column = true; request.insertion = column; runTransform(request);
}
inline void DiskEditorFrame::runTransform(DiskTransformRequest request) {
    request.resources = playing_ ? macroLimits_ : limits_;
    request.maxLineBytes = static_cast<size_t>(ResourceLimits::mib(request.resources.transformLineMiB));
    request.runBytes = static_cast<size_t>(ResourceLimits::mib(request.resources.transformRunMiB));
    const auto range = selectionRange();
    request.begin = range.begin; request.end = range.end;
    request.caret = selectionCaret();
    request.tabWidth = static_cast<int>(editor_->send(SCI_GETTABWIDTH));
    const auto eol = editor_->send(SCI_GETEOLMODE);
    request.eol = eol == SC_EOL_CRLF ? "\r\n" : eol == SC_EOL_CR ? "\r" : "\n";
    request.lexer = syntaxConfiguration_.lexer; request.custom = syntaxConfiguration_.custom;
    request.language = syntaxThemeLanguage(syntaxConfiguration_.properties,syntaxConfiguration_.lexer);
    if (application_) {
        const auto &s = application_->settings();
        request.comments = commentSyntax(request.lexer,request.custom.get(),request.language,&s);
        request.sortOptions.locale = s.sortLocale; request.sortOptions.caseSensitive = s.sortCaseSensitive;
        request.sortOptions.digitsAsNumbers = s.sortDigitsAsNumbers;
        request.sortOptions.ignoreDiacritics = s.sortIgnoreDiacritics; request.sortOptions.ignoreSymbols = s.sortIgnoreSymbols;
    }
    if (!request.column && (request.command == CmdTrimTrailing || request.command == CmdEolCRLF ||
            request.command == CmdEolLF || request.command == CmdEolCR)) {
        const auto selection = globalSelections();
        auto result = std::make_shared<DiskSelections>();
        applyPage([this,request,selection,result] {
            start([this,request,selection,result] {
                if (!syncBookmarks()) return;
                if (transformDiskSelections(*document_,selection,request,*result,progress_,error_))
                    bookmarkDraft_ = true; // Trimming and EOL conversion preserve logical line numbers.
            },[this,request,result] {
                if (!error_.empty() || result->empty()) return;
                if (request.command != CmdTrimTrailing)
                    setLineEnding(request.command == CmdEolCRLF ? SC_EOL_CRLF : request.command == CmdEolCR ? SC_EOL_CR : SC_EOL_LF);
                marks_.clear(); publishSelections(std::move(*result));
            });
        });
        return;
    }
    const bool selected = range.begin != range.end;
    const auto caret = selectionCaret();
    const bool reversed = selectionAnchor() > caret;
    auto result = std::make_shared<DiskDocument::Match>();
    applyPage([this,request,result,selected,caret,reversed] {
        const auto version = document_->version();
        start([this,request,result] { document_->transform(request,*result,progress_,error_); },
            [this,request,result,selected,caret,reversed,version] {
                if (!error_.empty()) return;
                if (version == document_->version() &&
                    (request.command == CmdMoveLineUp || request.command == CmdMoveLineDown || request.command == CmdDeleteLine)) return;
                marks_.clear();
                if (request.command == CmdEolCRLF || request.command == CmdEolLF || request.command == CmdEolCR)
                    setLineEnding(request.command == CmdEolCRLF ? SC_EOL_CRLF : request.command == CmdEolCR ? SC_EOL_CR : SC_EOL_LF);
                const bool line = request.command == CmdMoveLineUp || request.command == CmdMoveLineDown || request.command == CmdDeleteLine;
                loadPage(selected || request.column || line ? result->begin : std::min(caret,document_->size()),
                    [this,result,selected,request,line,reversed] {
                        if (selected || request.column || line) {
                            const bool reverse = request.command == CmdDeleteLine || (request.column && request.insertion.original) ?
                                reversed : line;
                            setSelection(reverse ? result->end : result->begin,reverse ? result->begin : result->end);
                        }
                    });
            });
    });
}
inline void DiskEditorFrame::createTransformMenu(wxMenuBar *bar) {
    auto *menu = new wxMenu;
    const std::pair<const char *,Command> commands[] = {
        {"转换为大写",CmdUpperCase},{"转换为小写",CmdLowerCase},{"复制选区 / 当前行",CmdDuplicateLine},
        {"删除光标所在行",CmdDeleteLine},{"上移选中行",CmdMoveLineUp},{"下移选中行",CmdMoveLineDown},
        {"删除行尾空白（全文）",CmdTrimTrailing},{"删除行首空白",CmdTrimLeading},{"删除行首尾空白",CmdTrimBoth},
        {"删除空行",CmdRemoveEmptyLines},{"删除空白行",CmdRemoveBlankLines},{"去重（保留首次出现）",CmdUniqueLines},
        {"删除相邻重复行",CmdUniqueAdjacent},{"反转行序",CmdReverseLines},
        {"文本升序",CmdSortAsc},{"文本降序",CmdSortDesc},{"忽略大小写升序",CmdSortIgnoreCaseAsc},{"忽略大小写降序",CmdSortIgnoreCaseDesc},
        {"按长度升序",CmdSortLengthAsc},{"按长度降序",CmdSortLengthDesc},
        {"整数升序",CmdSortIntegerAsc},{"整数降序",CmdSortIntegerDesc},
        {"小数升序",CmdSortDecimalAsc},{"小数降序",CmdSortDecimalDesc},
        {"逗号小数升序",CmdSortDecimalCommaAsc},{"逗号小数降序",CmdSortDecimalCommaDesc},
        {"地区排序升序",CmdSortLocaleAsc},{"地区排序降序",CmdSortLocaleDesc},{"随机排列行",CmdSortRandom},
        {"分割行",CmdSplitLines},{"合并行",CmdJoinLines},{"上方插入空行",CmdBlankAbove},{"下方插入空行",CmdBlankBelow},
        {"短日期时间",CmdDateTimeShort},{"长日期时间",CmdDateTimeLong},{"自定义日期时间",CmdDateTimeCustom},
        {"自然升序",CmdSortNaturalAsc},{"自然降序",CmdSortNaturalDesc},
        {"Tab 转空格",CmdTabsToSpaces},{"空格转 Tab",CmdSpacesToTabs},{"缩进转 Tab",CmdIndentToTabs},
        {"切换行注释",CmdToggleComment},{"换行转空格",CmdEolsToSpaces},{"去除空白并合并行",CmdTrimAndJoin},
        {"全文换行为 CRLF",CmdEolCRLF},{"全文换行为 LF",CmdEolLF},{"全文换行为 CR",CmdEolCR},
        {"格式化 JSON",CmdFormatJson},{"格式化 XML",CmdFormatXml},{"格式化 JavaScript / JSX",CmdFormatJavascript},
        {"Base64 编码",CmdBase64Encode},{"Base64 解码",CmdBase64Decode},{"URL 编码",CmdUrlEncode},{"URL 解码",CmdUrlDecode}
    };
    for (const auto &item : commands) {
        const auto id = wxWindow::NewControlId(); menu->Append(id,DiskEditorUI::wide(item.first));
        Bind(wxEVT_MENU,[this,command=item.second](wxCommandEvent &) { if (!busy()) transformText(command); },id);
    }
    const auto id = wxWindow::NewControlId(); menu->Append(id,"列插入 / 编号…");
    Bind(wxEVT_MENU,[this](wxCommandEvent &) {
        dispatchCommand(CmdColumnEditor);
    },id);
    bar->Append(menu,"文本处理");
}
