#include "SearchOptions.h"
#include "UnicodeRegex.h"
#include "IcuRegex.h"
#include "Scintilla.h"
#include "IcuData.h"
#include "SearchWord.h"
#include <unicode/uchar.h>
#include <unicode/ustring.h>
#include <algorithm>
#include <boost/regex.hpp>
#ifdef _WIN32
// Boost disables native traits by default under MinGW; select them explicitly.
#include <boost/regex/v5/w32_regex_traits.hpp>
#else
#include "RegexTraits.h"
#endif
#include <stdexcept>
#include <climits>
#include <chrono>
#include "DiskRegexIterator.h"
namespace {
std::wstring wide(const std::string &text, std::vector<size_t> *bytes = nullptr);
std::string utf8(const std::wstring &text);
int hex(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}
bool expand(const std::string &source, std::string &out, std::string &error) {
    try {
        const auto input = wide(source);
        std::wstring result;
        for (size_t i = 0; i < input.size(); ++i) {
            if (input[i] != '\\' || i+1 == input.size()) { result += input[i]; continue; }
            const auto c = input[++i];
            switch (c) {
            case 'n': result += '\n'; break;
            case 'r': result += '\r'; break;
            case 't': result += '\t'; break;
            case '0': result += '\0'; break;
            case '\\': result += '\\'; break;
            default: {
                const int digits = c == 'b' ? 8 : (c == 'd' || c == 'o') ? 3 : c == 'x' ? 2 : c == 'u' ? 4 : 0;
                const int base = c == 'b' ? 2 : c == 'o' ? 8 : c == 'd' ? 10 : 16;
                int value = 0;
                bool valid = digits && i+digits < input.size();
                for (int n = 1; valid && n <= digits; ++n) {
                    const int digit = input[i+n] < 128 ? hex(static_cast<char>(input[i+n])) : -1;
                    valid = digit >= 0 && digit < base;
                    value = value*base+std::max(digit,0);
                }
                if (valid) { result += static_cast<wchar_t>(value); i += digits; }
                else { result += '\\'; result += c; }
                break;
            }
            }
        }
        out = utf8(result);
        return true;
    } catch (const std::exception &e) { error = std::string("扩展转义字符无效：")+e.what(); return false; }
}
// Decode once, recording editor byte offsets at each wide-character boundary.
// Reject invalid UTF-8 rather than silently returning positions in the wrong encoding.
std::wstring wide(const std::string &text, std::vector<size_t> *bytes) {
    std::wstring out;
    if (bytes)
        bytes->clear();
    for (size_t i = 0; i < text.size();) {
        const auto start = i;
        auto first = static_cast<unsigned char>(text[i++]);
        uint32_t cp = first;
        unsigned count = 0;
        if (first >= 0xC2 && first <= 0xDF) {
            cp &= 31;
            count = 1;
        } else if (first >= 0xE0 && first <= 0xEF) {
            cp &= 15;
            count = 2;
        } else if (first >= 0xF0 && first <= 0xF4) {
            cp &= 7;
            count = 3;
        } else if (first >= 0x80)
            throw std::runtime_error("Invalid UTF-8");
        if (i + count > text.size())
            throw std::runtime_error("Truncated UTF-8");
        for (unsigned n = 0; n < count; ++n) {
            const auto next = static_cast<unsigned char>(text[i++]);
            if ((next & 0xC0) != 0x80)
                throw std::runtime_error("Invalid UTF-8 continuation");
            cp = (cp << 6) | (next & 63);
        }
        if ((count == 1 && cp < 0x80) || (count == 2 && cp < 0x800) || (count == 3 && cp < 0x10000) ||
            cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            throw std::runtime_error("Invalid Unicode scalar");
        if (bytes)
            bytes->push_back(start);
        // Use UTF-16 units on every OS to keep Boost/Notepad++ regex semantics identical.
        if (cp >= 0x10000) {
            cp -= 0x10000;
            out += static_cast<wchar_t>(0xD800 + (cp >> 10));
            if (bytes)
                bytes->push_back(start);
            out += static_cast<wchar_t>(0xDC00 + (cp & 1023));
        } else
            out += static_cast<wchar_t>(cp);
    }
    if (bytes)
        bytes->push_back(text.size());
    return out;
}
std::string utf8(const std::wstring &text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        uint32_t cp = static_cast<uint32_t>(text[i]);
        if (cp >= 0xD800 && cp <= 0xDBFF) {
            if (i + 1 == text.size() || text[i + 1] < 0xDC00 || text[i + 1] > 0xDFFF)
                throw std::runtime_error("Unpaired UTF-16 surrogate");
            cp = 0x10000 + ((cp - 0xD800) << 10) + (text[++i] - 0xDC00);
        } else if (cp >= 0xDC00 && cp <= 0xDFFF)
            throw std::runtime_error("Unpaired UTF-16 surrogate");
        if (cp < 0x80)
            out += static_cast<char>(cp);
        else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 63));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 63));
            out += static_cast<char>(0x80 | (cp & 63));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 63));
            out += static_cast<char>(0x80 | ((cp >> 6) & 63));
            out += static_cast<char>(0x80 | (cp & 63));
        }
    }
    return out;
}
} // namespace
struct SnapshotRegexInput {
    const std::wstring *text = nullptr;
    std::function<bool()> cancelled;
    std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::time_point::max();
    size_t checks = 0;
    void check() const {
        if (cancelled && cancelled()) throw std::runtime_error("已取消搜索，文档保留。");
        if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error("搜索超过时间资源预算，文档保留。");
    }
    wchar_t at(int64_t position) {
        if (!(checks++ & 4095)) check();
        return (*text)[static_cast<size_t>(position)];
    }
};
using SnapshotRegexIterator = RegexInputIterator<SnapshotRegexInput>;
using SnapshotRegexMatch = boost::match_results<SnapshotRegexIterator>;
struct RegexState {
#ifdef _WIN32
    // Explicitly use the same native classification/case tables as Notepad++.
    boost::basic_regex<wchar_t, boost::regex_traits<wchar_t, boost::w32_regex_traits<wchar_t>>> expression;
#else
    boost::basic_regex<wchar_t, UnicodeRegexTraits> expression;
#endif
    std::unique_ptr<IcuRegex> unicode;
    std::shared_ptr<SnapshotRegexMatch::named_sub_type> names;
    SnapshotRegexInput input;
    size_t replacementLimit = SIZE_MAX;
    std::string failure;
    std::wstring document, replacement;
    std::vector<size_t> bytes;
    std::string formatted;
    std::wstring literal, foldedDocument;
    std::vector<size_t> foldedBoundaries, toFolded;
    bool literalLoaded = false;
    bool dotAll = false;
    int previousDoc = 0;
    intptr_t previousEnd = -1;
    bool previousNonempty = false;
    void load(const std::string &text) {
        document = wide(text, &bytes);
        input.text = &document;
        literalLoaded = false;
        if (unicode)
            unicode->load(text);
    }
};
bool prepareSearch(const FindRequest &request, PreparedSearch &query, std::string &error, bool replacement) {
    query = {};
    error.clear();
    query.find = request.find;
    query.replace = request.replace;
    query.regex = request.regex;

    if (request.regex && request.extended) {
        error = "请选择一种搜索模式。";
        return false;
    }
    if (request.extended && (!expand(request.find, query.find, error) ||
                             (replacement && !expand(request.replace, query.replace, error))))
        return false;
    if (query.find.empty()) {
        error = "请输入查找内容。";
        return false;
    }
    if (request.regex) {
        try {
            query.engine = std::make_shared<RegexState>();
            query.engine->dotAll = request.dotMatchesNewline;
            boost::regex::flag_type options = boost::regex::normal;
            if (!request.matchCase)
                options |= boost::regex::icase;
            if (request.unicode) {
                query.engine->unicode =
                    std::make_unique<IcuRegex>(query.find, request.matchCase, request.dotMatchesNewline);
                query.engine->names = std::make_shared<SnapshotRegexMatch::named_sub_type>();
                for (const auto &entry : query.engine->unicode->names())
                    query.engine->names->set_name(entry.first.data(), entry.first.data() + entry.first.size(),
                                                  entry.second);
            } else
                query.engine->expression.assign(prepareUnicodeRegex(wide(query.find)), options);
            query.engine->replacement = replacement ? wide(query.replace) : std::wstring{};
        } catch (const std::exception &e) {
            error = std::string("正则表达式无效：") + e.what();
            return false;
        }
    }
    query.flags = (request.matchCase ? SCFIND_MATCHCASE : 0) | (request.wholeWord ? SCFIND_WHOLEWORD : 0) |
                  (request.regex ? SCFIND_REGEXP : 0);
    if (!query.engine) query.engine = std::make_shared<RegexState>();
    return true;
}

