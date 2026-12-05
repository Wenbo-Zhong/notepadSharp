#pragma once
#include "Scintilla.h"
#include "Settings.h"
#include "DiskSyntax.h"
#include <string>
#include "OriginalCharacterRepresentations.inc"
#include "ChangeHistoryCommands.h"
#include "VisualDecorations.h"
#include "NotepadSharpExtensions.h"

template<class Send>
void updateLineNumberMargin(const Send &send,bool shown,bool dynamic,
    uint64_t totalLines = 0,uint64_t firstDocumentLine = 1,bool hexadecimal = false) {
    intptr_t width = 0;
    if (shown) {
        const auto count = std::max<intptr_t>(1,send(SCI_GETLINECOUNT,0,0));
        uint64_t last = std::max(totalLines,firstDocumentLine-1+uint64_t(count));
        if (dynamic && !hexadecimal) {
            const auto lastVisible = send(SCI_GETFIRSTVISIBLELINE,0,0)+send(SCI_LINESONSCREEN,0,0)+1;
            auto row = send(SCI_DOCLINEFROMVISIBLE,lastVisible,0);
            if (row < 0) row = count-1;
            last = firstDocumentLine-1+static_cast<uint64_t>(row);
        }
        const size_t digits = hexadecimal ? 16 : std::max<size_t>(dynamic ? 3 : 4,std::to_string(last).size());
        width = 8+digits*send(SCI_TEXTWIDTH,STYLE_LINENUMBER,reinterpret_cast<intptr_t>("8"));
    }
    if (send(SCI_GETMARGINWIDTHN,0,0) != width) send(SCI_SETMARGINWIDTHN,0,width);
}

template<class Send>
void applyFoldMarkers(const Send &send,const EditorSettings &settings) {
    constexpr int markers[]{SC_MARKNUM_FOLDEROPEN,SC_MARKNUM_FOLDER,SC_MARKNUM_FOLDERSUB,SC_MARKNUM_FOLDERTAIL,
        SC_MARKNUM_FOLDEREND,SC_MARKNUM_FOLDEROPENMID,SC_MARKNUM_FOLDERMIDTAIL};
    constexpr int symbols[][7] = {
        {SC_MARK_MINUS,SC_MARK_PLUS,SC_MARK_EMPTY,SC_MARK_EMPTY,SC_MARK_EMPTY,SC_MARK_EMPTY,SC_MARK_EMPTY},
        {SC_MARK_ARROWDOWN,SC_MARK_ARROW,SC_MARK_EMPTY,SC_MARK_EMPTY,SC_MARK_EMPTY,SC_MARK_EMPTY,SC_MARK_EMPTY},
        {SC_MARK_CIRCLEMINUS,SC_MARK_CIRCLEPLUS,SC_MARK_VLINE,SC_MARK_LCORNERCURVE,SC_MARK_CIRCLEPLUSCONNECTED,
            SC_MARK_CIRCLEMINUSCONNECTED,SC_MARK_TCORNERCURVE},
        {SC_MARK_BOXMINUS,SC_MARK_BOXPLUS,SC_MARK_VLINE,SC_MARK_LCORNER,SC_MARK_BOXPLUSCONNECTED,
            SC_MARK_BOXMINUSCONNECTED,SC_MARK_TCORNER}
    };
    int foreground = 0xffffff,background = 0x808080,active = 0x0000ff;
    for (const auto &style : settings.styles) if (style.lexer == "*") {
        if (style.name == "Fold") {
            if (style.background >= 0) foreground = style.background;
            if (style.foreground >= 0) background = style.foreground;
        } else if (style.name == "Fold active" && style.foreground >= 0) active = style.foreground;
    }
    const int style = settings.foldMarkerStyle == 4 ? 3 : settings.foldMarkerStyle;
    for (size_t n = 0;n < std::size(markers);++n) {
        send(SCI_MARKERDEFINE,markers[n],symbols[style][n]);
        send(SCI_MARKERSETFORE,markers[n],foreground); send(SCI_MARKERSETBACK,markers[n],background);
        send(SCI_MARKERSETBACKSELECTED,markers[n],active);
    }
    send(SCI_MARKERENABLEHIGHLIGHT,1,0);
    send(SCI_SETMARGINWIDTHN,3,settings.foldMarkerStyle == 4 ? 0 : 14);
}

