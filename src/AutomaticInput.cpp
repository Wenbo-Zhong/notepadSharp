#include "AutomaticInput.h"
#include "Scintilla.h"
#include <algorithm>
#include <cctype>
#include <set>

void AutomaticInputState::modified(intptr_t position,intptr_t length,int flags) {
    if (flags&(SC_PERFORMED_UNDO|SC_PERFORMED_REDO)) { closings.clear(); return; }
    if (flags&SC_MOD_DELETETEXT) {
        closings.erase(std::remove_if(closings.begin(),closings.end(),[&](const Closing &c) {
            return position < c.position+static_cast<intptr_t>(c.text.size()) && position+length > c.position;
        }),closings.end());
        for (auto &c : closings) if (c.position >= position+length) c.position -= length;
    }
    if (flags&SC_MOD_INSERTTEXT) for (auto &c : closings) if (c.position >= position) c.position += length;
}
bool insertAutomaticInput(const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> &send,
    int character,const std::string &language,const CompletionSettings &settings,
    const ResourceLimits &limits,AutomaticInputState &state,std::string &error) {
    if (character < 0 || character > 0x10ffff || !send(SCI_GETSELECTIONEMPTY,0,0) ||
        send(SCI_GETREADONLY,0,0) || send(SCI_GETSELECTIONS,0,0) != 1) return false;
    std::string typed;
    if (character < 128) typed += char(character);
    else if (character < 2048) { typed += char(0xc0|(character>>6)); typed += char(0x80|(character&63)); }
    else if (character < 65536) {
        typed += char(0xe0|(character>>12)); typed += char(0x80|((character>>6)&63)); typed += char(0x80|(character&63));
    } else {
        typed += char(0xf0|(character>>18)); typed += char(0x80|((character>>12)&63));
        typed += char(0x80|((character>>6)&63)); typed += char(0x80|(character&63));
    }
    const auto caret = send(SCI_GETCURRENTPOS,0,0),start = caret-static_cast<intptr_t>(typed.size());
    if (start < 0) return false;
    auto get = [&](intptr_t p) { return p < 0 ? char(0) : char(send(SCI_GETCHARAT,p,0)); };
    auto blank = [](char c) { return !c || c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    const auto previous = get(start-1),next = get(caret);
    auto read = [&](intptr_t begin,intptr_t end) {
        std::string result(static_cast<size_t>(end-begin)+1,'\0');
        Sci_TextRangeFull range{{begin,end},result.data()};
        send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range)); result.pop_back(); return result;
    };
    for (auto it = state.closings.begin();it != state.closings.end();++it) {
        if (it->position == caret && it->text == typed &&
            read(caret,caret+typed.size()) == typed) {
            state.closings.erase(it);
            send(SCI_DELETERANGE,start,typed.size()); send(SCI_GOTOPOS,start+typed.size(),0); return true;
        }
    }
    std::string closing;
    for (const auto &pair : settings.customPairs)
        if (!pair.first.empty() && typed == pair.first && blank(next)) { closing = pair.second; break; }
    if (closing.empty()) {
        const std::string opens = "([{\"'",closes = ")]}\"'";
        const auto index = opens.find(typed);
        const bool nextClose = next == ')' || next == ']' || next == '}';
        if (typed.size() == 1 && index != std::string::npos && settings.pairs[index]) {
            const bool previousOpen = previous == '(' || previous == '[' || previous == '{';
            const bool sandwich = (previous == '(' && next == ')') || (previous == '[' && next == ']') || (previous == '{' && next == '}');
            const bool permitted = index < 3 ? blank(next) || nextClose :
                (blank(previous) && blank(next)) || sandwich || (previousOpen && blank(next)) || (blank(previous) && nextClose);
            if (permitted) closing += closes[index];
        }
    }
    const bool html = language == "html" || language == "hypertext";
    if (closing.empty() && typed == ">" && settings.tagClosing && (html || language == "xml")) {
        if (html && send(SCI_GETSTYLEAT,start,0) >= 40) return false;
        const auto budget = ResourceLimits::mib(limits.completionMemoryMiB);
        intptr_t begin = -1; char quote = 0; uint64_t scanned = 0;
        for (intptr_t p = start-1;p >= 0;--p) {
            if (++scanned > budget) { error = "标签自动闭合超过补全内存预算。"; return false; }
            const char c = get(p);
            if (quote) { if (c == quote) quote = 0; continue; }
            if (c == '"' || c == '\'') { quote = c; continue; }
            if (c == '>') return false;
            if (c == '<') { begin = p; break; }
        }
        if (begin < 0) return false;
        const auto tag = read(begin+1,start);
        if (tag.empty() || tag[0] == '/' || tag[0] == '!' || tag[0] == '?' ||
            tag.find_last_not_of(" \t\r\n") == std::string::npos ||
            tag[tag.find_last_not_of(" \t\r\n")] == '/') return false;
        size_t end = 0;
        while (end < tag.size() && (static_cast<unsigned char>(tag[end]) >= 128 ||
            std::isalnum(static_cast<unsigned char>(tag[end])) || tag[end] == '_' || tag[end] == ':' || tag[end] == '-' || tag[end] == '.')) ++end;
        if (!end || (end < tag.size() && !std::isspace(static_cast<unsigned char>(tag[end])))) return false;
        const auto name = tag.substr(0,end);
        if (html) {
            std::string lower = name;
            for (char &c : lower) c = char(std::tolower(static_cast<unsigned char>(c)));
            static const std::set<std::string> voids{"area","base","br","col","embed","hr","img","input","keygen","link","meta","param","source","track","wbr"};
            if (voids.count(lower)) return false;
        }
        closing = "</"+name+">";
        const auto length = send(SCI_GETLENGTH,0,0);
        if (caret+static_cast<intptr_t>(closing.size()) <= length && read(caret,caret+closing.size()) == closing) return false;
    }
    if (closing.empty()) return false;
    if (closing.size() <= 4 && state.closings.size() >=
        ResourceLimits::mib(limits.completionMemoryMiB)/(sizeof(AutomaticInputState::Closing)+4)) {
        error = "自动插入跟踪位置超过补全内存预算。"; return false;
    }
    send(SCI_INSERTTEXT,caret,reinterpret_cast<intptr_t>(closing.c_str())); send(SCI_GOTOPOS,caret,0);
    if (closing.size() <= 4) state.closings.push_back({caret,closing});
    return true;
}