namespace {
bool rangeWord(const std::wstring &text, size_t start, size_t end);
template<class Send>
intptr_t searchRegex(Send s, int doc, PreparedSearch &query) {
    try {
        auto &engine = *query.engine;
        if (!query.cached || query.cachedDoc != doc) {
            const auto length = s(SCI_GETLENGTH);
            query.document.assign(length + 1, '\0');
            s(SCI_GETTEXT, length + 1, reinterpret_cast<intptr_t>(query.document.data()));
            query.document.resize(length);
            engine.load(query.document);
            engine.previousEnd = -1;
            engine.previousNonempty = false;
            query.cached = true;
            query.cachedDoc = doc;
        }
        const auto from = s(SCI_GETTARGETSTART), to = s(SCI_GETTARGETEND);
        const auto low = std::min(from, to), high = std::max(from, to);
        engine.input.check();
        const SnapshotRegexIterator begin{&engine.input,0};
        auto position =
            begin + (std::lower_bound(engine.bytes.begin(), engine.bytes.end(), low) - engine.bytes.begin());
        const auto end =
            begin + (std::lower_bound(engine.bytes.begin(), engine.bytes.end(), high) - engine.bytes.begin());
        auto flags = boost::match_default;
        if (!engine.dotAll)
            flags |= boost::match_not_dot_newline;
        // Like the original, the upper target bound terminates the regex input:
        // $, \z and lookahead see this end, while lookbehind can inspect the full prefix.
        SnapshotRegexMatch match, last;
        bool matched = false;
        const bool suppressInitialEmpty = !query.allowEmptyAfterMatch && engine.previousDoc == doc &&
                                          engine.previousEnd == low && engine.previousNonempty;
        while (position <= end) {
            auto currentFlags = flags;
            if (position != begin)
                currentFlags |= boost::match_prev_avail;
            if (engine.unicode) {
                std::vector<std::pair<int64_t, int64_t>> groups;
                if (!engine.unicode->find(engine.bytes[position - begin], engine.bytes[end - begin], groups))
                    break;
                auto iterator = [&](int64_t offset) {
                    if (offset < 0)
                        return end;
                    return begin + (std::lower_bound(engine.bytes.begin(), engine.bytes.end(), offset) -
                                    engine.bytes.begin());
                };
                match.set_size(groups.size(), begin, end);
                match.set_base(begin);
                match.set_first(iterator(groups[0].first));
                match.set_second(iterator(groups[0].second), 0);
                for (size_t n = 1; n < groups.size(); ++n) {
                    match.set_first(iterator(groups[n].first), n);
                    match.set_second(iterator(groups[n].second), n, groups[n].first >= 0);
                }
                match.set_named_subs(engine.names);
            } else if (!boost::regex_search(position, end, match, engine.expression, currentFlags, begin))
                break;
            const auto start = engine.bytes[match[0].first - begin];
            const auto finish = engine.bytes[match[0].second - begin];
            bool accepted =
                !(start == finish && ((suppressInitialEmpty && start == static_cast<size_t>(low)) ||
                                      (start > 0 && start < query.document.size() &&
                                       query.document[start - 1] == '\r' && query.document[start] == '\n')));
            if (query.flags & SCFIND_WHOLEWORD)
                accepted = accepted && (engine.unicode ? engine.unicode->wholeWord(start, finish)
                    : rangeWord(engine.document,
                        std::lower_bound(engine.bytes.begin(),engine.bytes.end(),start)-engine.bytes.begin(),
                        std::lower_bound(engine.bytes.begin(),engine.bytes.end(),finish)-engine.bytes.begin()));
            // Reverse search uses the farthest end, retaining the longest match on ties.
            if (accepted && (!matched || finish > engine.bytes[last[0].second - begin])) {
                last = match;
                matched = true;
                if (from <= to)
                    break;
            }
            // Restart at the next character after the candidate START, so reverse
            // search also sees overlapping matches and rejected whole-word candidates.
            auto next = s(SCI_POSITIONAFTER, start);
            if (s(SCI_GETCHARAT, start) == '\r' && s(SCI_GETCHARAT, start + 1) == '\n')
                next = start + 2;
            if (next <= static_cast<intptr_t>(start) || next > high)
                break;
            position = begin + (std::lower_bound(engine.bytes.begin(), engine.bytes.end(), next) -
                                engine.bytes.begin());
        }
        if (!matched)
            return -1;
        const auto start = engine.bytes[last[0].first - begin];
        const auto finish = engine.bytes[last[0].second - begin];
        std::wstring formatted;
        last.format(BoundedRegexOutput{&formatted,engine.replacementLimit/sizeof(wchar_t)},
                    engine.replacement,boost::format_all);
        engine.formatted = utf8(formatted);
        engine.previousDoc = doc;
        engine.previousEnd = finish;
        engine.previousNonempty = finish > start;
        s(SCI_SETTARGETRANGE, start, finish);
        return start;
    } catch (const std::exception &e) {
        query.engine->failure = e.what();
        s(SCI_SETSTATUS, SC_STATUS_WARN_REGEX);
        return -1;
    }
}
// Scintilla's default Unicode word classes, including punctuation word boundaries.
bool rangeWord(const std::wstring &text, size_t start, size_t end) {
    if (start == end) return false;
    auto cpAt = [&](size_t i) {
        uint32_t cp = text[i];
        if (cp >= 0xd800 && cp <= 0xdbff && i + 1 < text.size())
            cp = 0x10000 + ((cp - 0xd800) << 10) + (text[i + 1] - 0xdc00);
        return cp;
    };
    auto previous = [&](size_t i) {
        --i;
        if (text[i] >= 0xdc00 && text[i] <= 0xdfff && i > 0) --i;
        return i;
    };
    const auto first = searchWordClass(cpAt(start)), last = searchWordClass(cpAt(previous(end)));
    return first != 0 && last != 0 &&
           (start == 0 || searchWordClass(cpAt(previous(start))) != first) &&
           (end == text.size() || searchWordClass(cpAt(end)) != last);
}
std::wstring fold(const std::wstring &source, std::vector<size_t> *boundaries = nullptr,
                  std::vector<size_t> *toFolded = nullptr) {
    std::wstring result;
    if (boundaries) boundaries->clear();
    if (toFolded) toFolded->assign(source.size()+1,SIZE_MAX);
    for (size_t i = 0; i < source.size();) {
        const auto start = i;
        if (toFolded) (*toFolded)[start] = result.size();
        UChar scalar[2] = {static_cast<UChar>(source[i++]), 0};
        int count = 1;
        if (scalar[0] >= 0xd800 && scalar[0] <= 0xdbff && i < source.size())
            scalar[count++] = static_cast<UChar>(source[i++]);
        UChar folded[16]{};
        UErrorCode status = U_ZERO_ERROR;
        const int length = u_strFoldCase(folded,16,scalar,count,U_FOLD_CASE_DEFAULT,&status);
        if (U_FAILURE(status)) throw std::runtime_error(u_errorName(status));
        for (int n = 0; n < length; ++n) {
            if (boundaries) boundaries->push_back(n == 0 ? start : SIZE_MAX);
            result += static_cast<wchar_t>(folded[n]);
        }
    }
    if (boundaries) boundaries->push_back(source.size());
    if (toFolded) (*toFolded)[source.size()] = result.size();
    return result;
}
template<class Send>
intptr_t searchLiteral(Send s, int doc, PreparedSearch &query) {
    try {
        auto &engine = *query.engine;
        initializeIcuData();
        if (!query.cached || query.cachedDoc != doc) {
            const auto length = s(SCI_GETLENGTH);
            query.document.assign(length+1,'\0');
            s(SCI_GETTEXT,length+1,reinterpret_cast<intptr_t>(query.document.data()));
            query.document.resize(length); engine.load(query.document);
            query.cached = true; query.cachedDoc = doc;
        }
        const bool matchCase = (query.flags & SCFIND_MATCHCASE) != 0;
        if (!engine.literalLoaded) {
            engine.literal = matchCase ? wide(query.find) : fold(wide(query.find));
            if (!matchCase) engine.foldedDocument = fold(engine.document,&engine.foldedBoundaries,&engine.toFolded);
            engine.literalLoaded = true;
        }
        const auto &text = matchCase ? engine.document : engine.foldedDocument;
        const auto from = s(SCI_GETTARGETSTART), to = s(SCI_GETTARGETEND);
        const auto low = std::min(from,to), high = std::max(from,to);
        auto sourcePosition = static_cast<size_t>(std::lower_bound(engine.bytes.begin(),engine.bytes.end(),low)-engine.bytes.begin());
        // Do not start between UTF-16 surrogate halves.
        if (sourcePosition < engine.document.size() && engine.document[sourcePosition] >= 0xdc00 &&
            engine.document[sourcePosition] <= 0xdfff) ++sourcePosition;
        size_t position = matchCase ? sourcePosition : engine.toFolded[sourcePosition];
        intptr_t first = -1, last = -1;
        while (position <= text.size()) {
            engine.input.check();
            const auto found = text.find(engine.literal,position);
            if (found == std::wstring::npos) break;
            const auto stop = found+engine.literal.size();
            const auto start = matchCase ? found : engine.foldedBoundaries[found];
            const auto end = matchCase ? stop : engine.foldedBoundaries[stop];
            if (start != SIZE_MAX && engine.bytes[start] > static_cast<size_t>(high)) break;
            const bool boundary = start != SIZE_MAX && end != SIZE_MAX &&
                (start == engine.document.size() || engine.document[start] < 0xdc00 || engine.document[start] > 0xdfff) &&
                (end == engine.document.size() || engine.document[end] < 0xdc00 || engine.document[end] > 0xdfff);
            if (boundary && engine.bytes[end] <= static_cast<size_t>(high) &&
                (!(query.flags & SCFIND_WHOLEWORD) || rangeWord(engine.document,start,end))) {
                first = engine.bytes[start]; last = engine.bytes[end];
                if (from <= to) break;
            }
            position = found+1;
        }
        if (first >= 0) s(SCI_SETTARGETRANGE,first,last);
        return first;
    } catch (const std::exception &e) {
        query.engine->failure = e.what();
        s(SCI_SETSTATUS,SC_STATUS_WARN_REGEX); return -1;
    }
}
} // namespace

