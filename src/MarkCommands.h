#pragma once
#include "App.h"
#include "Scintilla.h"
#include <array>
#include <algorithm>

enum class MarkAction { All, One, Clear, Next, Previous, Copy, ClearGroups, CopyGroups };
struct MarkCommand { MarkAction action; int group; };
inline bool markCommandId(int c) { return c >= CmdMarkGroup1 && c <= CmdCopySearchMarks; }
inline MarkCommand describeMarkCommand(int c) {
    if (c >= CmdMarkGroup1 && c <= CmdMarkGroup5) return {MarkAction::All,c-CmdMarkGroup1};
    if (c >= CmdMarkOne1 && c <= CmdMarkOne5) return {MarkAction::One,c-CmdMarkOne1};
    if (c >= CmdClearGroup1 && c <= CmdClearGroup5) return {MarkAction::Clear,c-CmdClearGroup1};
    if (c >= CmdNextGroup1 && c <= CmdNextGroup5) return {MarkAction::Next,c-CmdNextGroup1};
    if (c >= CmdPreviousGroup1 && c <= CmdPreviousGroup5) return {MarkAction::Previous,c-CmdPreviousGroup1};
    if (c >= CmdCopyGroup1 && c <= CmdCopyGroup5) return {MarkAction::Copy,c-CmdCopyGroup1};
    if (c == CmdNextSearchMark) return {MarkAction::Next,5};
    if (c == CmdPreviousSearchMark) return {MarkAction::Previous,5};
    if (c == CmdCopySearchMarks) return {MarkAction::Copy,5};
    return {c == CmdClearMarkGroups ? MarkAction::ClearGroups : MarkAction::CopyGroups,0};
}
inline std::string joinMarkedText(const std::vector<std::string> &texts,uint64_t budget,std::string &error) {
    const bool multiline = std::any_of(texts.begin(),texts.end(),[](const auto &s) { return s.find_first_of("\r\n") != std::string::npos; });
    const std::string separator = multiline && texts.size() > 1 ? "\r\n----\r\n" : "\r\n";
    std::string result;
    for (const auto &s : texts) {
        if (s.size()+result.size()+separator.size()+2 > budget) {
            error = "复制标记文本超过选区资源预算，剪贴板保留。"; return {};
        }
        if (!result.empty()) result += separator;
        result += s;
    }
    if (texts.size() > 1) result += "\r\n";
    return result;
}
inline int markIndicator(int group) { return group == 5 ? 8 : 25-group; }
inline constexpr std::array<int,5> markColours = {0xFFFF00,0x0080FF,0x00FFFF,0xFF0080,0x008000}; // Scintilla BGR.
template<class Range>
size_t previousMarkIndex(const std::vector<Range> &ranges,intptr_t caret) {
    auto at = std::lower_bound(ranges.begin(),ranges.end(),caret,[](const auto &r,intptr_t p) { return r.first < p; });
    if (at != ranges.begin() && std::prev(at)->second > caret) --at;
    return at == ranges.begin() ? ranges.size()-1 : size_t(std::prev(at)-ranges.begin());
}
template<class Send>
void configureMarkIndicators(Send send,const EditorSettings &settings = {}) {
    for (int n = 0;n < 5;++n) {
        const auto indicator = markIndicator(n);
        send(SCI_INDICSETSTYLE,indicator,INDIC_ROUNDBOX);
        send(SCI_INDICSETFORE,indicator,themeIndicatorColour(settings,indicator,markColours[n]));
        send(SCI_INDICSETALPHA,indicator,100);
        send(SCI_INDICSETUNDER,indicator,true);
    }
}
template<class Send>
std::vector<std::pair<intptr_t,intptr_t>> indicatorRanges(Send send,int group) {
    std::vector<std::pair<intptr_t,intptr_t>> ranges;
    const auto length = send(SCI_GETLENGTH,0,0);
    const auto indicator = markIndicator(group);
    for (intptr_t p = 0;p < length;) {
        const auto end = send(SCI_INDICATOREND,indicator,p);
        if (end <= p) break;
        if (send(SCI_INDICATORVALUEAT,indicator,p)) ranges.emplace_back(p,end);
        p = end;
    }
    return ranges;
}