inline int indentationGuideMode(const std::string &language,bool shown) {
    if (!shown) return SC_IV_NONE;
    // ScintillaEditView::isPythonStyleIndentation in the original editor.
    for (const auto *name : {"python","coffeescript","haskell","c","cpp","objc","cs","java",
        "php","javascript","javascript.js","makefile","asn1","gdscript"})
        if (language == name) return SC_IV_LOOKFORWARD;
    return SC_IV_LOOKBOTH;
}

template<class Send>
void applySyntaxIndent(const Send &send,const SyntaxConfiguration &syntax,const EditorSettings &settings) {
    auto indent = effectiveLanguageIndent(settings,syntaxThemeLanguage(syntax.properties,syntax.lexer));
    indent.tabWidth = syntax.tabWidth;
    for (const auto &[key,value] : syntax.properties) {
        if (key == "notepadsharp.indent.useTabs") indent.useTabs = value == "1";
        if (key == "notepadsharp.indent.backspaceUnindent") indent.backspaceUnindent = value == "1";
    }
    send(SCI_SETTABWIDTH,indent.tabWidth,0); send(SCI_SETINDENT,indent.tabWidth,0);
    send(SCI_SETUSETABS,indent.useTabs,0); send(SCI_SETBACKSPACEUNINDENTS,indent.backspaceUnindent,0);
}

template<class Send>
void applyCharacterDisplay(const Send &send,const EditorSettings &s) {
    const auto colour = [&](const char *name) {
        int value = 0xc0c0c0; // ScintillaEditView's liteGrey fallback, in COLORREF order.
        for (const auto &style : s.styles)
            if (style.lexer == "*" && style.name == name && style.foreground >= 0) value = style.foreground;
        return static_cast<uint32_t>(value)|UINT32_C(0xff000000);
    };
    const auto representation = [&](const char *character,const char *label,int appearance,uint32_t foreground) {
        const auto key = reinterpret_cast<uintptr_t>(character);
        send(SCI_SETREPRESENTATION,key,reinterpret_cast<intptr_t>(label));
        // Setting a colour also sets the COLOUR flag: apply the requested appearance last.
        send(SCI_SETREPRESENTATIONCOLOUR,key,foreground);
        send(SCI_SETREPRESENTATIONAPPEARANCE,key,appearance);
    };
    const auto npcColour = colour("Non-printing characters custom color");
    const int npcAppearance = SC_REPRESENTATION_BLOB|(s.nonPrintingCustomColour ? SC_REPRESENTATION_COLOUR : 0);
    for (const auto &character : nonPrintingCharacters) {
        if (s.nonPrinting)
            representation(character[0],character[s.nonPrintingMode],npcAppearance,npcColour);
        else send(SCI_CLEARREPRESENTATION,reinterpret_cast<uintptr_t>(character[0]),0);
    }
    for (const auto &character : controlCharacters) {
        const bool shared = s.nonPrintingIncludeControls;
        representation(character[0],s.controlCharacters ? character[shared ? s.nonPrintingMode : 1] : "\xE2\x80\x8B",
            s.controlCharacters ? (shared ? npcAppearance : SC_REPRESENTATION_BLOB) : SC_REPRESENTATION_PLAIN,
            shared ? npcColour : UINT32_C(0xffc0c0c0));
    }
    const int eolAppearance = (s.eolDisplayMode%2 ? SC_REPRESENTATION_BLOB : SC_REPRESENTATION_PLAIN)|
        (s.eolDisplayMode >= 2 ? SC_REPRESENTATION_COLOUR : 0);
    for (const auto *character : {"\r","\n"}) {
        send(SCI_SETREPRESENTATIONCOLOUR,reinterpret_cast<uintptr_t>(character),colour("EOL custom color"));
        send(SCI_SETREPRESENTATIONAPPEARANCE,reinterpret_cast<uintptr_t>(character),eolAppearance);
    }
}