intptr_t searchInTarget(Host &host, int doc, PreparedSearch &query) {
    auto s = [&](unsigned msg, uintptr_t w = 0, intptr_t l = 0) { return host.send(doc, msg, w, l); };
    if (!query.regex)
        return searchLiteral(s,doc,query);
    return searchRegex(s, doc, query);
}

bool scanSearchText(const FindRequest &request, const std::string &text, std::vector<TextMatch> &matches,
                    std::string &error, size_t limit, const std::function<bool()> &cancelled,
                    const TextSearchBudget &budget) {
    matches.clear();
    if (budget.limited) *budget.limited = false;
    PreparedSearch query;
    if (!prepareSearch(request,query,error,true)) return false;
    try {
        if (budget.begin > text.size() || budget.end < budget.begin || budget.timeMs < 1)
            throw std::runtime_error("搜索范围或时间预算无效。");
        if (text.size() > budget.memoryBytes || text.size() > budget.memoryBytes/64)
            throw std::runtime_error("搜索快照超过内存资源预算，文档保留。");
        initializeIcuData();
        query.engine->input.cancelled = cancelled;
        query.engine->input.deadline = std::chrono::steady_clock::now()+std::chrono::milliseconds(budget.timeMs);
        query.engine->input.check();
        query.engine->replacementLimit = budget.memoryBytes;
        if (query.engine->unicode) query.engine->unicode->setBudget(budget.timeMs,budget.memoryBytes,cancelled);
        query.allowEmptyAfterMatch = false;
        query.document = text;
        query.engine->load(text);
        query.cached = true;
        query.cachedDoc = 1;
        const bool sequential = budget.sequentialReplacement && request.regex;
        std::string shadow = sequential ? text : std::string{};
        const auto &input = sequential ? shadow : text;
        auto high = static_cast<intptr_t>(std::min(budget.end,text.size()));
        intptr_t from = budget.begin, to = high, status = SC_STATUS_OK;
        intptr_t delta = 0;
        size_t matchBytes = text.size()*64;
        auto s = [&](unsigned msg, uintptr_t w = 0, intptr_t l = 0) -> intptr_t {
            switch (msg) {
            case SCI_GETTARGETSTART: return from;
            case SCI_GETTARGETEND: return to;
            case SCI_SETTARGETRANGE: from = w; to = l; return 0;
            case SCI_GETLENGTH: return input.size();
            case SCI_GETCHARAT: return w < input.size() ? static_cast<unsigned char>(input[w]) : 0;
            case SCI_POSITIONAFTER:
                if (w >= input.size()) return input.size() + 1;
                do { ++w; } while (w < input.size() && (static_cast<unsigned char>(input[w]) & 0xc0) == 0x80);
                return w;
            case SCI_SETSTATUS: status = w; return 0;
            default: throw std::logic_error("Unsupported snapshot search operation");
            }
        };
        while (from <= high) {
            query.engine->input.check();
            to = high;
            const auto found = query.regex ? searchRegex(s,1,query) : searchLiteral(s,1,query);
            if (status == SC_STATUS_WARN_REGEX) {
                throw std::runtime_error("正则匹配失败或超出引擎资源限制："+query.engine->failure);
            }
            if (found < 0) break;
            const bool accepted = !budget.acceptMatch ||
                budget.acceptMatch(static_cast<size_t>(found-delta),static_cast<size_t>(to-delta));
            if (accepted && matches.size() == limit) {
                error = "搜索超过匹配条数资源预算 "+std::to_string(limit)+"。";
                if (budget.limited) *budget.limited = true;
                else matches.clear();
                return false;
            }
            const auto &replacement = query.regex ? query.engine->formatted : query.replace;
            const auto bytes = sizeof(TextMatch)+replacement.size();
            if (accepted && bytes > budget.memoryBytes-matchBytes)
                throw std::runtime_error("搜索结果超过内存资源预算，文档保留。");
            if (accepted) {
                matchBytes += bytes;
                matches.push_back({static_cast<size_t>(found-delta),static_cast<size_t>(to-delta),replacement});
            }
            const bool empty = found == to;
            if (sequential) {
                const auto change = static_cast<intptr_t>(replacement.size())-(to-found);
                const auto next = found+static_cast<intptr_t>(replacement.size());
                shadow.replace(found,to-found,replacement);
                if (shadow.size() > budget.memoryBytes/64)
                    throw std::runtime_error("替换搜索快照超过内存资源预算，文档保留。");
                query.document = shadow; query.engine->load(shadow);
                query.engine->previousEnd = next;
                delta += change; high += change; to = next;
            }
            if (!empty) from = to;
            else if (to == high) break;
            else {
                from = s(SCI_POSITIONAFTER,to);
                if (input[to] == '\r' && to + 1 < static_cast<intptr_t>(input.size()) && input[to+1] == '\n')
                    from = to + 2;
            }
        }
        query.engine->input.check();
        return true;
    } catch (const std::exception &e) {
        error = e.what(); matches.clear(); return false;
    }
}

