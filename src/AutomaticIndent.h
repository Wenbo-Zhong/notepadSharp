#pragma once
#include "Settings.h"
#include "Scintilla.h"
#include "SciLexer.h"
#include <algorithm>
#include <regex>

// Notepad_plus::maintainIndentation, with owned line text and a scan budget.
template<class Send>
void maintainAutomaticIndent(const Send &send,int ch,const std::string &language,
    const EditorSettings &settings,std::string &error) {
    if (!settings.maintainIndent || send(SCI_GETREADONLY,0,0) || send(SCI_GETSELECTIONS,0,0) != 1) return;
    const auto eol = send(SCI_GETEOLMODE,0,0),caret = send(SCI_GETCURRENTPOS,0,0);
    const auto line = send(SCI_LINEFROMPOSITION,caret,0);
    auto previous = line-1;
    const bool newline = ch == (eol == SC_EOL_CR ? '\r' : '\n');
    auto empty = [&](intptr_t row) {
        return send(SCI_GETLINEENDPOSITION,row,0) == send(SCI_POSITIONFROMLINE,row,0);
    };
    if (newline && previous >= 0 && empty(previous)) return;
    uint64_t scanned = 0;
    const auto budget = ResourceLimits::mib(settings.resources.selectionTextMiB);
    while (previous >= 0 && empty(previous)) {
        if (++scanned > budget) { error = "自动缩进超过扫描资源预算。"; return; }
        --previous;
    }
    const auto indent = previous >= 0 ? send(SCI_GETLINEINDENTATION,previous,0) : 0;
    const auto width = send(SCI_GETTABWIDTH,0,0);
    auto setIndent = [&](intptr_t row,intptr_t amount) {
        const auto old = send(SCI_GETLINEINDENTPOSITION,row,0),position = send(SCI_GETCURRENTPOS,0,0);
        send(SCI_SETLINEINDENTATION,row,std::max<intptr_t>(0,amount));
        if (row == line) send(SCI_GOTOPOS,std::max(send(SCI_POSITIONFROMLINE,row,0),
            position+send(SCI_GETLINEINDENTPOSITION,row,0)-old),0);
    };
    auto lineText = [&](intptr_t row) {
        if (row < 0) return std::string();
        const auto start = send(SCI_POSITIONFROMLINE,row,0),end = send(SCI_GETLINEENDPOSITION,row,0);
        if (uint64_t(end-start) > budget-scanned) { error = "自动缩进超过行文本资源预算。"; return std::string(); }
        scanned += end-start;
        std::string text(static_cast<size_t>(end-start)+1,0);
        Sci_TextRangeFull range{{start,end},text.data()};
        send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range)); text.pop_back(); return text;
    };
    bool braces = false;
    for (const auto *name : {"c","cpp","java","cs","objc","php","javascript","javascript.js","jsp","css",
        "perl","rust","powershell","json","json5","typescript","go","swift"}) braces |= language == name;
    if (settings.maintainIndent == 2 || (!braces && language != "python")) {
        if (newline && indent > 0) setIndent(line,indent);
        return;
    }
    if (language == "python") {
        if (!newline || previous < 0) return;
        const auto text = lineText(previous);
        if (!error.empty()) return;
        static const std::regex colon(":[ \\t]*(#|$)");
        std::smatch found;
        const bool increase = std::regex_search(text,found,colon) &&
            send(SCI_GETSTYLEAT,send(SCI_POSITIONFROMLINE,previous,0)+found.position(),0) == SCE_P_OPERATOR;
        if (increase || indent > 0) setIndent(line,indent+(increase ? width : 0));
        return;
    }
    if (newline) {
        const auto prevChar = send(SCI_GETCHARAT,caret-(eol == SC_EOL_CRLF ? 3 : 2),0);
        const auto nextChar = send(SCI_GETCHARAT,caret,0);
        if (prevChar == '{') {
            if (nextChar == '}') {
                const char *ending = eol == SC_EOL_CRLF ? "\r\n" : eol == SC_EOL_CR ? "\r" : "\n";
                send(SCI_INSERTTEXT,caret,reinterpret_cast<intptr_t>(ending)); setIndent(line+1,indent);
            }
            setIndent(line,indent+width); return;
        }
        if (nextChar == '{' || language == "perl" || language == "rust" || language == "powershell" ||
            language == "json" || language == "json5") { setIndent(line,indent); return; }
        static const std::regex condition("((else[ \\t]+)?if|for|while)[ \\t]*[(].*[)][ \\t]*$|else[ \\t]*$");
        const auto text = lineText(previous);
        if (!error.empty()) return;
        if (std::regex_search(text,condition)) setIndent(line,indent+width);
        else if (indent > 0) {
            const auto before = lineText(previous-1);
            if (!error.empty()) return;
            setIndent(line,indent-(previous > 0 && std::regex_search(before,condition) ? width : 0));
        }
    } else if (ch == '{') {
        const auto start = send(SCI_POSITIONFROMLINE,line,0);
        for (intptr_t p = caret-2;p >= start && p > 0;--p) {
            if (++scanned > budget) { error = "自动缩进超过扫描资源预算。"; return; }
            const auto c = send(SCI_GETCHARAT,p,0); if (c != ' ' && c != '\t') return;
        }
        const auto text = lineText(previous);
        if (!error.empty()) return;
        const bool priorBrace = text.find_first_not_of(" \t") != std::string::npos &&
            text[text.find_first_not_of(" \t")] == '{';
        setIndent(line,indent+(priorBrace ? width : 0));
    } else if (ch == '}') {
        int balance = 0;
        for (intptr_t p = caret-2;p >= 0;--p) {
            if (++scanned > budget) { error = "自动缩进超过括号扫描资源预算。"; return; }
            const auto c = send(SCI_GETCHARAT,p,0);
            if (c == '}') ++balance;
            else if (c == '{') {
                if (!balance) {
                    const auto matched = send(SCI_LINEFROMPOSITION,p,0);
                    if (matched != line) setIndent(line,send(SCI_GETLINEINDENTATION,matched,0));
                    return;
                }
                --balance;
            }
        }
    }
}