template<class Send>
void applyPortableViewPreferences(const Send &send,const EditorSettings &s,bool includeInput = true,bool nativeHistory = true) {
    configureDecorations(send,s);
    applyFoldMarkers(send,s);
    send(NS_SCI_SETRIGHTCLICKKEEPSSELECTION,s.rightClickKeepsSelection,0);
    send(SCI_SETCHARSDEFAULT,0,0);
    if (!s.wordCharsDefault) {
        std::string chars = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_"+s.wordChars;
        send(SCI_SETWORDCHARS,0,reinterpret_cast<intptr_t>(chars.c_str()));
    }
    send(SCI_MULTIEDGECLEARALL,0,0);
    std::istringstream columns(s.edgeColumns); std::vector<int> edges;
    for (int column;columns >> column;) edges.push_back(column);
    send(SCI_SETEDGEMODE,edges.empty() ? EDGE_NONE : s.edgeBackground ? EDGE_BACKGROUND : EDGE_MULTILINE,0);
    if (!edges.empty()) send(SCI_SETEDGECOLUMN,edges.front(),0);
    for (int column : edges) send(SCI_MULTIEDGEADDLINE,column,send(SCI_GETEDGECOLOUR,0,0));
    configureChangeHistory(send,s.changeHistory,nativeHistory);
    const char *names[]{"Change History revert origin","Change History saved","Change History modified","Change History revert modified"};
    const int defaults[]{0xbfa040,0x00a000,0x0080ff,0x00c0a0};
    int margin = 0xe0e0e0;
    for (const auto &style : s.styles)
        if (style.lexer == "*" && style.name == "Change History margin" && style.background >= 0) margin = style.background;
    send(SCI_SETMARGINBACKN,2,margin);
    for (int n = 0;n < 4;++n) {
        int fore = defaults[n],back = fore;
        for (const auto &style : s.styles) if (style.lexer == "*" && style.name == names[n]) {
            if (style.foreground >= 0) fore = style.foreground;
            if (style.background >= 0) back = style.background;
        }
        send(SCI_MARKERSETFORE,21+n,fore); send(SCI_MARKERSETBACK,21+n,back);
        send(SCI_INDICSETFORE,36+n*2,fore); send(SCI_INDICSETFORE,37+n*2,fore);
    }
    send(SCI_SETCARETWIDTH,s.caretWidth,0); send(SCI_SETCARETPERIOD,s.caretBlink,0);
    send(SCI_SETWRAPINDENTMODE,s.wrapIndentMode == 1 ? SC_WRAPINDENT_SAME :
        s.wrapIndentMode == 2 ? SC_WRAPINDENT_INDENT : SC_WRAPINDENT_FIXED,0);
    if (includeInput) {
        send(SCI_SETVIRTUALSPACEOPTIONS,s.virtualSpace ? SCVS_USERACCESSIBLE|SCVS_RECTANGULARSELECTION :
            SCVS_RECTANGULARSELECTION,0);
        send(SCI_SETMULTIPLESELECTION,s.multipleSelection,0);
        send(NS_SCI_SETKEYBOARDOPTIONS,(s.blockControlCharacterInput ? NS_KEYBOARD_BLOCK_C0 : 0)|
            (s.multipleSelection && s.columnSelectionToMultiEdit ? NS_KEYBOARD_COLUMN_TO_MULTI : 0),0);
        send(NS_SCI_SETDRAGDROPENABLED,!s.disableSelectedTextDragDrop,0);
    }
    send(SCI_SETENDATLASTLINE,!s.scrollBeyondLastLine,0);
    send(SCI_SETBACKSPACEUNINDENTS,s.backspaceUnindent,0);
    send(SCI_SETCARETLINEVISIBLE,s.currentLineMode != 0,0);
    send(SCI_SETCARETLINEFRAME,s.currentLineMode == 2 ? s.currentLineFrame : 0,0);
    applyCharacterDisplay(send,s);
}