intptr_t replaceInTarget(Host &host, int doc, PreparedSearch &query) {
    auto s = [&](unsigned msg, uintptr_t w = 0, intptr_t l = 0) { return host.send(doc, msg, w, l); };
    const std::string &replacement = query.regex ? query.engine->formatted : query.replace;
    const auto start = s(SCI_GETTARGETSTART), end = s(SCI_GETTARGETEND);
    const auto added =
        s(SCI_REPLACETARGET, replacement.size(), reinterpret_cast<intptr_t>(replacement.data()));
    if (added >= 0 && query.cached) {
        query.document.replace(static_cast<size_t>(start), static_cast<size_t>(end - start), replacement);
        query.engine->load(query.document);
        query.engine->previousEnd = start + added;
    }
    return added;
}

intptr_t advanceSearchPosition(Host &host, int doc, intptr_t position, bool forward) {
    auto s = [&](unsigned msg, uintptr_t w = 0) { return host.send(doc, msg, w, 0); };
    const auto length = s(SCI_GETLENGTH);
    if (forward) {
        if (position >= length)
            return length + 1;
        if (s(SCI_GETCHARAT, position) == '\r' && s(SCI_GETCHARAT, position + 1) == '\n')
            return position + 2;
        return s(SCI_POSITIONAFTER, position);
    }
    if (position <= 0)
        return -1;
    if (position >= 2 && s(SCI_GETCHARAT, position - 2) == '\r' && s(SCI_GETCHARAT, position - 1) == '\n')
        return position - 2;
    return s(SCI_POSITIONBEFORE, position);
}
