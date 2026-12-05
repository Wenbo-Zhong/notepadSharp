#include "LineTransforms.h"
#include <algorithm>
#include <unordered_set>
#include <cctype>
#include <map>
#include "OriginalLanguageComments.h"
#include "UdlTokens.h"

bool lineSortOrder(Command command,LineOrder &order,bool &descending) {
    descending = false;
    switch (command) {
    case CmdSortDesc: descending = true; [[fallthrough]];
    case CmdSortAsc: order = LineOrder::Lexical; return true;
    case CmdSortLengthDesc: descending = true; [[fallthrough]];
    case CmdSortLengthAsc: order = LineOrder::Length; return true;
    case CmdSortIgnoreCaseDesc: descending = true; [[fallthrough]];
    case CmdSortIgnoreCaseAsc: order = LineOrder::Folded; return true;
    case CmdSortIntegerDesc: descending = true; [[fallthrough]];
    case CmdSortIntegerAsc: order = LineOrder::Integer; return true;
    case CmdSortDecimalDesc: descending = true; [[fallthrough]];
    case CmdSortDecimalAsc: order = LineOrder::Decimal; return true;
    case CmdSortDecimalCommaDesc: descending = true; [[fallthrough]];
    case CmdSortDecimalCommaAsc: order = LineOrder::DecimalComma; return true;
    case CmdSortLocaleDesc: descending = true; [[fallthrough]];
    case CmdSortLocaleAsc: order = LineOrder::Locale; return true;
    case CmdSortRandom: order = LineOrder::Random; return true;
    case CmdSortNaturalDesc: descending = true; [[fallthrough]];
    case CmdSortNaturalAsc: order = LineOrder::Natural; return true;
    default: return false;
    }
}
bool lineTransformCommand(Command command) {
    LineOrder order; bool descending;
    if (lineSortOrder(command,order,descending)) return true;
    switch (command) {
    case CmdTabsToSpaces: case CmdSpacesToTabs: case CmdIndentToTabs:
    case CmdTrimLeading: case CmdTrimBoth: case CmdTrimTrailing:
    case CmdRemoveEmptyLines: case CmdRemoveBlankLines: case CmdUniqueAdjacent:
    case CmdUniqueLines: case CmdReverseLines: case CmdToggleComment: case CmdCommentLine: case CmdUncommentLine:
    case CmdEolsToSpaces: case CmdTrimAndJoin: return true;
    default: return false;
    }
}
bool preservesLineEndings(Command command) {
    switch (command) {
    case CmdToggleComment: case CmdCommentLine: case CmdUncommentLine: case CmdTabsToSpaces: case CmdSpacesToTabs: case CmdIndentToTabs:
    case CmdTrimLeading: case CmdTrimBoth: case CmdTrimTrailing: return true;
    default: return false;
    }
}
std::string lineCommentPrefix(const std::string &lexer) {
    return commentSyntax(lexer).line;
}
bool lineCommentCommand(Command c) {
    return c == CmdToggleComment || c == CmdCommentLine || c == CmdUncommentLine;
}
bool streamCommentCommand(Command c) { return c == CmdStreamComment || c == CmdStreamUncomment; }
CommentSyntax commentSyntax(const std::string &lexer,const CustomLanguage *custom,const std::string &language,const EditorSettings *settings) {
    if (custom) {
        const auto first = [](const std::string &text) {
            std::vector<std::vector<std::string>> branches;
            return Udl::groups(text,branches) && !branches.empty() && !branches.front().empty() ?
                branches.front().front() : std::string();
        };
        return {custom->lineComment.empty() ? first(custom->lineComments) : custom->lineComment,
            first(custom->blockOpen),first(custom->blockClose)};
    }
    auto name = language.empty() ? lexer : language;
    static const std::map<std::string,std::string> aliases{
        {"hypertext","html"},{"phpscript","php"},{"au3","autoit"},{"as","actionscript"},{"baan","baanc"},
        {"COBOL","cobol"},{"ps","postscript"},{"vbscript","vb"},{"f77","fortran77"},
        {"fortran_free","fortran"},{"literatehaskell","haskell"},{"mysql","sql"},{"octave","matlab"},{"null","normal"}};
    const auto found = aliases.find(name); if (found != aliases.end()) name = found->second;
    if (settings) {
        const auto configured = settings->languageDefinitions.find(languagePreferenceIdentity(name));
        if (configured != settings->languageDefinitions.end()) {
            const auto &value = configured->second;
            return {value.lineComment,value.blockOpen,value.blockClose};
        }
    }
    for (const auto &entry : originalLanguageComments)
        if (name == entry.name) return {entry.line,entry.open,entry.close};
    if (name == "kotlin" || name == "dart" || name == "zig") return {"//","/*","*/"};
    return {};
}
std::string commentTextLine(const std::string &line,Command command,const CommentSyntax &syntax) {
    const auto first = line.find_first_not_of(" \t"),last = line.find_last_not_of(" \t");
    if (first == std::string::npos) return line;
    auto equal = [&](size_t p,const std::string &token) {
        if (token.empty() || p+token.size() > line.size()) return false;
        for (size_t i = 0;i < token.size();++i)
            if (std::tolower(static_cast<unsigned char>(line[p+i])) != std::tolower(static_cast<unsigned char>(token[i]))) return false;
        return true;
    };
    const bool advanced = syntax.line.empty();
    const auto &open = advanced ? syntax.open : syntax.line;
    if (open.empty()) return line;
    const bool commented = equal(first,open) && (!advanced ||
        (last+1 >= syntax.close.size() && equal(last+1-syntax.close.size(),syntax.close)));
    const bool remove = command == CmdUncommentLine || (command == CmdToggleComment && commented);
    auto result = line;
    if (remove) {
        if (!commented) return line;
        if (advanced) {
            auto end = last+1-syntax.close.size();
            if (end > first+open.size() && result[end-1] == ' ') --end;
            result.erase(end,last+1-end);
        }
        auto n = open.size();
        if (first+n < result.size() && result[first+n] == ' ') ++n;
        result.erase(first,n);
    } else {
        if (advanced) result.insert(last+1," "+syntax.close);
        result.insert(first,open+" ");
    }
    return result;
}
void transformTextLine(std::string &line,Command command,int tabWidth,const std::string &prefix,bool uncomment) {
    if (command == CmdTrimLeading || command == CmdTrimBoth || command == CmdTrimAndJoin) {
        const auto first = line.find_first_not_of(" \t");
        line.erase(0,first == std::string::npos ? line.size() : first);
    }
    if (command == CmdTrimTrailing || command == CmdTrimBoth || command == CmdTrimAndJoin) {
        const auto last = line.find_last_not_of(" \t");
        line.erase(last == std::string::npos ? 0 : last+1);
    }
    if (command == CmdToggleComment && !prefix.empty()) {
        const auto i = line.find_first_not_of(" \t");
        if (i == std::string::npos) return;
        if (uncomment) {
            line.erase(i,prefix.size());
            if (i < line.size() && line[i] == ' ') line.erase(i,1);
        } else line.insert(i,prefix+" ");
    }
    if (command != CmdTabsToSpaces && command != CmdSpacesToTabs && command != CmdIndentToTabs) return;
    const auto width = std::max(1,tabWidth);
    std::string converted; size_t col = 0; bool indent = true;
    for (size_t i = 0;i < line.size();) {
        if (command != CmdTabsToSpaces && line[i] == ' ' && (command == CmdSpacesToTabs || indent)) {
            size_t end = i;
            while (end < line.size() && line[end] == ' ') ++end;
            while (i < end) {
                const auto stop = width-col%width;
                if (stop > 1 && end-i >= stop) { converted += '\t'; i += stop; col += stop; }
                else { converted += ' '; ++i; ++col; }
            }
        } else {
            const auto ch = static_cast<unsigned char>(line[i++]);
            if (ch == '\t') {
                const auto n = width-col%width;
                if (command == CmdTabsToSpaces) converted.append(n,' '); else converted += '\t';
                col += n;
            } else {
                converted += static_cast<char>(ch);
                if ((ch&0xc0) != 0x80) ++col;
                if (ch != ' ') indent = false;
            }
        }
    }
    line = std::move(converted);
}
bool transformTextLines(std::vector<std::string> &lines,Command command,int tabWidth,
                        const std::string &lexer,std::string &error,const LineSortOptions &options) {
    LineOrder order; bool descending;
    if (lineSortOrder(command,order,descending)) {
        try { sortTextLines(lines,order,descending,options); }
        catch (const std::exception &e) { error = e.what(); return false; }
    }
    else if (command == CmdRemoveEmptyLines || command == CmdRemoveBlankLines)
        lines.erase(std::remove_if(lines.begin(),lines.end(),[&](const auto &line) {
            return command == CmdRemoveEmptyLines ? line.empty() : line.find_first_not_of(" \t") == std::string::npos;
        }),lines.end());
    else if (command == CmdUniqueAdjacent) lines.erase(std::unique(lines.begin(),lines.end()),lines.end());
    else if (command == CmdReverseLines) std::reverse(lines.begin(),lines.end());
    else if (command == CmdUniqueLines) {
        std::unordered_set<std::string> seen;
        lines.erase(std::remove_if(lines.begin(),lines.end(),[&](const auto &line) {
            return !seen.insert(line).second;
        }),lines.end());
    } else {
        const auto syntax = commentSyntax(lexer);
        if (lineCommentCommand(command)) {
            if (syntax.line.empty() && syntax.open.empty()) { error = "当前语言未定义注释符号。"; return false; }
            for (auto &line : lines) line = commentTextLine(line,command,syntax);
            return true;
        }
        for (auto &line : lines) transformTextLine(line,command,tabWidth);
    }
    return true;
}
