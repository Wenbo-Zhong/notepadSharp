#include "DiskNavigation.h"
#include "DelimiterTextCursor.h"
#include "Scintilla.h"
#include "SearchWord.h"
#include <stdexcept>

namespace {
struct Scalar { uint32_t cp; uint64_t begin,end; };
class Cursor {
    const DiskDocument &document_;
    DiskDocument::Progress &progress_;
    std::string &error_;
    std::vector<Scalar> units_;
    uint64_t begin_ = 0,end_ = 0;
    unsigned ticks_ = 0;
    void load(uint64_t position) {
        DiskDocument::Page page;
        const auto back = DiskDocument::PageBytes/2;
        if (!document_.textPage(position > back ? position-back : first(),page,error_))
            throw std::runtime_error(error_);
        units_.clear();
        if (!TextEncoding::scan([&](uint64_t p,size_t n,std::string &out,std::string &) {
                out = page.bytes.substr(static_cast<size_t>(p),n); return true;
            },page.bytes.size(),0,document_.encoding(),[&](uint32_t cp,uint64_t b,uint64_t e) {
                units_.push_back({cp,page.begin+b,page.begin+e}); return true;
            },[&] { return progress_.cancel.load(); },error_)) throw std::runtime_error(error_);
        begin_ = page.begin; end_ = page.end; progress_.bytes += page.bytes.size();
    }
public:
    Cursor(const DiskDocument &document,DiskDocument::Progress &progress,std::string &error):
        document_(document),progress_(progress),error_(error) {}
    uint64_t first() const { return document_.contentStart(); }
    uint64_t end() const { return document_.size(); }
    Scalar at(uint64_t position) {
        if (!(++ticks_%1024) && progress_.cancel) throw std::runtime_error("全文导航已取消。");
        if (position < first()) return {0,first(),first()};
        if (position >= end()) return {0,end(),end()};
        if (position < begin_ || position >= end_) load(position);
        const auto it = std::upper_bound(units_.begin(),units_.end(),position,
            [](uint64_t p,const Scalar &v) { return p < v.end; });
        if (it == units_.end()) throw std::runtime_error("无法定位完整编码字符。");
        return *it;
    }
    Scalar before(uint64_t p) { return p <= first() ? Scalar{0,first(),first()} : at(p-1); }
    uint64_t next(uint64_t p) { return at(p).end; }
    uint64_t previous(uint64_t p) { return before(p).begin; }
    uint64_t outsideCRLF(uint64_t p,int direction) {
        if (p > first() && p < end() && at(p).cp == '\n' && before(p).cp == '\r')
            return direction < 0 ? previous(p) : next(p);
        return p;
    }
    uint64_t lineStart(uint64_t p) {
        // A position between CR and LF still belongs to the preceding line.
        if (p < end() && at(p).cp == '\n' && p > first() && before(p).cp == '\r') p = previous(p);
        while (p > first()) {
            const auto unit = before(p);
            if (unit.cp == '\n' || unit.cp == '\r') break;
            p = unit.begin;
        }
        return p;
    }
    uint64_t lineEnd(uint64_t p) {
        if (p < end() && at(p).cp == '\n' && p > first() && before(p).cp == '\r') p = previous(p);
        while (p < end()) {
            const auto unit = at(p);
            if (unit.cp == '\r' || unit.cp == '\n') break;
            p = unit.end;
        }
        return p;
    }
    uint64_t afterLine(uint64_t p) {
        p = lineEnd(p);
        if (p < end()) p = outsideCRLF(next(p),1);
        return p;
    }
    bool whiteLine(uint64_t p) {
        while (p < end()) {
            const auto unit = at(p);
            if (unit.cp == '\r' || unit.cp == '\n') break;
            if (unit.cp != ' ' && unit.cp != '\t') return false;
            p = unit.end;
        }
        return true;
    }
};
int wordClass(uint32_t cp) {
    if (cp == '\r' || cp == '\n' || cp == 0x2028 || cp == 0x2029) return 3;
    if (cp < 32 || cp == 127) return 0;
    return searchWordClass(cp);
}
bool lower(uint32_t cp) { return cp >= 'a' && cp <= 'z'; }
bool upper(uint32_t cp) { return cp >= 'A' && cp <= 'Z'; }
bool digit(uint32_t cp) { return cp >= '0' && cp <= '9'; }
bool punctuation(uint32_t cp) {
    return (cp >= '!' && cp <= '/') || (cp >= ':' && cp <= '@') ||
        (cp >= '[' && cp <= '`') || (cp >= '{' && cp <= '~');
}
bool space(uint32_t cp) { return cp == ' ' || (cp >= 9 && cp <= 13); }
bool nonAscii(uint32_t cp) { return cp >= 128; }

uint64_t word(Cursor &text,uint64_t p,bool backwards,bool end) {
    auto classification = [&] { return wordClass(backwards ? text.before(p).cp : text.at(p).cp); };
    auto available = [&] { return backwards ? p > text.first() : p < text.end(); };
    auto advance = [&] { p = backwards ? text.previous(p) : text.next(p); };
    auto skip = [&](int type) { while (available() && classification() == type) advance(); };
    if (backwards != end) {
        skip(0);
        if (available()) skip(classification());
    } else {
        if (available() && (!end || classification() != 0)) skip(classification());
        skip(0);
    }
    return p;
}
// Word-part navigation follows Scintilla's ASCII camelCase/acronym/underscore rules,
// including its treatment of a contiguous non-ASCII run as one part.
uint64_t part(Cursor &text,uint64_t p,bool backwards) {
    auto cp = [&] { return text.at(p).cp; };
    if (backwards) {
        if (p == text.first()) return p;
        p = text.previous(p);
        if (cp() == '_') while (p > text.first() && cp() == '_') p = text.previous(p);
        if (p == text.first()) return p;
        const auto initial = cp(); p = text.previous(p);
        bool (*same)(uint32_t) = lower(initial) ? lower : upper(initial) ? upper : digit(initial) ? digit :
            punctuation(initial) ? punctuation : space(initial) ? space : nonAscii(initial) ? nonAscii : nullptr;
        if (!same) return text.next(p);
        while (p > text.first() && same(cp())) p = text.previous(p);
        if (!same(cp()) && !(same == lower && upper(cp()))) p = text.next(p);
    } else {
        while (p < text.end() && cp() == '_') p = text.next(p);
        const auto initial = cp();
        bool (*same)(uint32_t) = nonAscii(initial) ? nonAscii : lower(initial) ? lower : upper(initial) ? upper :
            digit(initial) ? digit : punctuation(initial) ? punctuation : space(initial) ? space : nullptr;
        if (!same) return text.next(p);
        if (same == upper && lower(text.at(text.next(p)).cp)) {
            p = text.next(p); same = lower;
        }
        while (p < text.end() && same(cp())) p = text.next(p);
        if (upper(initial) && lower(cp()) && upper(text.before(p).cp)) p = text.previous(p);
    }
    return p;
}
unsigned plain(unsigned message,bool &extend) {
    extend = true;
    switch (message) {
    case SCI_CHARLEFTEXTEND: return SCI_CHARLEFT;
    case SCI_CHARRIGHTEXTEND: return SCI_CHARRIGHT;
    case SCI_WORDLEFTEXTEND: return SCI_WORDLEFT;
    case SCI_WORDRIGHTEXTEND: return SCI_WORDRIGHT;
    case SCI_WORDLEFTENDEXTEND: return SCI_WORDLEFTEND;
    case SCI_WORDRIGHTENDEXTEND: return SCI_WORDRIGHTEND;
    case SCI_WORDPARTLEFTEXTEND: return SCI_WORDPARTLEFT;
    case SCI_WORDPARTRIGHTEXTEND: return SCI_WORDPARTRIGHT;
    case SCI_HOMEEXTEND: return SCI_HOME;
    case SCI_VCHOMEEXTEND: return SCI_VCHOME;
    case SCI_LINEENDEXTEND: return SCI_LINEEND;
    case SCI_DOCUMENTSTARTEXTEND: return SCI_DOCUMENTSTART;
    case SCI_DOCUMENTENDEXTEND: return SCI_DOCUMENTEND;
    case SCI_PARAUPEXTEND: return SCI_PARAUP;
    case SCI_PARADOWNEXTEND: return SCI_PARADOWN;
    default: extend = false; return message;
    }
}
}

bool diskRectangleNavigationMessage(unsigned message) {
    return message == SCI_CHARLEFTRECTEXTEND || message == SCI_CHARRIGHTRECTEXTEND ||
        message == SCI_HOMERECTEXTEND || message == SCI_VCHOMERECTEXTEND || message == SCI_LINEENDRECTEXTEND;
}
bool diskDelimiterSelection(const DiskDocument &document,uint64_t click,uint32_t left,uint32_t right,
    bool entire,DelimiterSelection &result,DiskDocument::Progress &progress,std::string &error,uint64_t clickByte) {
    error.clear();
    try {
        if (progress.cancel) throw std::runtime_error("分隔符选择已取消。");
        uint64_t length = 0,position = 0;
        if (!document.utf8Position(document.size(),length,progress,error) ||
            !document.utf8Position(click,position,progress,error)) throw std::runtime_error(error);
        DelimiterTextCursor text(length,[&](uint64_t p,uint64_t &begin,std::string &bytes) {
            uint64_t raw = 0;
            if (!document.sourcePosition(p > 8192 ? p-8192 : 0,raw,progress,error))
                throw std::runtime_error(error);
            DiskDocument::Page page;
            if (!document.textPage(raw,page,error) || !document.utf8Position(page.begin,begin,progress,error))
                throw std::runtime_error(error);
            progress.bytes += page.bytes.size();
            bytes = std::move(page.text);
        },[&] { return !progress.cancel.load(); });
        auto selection = selectDelimitedText(text,position+clickByte,left,right,entire);
        if (selection.found) {
            auto endpoint = [&](uint64_t &p,uint64_t &byte) {
                const auto utf8 = p;
                uint64_t base = 0;
                if (!document.sourcePosition(utf8,p,progress,error) ||
                    !document.utf8Position(p,base,progress,error)) throw std::runtime_error(error);
                byte = utf8-base;
            };
            endpoint(selection.anchor,selection.anchorByte);
            endpoint(selection.caret,selection.caretByte);
        }
        if (progress.cancel) throw std::runtime_error("分隔符选择已取消。");
        result = selection; return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}
bool diskFilenameAtCaret(const DiskDocument &document,uint64_t caret,uint64_t maximum,std::string &word,
    DiskDocument::Progress &progress,std::string &error) {
    try {
        Cursor text(document,progress,error);
        auto begin = std::clamp(caret,text.first(),text.end()),end = begin;
        const auto left = [](uint32_t c) { return c == '\r' || c == '\n' ||
            (c < 128 && std::string(" \t[(\"<>").find(static_cast<char>(c)) != std::string::npos); };
        const auto right = [](uint32_t c) { return !c ||
            (c < 128 && std::string(" \t:()[]<>\"\r\n").find(static_cast<char>(c)) != std::string::npos); };
        while (begin > text.first()) {
            if (begin < text.end() && left(text.at(begin).cp)) break;
            if (end-begin > maximum*4) throw std::runtime_error("光标处的路径超过工具输入资源预算。");
            const auto previous = text.before(begin);
            if (previous.cp == '\r' || previous.cp == '\n') break;
            begin = previous.begin;
        }
        if (begin < text.end() && left(text.at(begin).cp)) begin = text.next(begin);
        while (end < text.end() && !right(text.at(end).cp)) {
            end = text.next(end);
            if (end-begin > maximum*4) throw std::runtime_error("光标处的路径超过工具输入资源预算。");
        }
        if (begin > end) { word.clear(); return true; }
        return document.readText(begin,end,maximum,word,progress,error);
    } catch (const std::exception &e) { error = e.what(); return false; }
}
bool diskNavigationMessage(unsigned message) {
    if (diskRectangleNavigationMessage(message)) return true;
    bool extend;
    switch (plain(message,extend)) {
    case SCI_CHARLEFT: case SCI_CHARRIGHT: case SCI_WORDLEFT: case SCI_WORDRIGHT:
    case SCI_WORDLEFTEND: case SCI_WORDRIGHTEND: case SCI_WORDPARTLEFT: case SCI_WORDPARTRIGHT:
    case SCI_HOME: case SCI_VCHOME: case SCI_LINEEND: case SCI_DOCUMENTSTART: case SCI_DOCUMENTEND:
    case SCI_PARAUP: case SCI_PARADOWN: case SCI_GOTOPOS: case SCI_GOTOLINE:
    case SCI_DELETEBACK: case SCI_DELETEBACKNOTLINE: case SCI_CLEAR: case SCI_CLEARALL:
    case SCI_DELWORDLEFT: case SCI_DELWORDRIGHT: case SCI_DELWORDRIGHTEND: case SCI_DELLINELEFT: case SCI_DELLINERIGHT:
    case SCI_LINECOPY: case SCI_LINECUT: case SCI_COPYALLOWLINE: case SCI_CUTALLOWLINE:
        return true;
    default: return false;
    }
}
bool diskNativeEditMessage(unsigned message) {
    switch (message) {
    case SCI_TAB: case SCI_BACKTAB: case SCI_LINEINDENT: case SCI_LINEDEDENT:
    case SCI_LINEDUPLICATE: case SCI_SELECTIONDUPLICATE: case SCI_LINETRANSPOSE: case SCI_LINEREVERSE:
        return true;
    default: return false;
    }
}
bool diskTextEditMessage(unsigned message) {
    switch (message) {
    case SCI_ADDTEXT: case SCI_INSERTTEXT: case SCI_APPENDTEXT: case SCI_REPLACESEL:
    case SCI_NEWLINE: case SCI_FORMFEED: return true;
    default: return false;
    }
}
bool diskWordSelection(const DiskDocument &document,uint64_t caret,DiskDocument::Match &range,
    DiskDocument::Progress &progress,std::string &error,bool onlyWord,uint64_t maximum) {
    try {
        Cursor text(document,progress,error);
        auto start = std::clamp(caret,text.first(),text.end());
        const auto leftClass = onlyWord ? 1 : wordClass(text.before(start).cp);
        while (start > text.first() && wordClass(text.before(start).cp) == leftClass) {
            start = text.previous(start);
            if (maximum && caret-start > maximum) throw std::runtime_error("选词超过选区文本资源预算。");
        }
        auto end = start;
        const auto rightClass = onlyWord ? 1 : wordClass(text.at(end).cp);
        while (end < text.end() && wordClass(text.at(end).cp) == rightClass) {
            end = text.next(end);
            if (maximum && end-start > maximum) throw std::runtime_error("选词超过选区文本资源预算。");
        }
        if (progress.cancel) { error = "全文选词已取消。"; return false; }
        range = {text.outsideCRLF(start,-1),text.outsideCRLF(end,1)}; return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}
bool planDiskTextEdit(const DiskDocument &document,const DiskNavigationRequest &request,
    DiskNavigationResult &result,std::string &bytes,DiskDocument::Progress &progress,std::string &error) {
    error.clear();
    try {
        if (document.binary() || !diskTextEditMessage(request.message))
            throw std::runtime_error("全文文本编辑参数无效。");
        if (progress.cancel) throw std::runtime_error("全文文本编辑已取消。");
        Cursor text(document,progress,error);
        const auto a = std::clamp(request.anchor,text.first(),text.end());
        const auto c = std::clamp(request.caret,text.first(),text.end());
        DiskNavigationResult planned; planned.anchor = a; planned.caret = c;
        auto begin = c,end = c;
        auto input = request.text;
        const auto message = request.message;
        if (message == SCI_NEWLINE) {
            if (request.eol != "\r\n" && request.eol != "\r" && request.eol != "\n")
                throw std::runtime_error("换行符无效。");
            input = request.eol;
        } else if (message == SCI_FORMFEED) input = "\f";
        else if (message == SCI_ADDTEXT || message == SCI_APPENDTEXT) {
            if (request.position > input.size()) throw std::runtime_error("带长度的宏文本被截断。");
            input.resize(static_cast<size_t>(request.position));
        } else input.resize(input.find('\0') == std::string::npos ? input.size() : input.find('\0'));
        if (message == SCI_REPLACESEL || message == SCI_NEWLINE || message == SCI_FORMFEED) {
            begin = std::min(a,c); end = std::max(a,c);
            if (message == SCI_FORMFEED && begin == end && request.overtype &&
                c < text.end() && text.at(c).cp != '\r' && text.at(c).cp != '\n')
                end = text.next(c);
        } else if (message == SCI_APPENDTEXT) begin = end = text.end();
        else if (message == SCI_INSERTTEXT && request.position != UINT64_MAX) {
            uint64_t p = text.first(),count = 0;
            while (p < text.end() && count < request.position) {
                const auto unit = text.at(p);
                count += unit.cp <= 0x7f ? 1 : unit.cp <= 0x7ff ? 2 : unit.cp <= 0xffff ? 3 : 4;
                p = unit.end;
            }
            if (count < request.position) {
                planned.anchor = planned.caret = c; result = planned; return true;
            }
            if (count != request.position) throw std::runtime_error("绝对插入位置截断了 UTF-8 字符。");
            begin = end = p;
        }
        if (!encodeDiskFragment(input,document.encoding(),bytes,error)) return false;
        if (message == SCI_APPENDTEXT) {
            // Scintilla adjusts endpoints strictly beyond an insertion, retaining an EOF selection.
        } else if (message == SCI_ADDTEXT && c < a) {
            // Native insertion first moves the start of a backwards selection, then AddText
            // adds its UTF-8 length once more. Map that second advance through the source.
            uint64_t p = c,count = 0;
            while (p < text.end() && count < input.size()) {
                const auto unit = text.at(p);
                count += unit.cp <= 0x7f ? 1 : unit.cp <= 0x7ff ? 2 : unit.cp <= 0xffff ? 3 : 4;
                p = unit.end;
            }
            planned.anchor = planned.caret = p+bytes.size();
        } else if (message == SCI_INSERTTEXT)
            planned.anchor = planned.caret = c+(c > begin ? bytes.size() : 0);
        else planned.anchor = planned.caret = begin+bytes.size();
        if (progress.cancel) throw std::runtime_error("全文文本编辑已取消。");
        planned.erase = {begin,end}; result = planned; return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}
bool executeDiskTextEdit(DiskDocument &document,const DiskNavigationRequest &request,
    DiskNavigationResult &result,DiskDocument::Progress &progress,std::string &error) {
    DiskNavigationResult planned; std::string bytes;
    if (!planDiskTextEdit(document,request,planned,bytes,progress,error)) return false;
    const auto begin = planned.erase.begin,end = planned.erase.end;
    try {
        if (bytes.size() > DiskDocument::PageBytes*4) {
            auto copy = [&](uint64_t from,uint64_t to,const FileByteSink &sink,std::string &failure) {
                while (from < to) {
                    if (progress.cancel) { failure = "全文文本编辑已取消。"; return false; }
                    std::string part;
                    if (!document.read(from,static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,to-from)),part,failure) ||
                        !sink(part.data(),part.size())) return false;
                    from += part.size(); progress.bytes = from;
                }
                return true;
            };
            if (!document.rewrite([&](const FileByteSink &sink,std::string &failure) {
                    if (!copy(0,begin,sink,failure)) return false;
                    for (size_t p = 0;p < bytes.size();) {
                        if (progress.cancel) { failure = "全文文本编辑已取消。"; return false; }
                        const auto n = std::min(DiskDocument::PageBytes,bytes.size()-p);
                        if (!sink(bytes.data()+p,n)) return false;
                        p += n;
                    }
                    return copy(end,document.size(),sink,failure);
                },progress,error)) return false;
        } else if ((begin != end || !bytes.empty()) && !document.replace(begin,end-begin,bytes,error)) return false;
        result = planned; return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}
bool executeDiskNativeEdit(DiskDocument &document,const DiskNavigationRequest &request,
    DiskNavigationResult &result,DiskDocument::Progress &progress,std::string &error) {
    error.clear();
    try {
        if (document.binary() || request.tabWidth < 1 || request.tabWidth > 256 ||
            request.indentWidth < 0 || request.indentWidth > 256 ||
            (!diskNativeEditMessage(request.message) && request.message != SCI_DELETEBACK &&
                request.message != SCI_DELETEBACKNOTLINE) ||
            (request.menuIndent && request.message != SCI_TAB && request.message != SCI_BACKTAB) ||
            (request.eol != "\n" && request.eol != "\r" && request.eol != "\r\n"))
            throw std::runtime_error("全文行编辑参数无效。");
        Cursor text(document,progress,error);
        const auto a = std::clamp(request.anchor,text.first(),text.end());
        const auto c = std::clamp(request.caret,text.first(),text.end());
        const auto lo = std::min(a,c),hi = std::max(a,c),size = text.end();
        const auto message = request.message;
        const uint64_t step = request.indentWidth ? request.indentWidth : request.tabWidth;
        DiskNavigationResult planned; planned.anchor = a; planned.caret = c;
        auto check = [&] { if (progress.cancel) throw std::runtime_error("全文行编辑已取消。"); };
        check();
        auto copy = [&](uint64_t begin,uint64_t end,const FileByteSink &sink,std::string &failure) {
            while (begin < end) {
                check(); std::string bytes;
                if (!document.read(begin,static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,end-begin)),bytes,failure) ||
                    !sink(bytes.data(),bytes.size())) return false;
                begin += bytes.size(); progress.bytes = begin;
            }
            return true;
        };
        auto publish = [&](const FileStreamWriter &writer) {
            if (!document.rewrite(writer,progress,error)) return false;
            result = planned; return true;
        };
        auto insertShift = [](uint64_t p,uint64_t at,uint64_t length,bool equal) {
            return p > at || (p == at && equal) ? p+length : p;
        };
        if (message == SCI_LINEDUPLICATE || message == SCI_SELECTIONDUPLICATE) {
            const bool line = message == SCI_LINEDUPLICATE || a == c;
            const auto begin = line ? text.lineStart(c) : lo;
            const auto end = line ? text.lineEnd(c) : hi;
            std::string eol;
            if (line && !encodeDiskFragment(request.eol,document.encoding(),eol,error)) return false;
            const auto length = eol.size()+end-begin;
            // Insertion at the end of a non-empty stream selection keeps that selection.
            // Endpoints beyond the insertion move; an empty caret at the insertion stays.
            planned.anchor = insertShift(a,end,length,a < c);
            planned.caret = insertShift(c,end,length,c < a);
            return publish([&](const FileByteSink &sink,std::string &failure) {
                return copy(0,end,sink,failure) && sink(eol.data(),eol.size()) &&
                    copy(begin,end,sink,failure) && copy(end,size,sink,failure);
            });
        }
        if (message == SCI_LINETRANSPOSE) {
            const auto current = text.lineStart(c);
            if (current == text.first()) { result = planned; return true; }
            const auto previous = text.lineStart(text.previous(current));
            const auto previousEnd = text.lineEnd(previous),currentEnd = text.lineEnd(c);
            planned.anchor = planned.caret = previous+(currentEnd-current)+(current-previousEnd);
            return publish([&](const FileByteSink &sink,std::string &failure) {
                return copy(0,previous,sink,failure) && copy(current,currentEnd,sink,failure) &&
                    copy(previousEnd,current,sink,failure) && copy(previous,previousEnd,sink,failure) &&
                    copy(currentEnd,size,sink,failure);
            });
        }
        if (message == SCI_LINEREVERSE) {
            const auto first = text.lineStart(lo);
            const auto last = text.lineStart(hi > lo ? text.previous(hi) : hi);
            if (first == last) { result = planned; return true; }
            const auto end = text.afterLine(last);
            planned.caret = first; planned.anchor = end;
            Cursor sourceText(document,progress,error);
            // Reverse line bodies, preserving each destination line's original terminator.
            return publish([&](const FileByteSink &sink,std::string &failure) {
                if (!copy(0,first,sink,failure)) return false;
                auto from = last;
                for (auto to = first;to < end;) {
                    const auto bodyEnd = sourceText.lineEnd(from),toEnd = text.lineEnd(to),next = text.afterLine(to);
                    if (!copy(from,bodyEnd,sink,failure) || !copy(toEnd,next,sink,failure)) return false;
                    to = next;
                    if (from > first) from = sourceText.lineStart(sourceText.previous(from));
                }
                return copy(end,size,sink,failure);
            });
        }
        const auto aStart = text.lineStart(a),cStart = text.lineStart(c);
        const bool backspace = message == SCI_DELETEBACK || message == SCI_DELETEBACKNOTLINE;
        const bool forwards = message == SCI_TAB || message == SCI_LINEINDENT;
        const bool multiline = !backspace && (aStart != cStart || message == SCI_LINEINDENT || message == SCI_LINEDEDENT);
        auto nextColumn = [&](uint64_t column,uint32_t cp) {
            if (cp == '\r' || cp == '\n') return column;
            return cp == '\t' ? column+request.tabWidth-column%request.tabWidth : column+1;
        };
        auto columnAt = [&](uint64_t start,uint64_t position) {
            uint64_t column = 0;
            while (start < position) {
                const auto unit = text.at(start);
                if (unit.cp == '\r' || unit.cp == '\n') break;
                column = nextColumn(column,unit.cp); start = unit.end;
            }
            return column;
        };
        auto indent = [&](uint64_t start,uint64_t removedBegin,uint64_t removedEnd,uint64_t &columns) {
            columns = 0;
            while (start < size) {
                if (start >= removedBegin && start < removedEnd) { start = removedEnd; continue; }
                const auto unit = text.at(start);
                if (unit.cp != ' ' && unit.cp != '\t') break;
                columns = nextColumn(columns,unit.cp); start = unit.end;
            }
            return start;
        };
        auto indentationBytes = [&](uint64_t columns) {
            std::string unit;
            if (!encodeDiskFragment(" ",document.encoding(),unit,error)) throw std::runtime_error(error);
            return unit.size()*(request.useTabs ? columns/request.tabWidth+columns%request.tabWidth : columns);
        };
        auto writeIndent = [&](uint64_t columns,const FileByteSink &sink,std::string &failure) {
            auto repeat = [&](char ch,uint64_t count) {
                std::string bytes;
                if (!encodeDiskFragment(std::string(4096,ch),document.encoding(),bytes,failure)) return false;
                while (count) {
                    check();
                    const auto n = std::min<uint64_t>(count,4096);
                    if (!sink(bytes.data(),static_cast<size_t>(n*bytes.size()/4096))) return false;
                    count -= n;
                }
                return true;
            };
            return (!request.useTabs || repeat('\t',columns/request.tabWidth)) &&
                repeat(' ',request.useTabs ? columns%request.tabWidth : columns);
        };
        if (request.menuIndent && aStart == cStart) {
            uint64_t columns = 0;
            const auto before = indent(cStart,size,size,columns);
            const auto target = forwards ? columns+request.tabWidth :
                columns-std::min<uint64_t>(columns,request.tabWidth);
            if (target == columns) {
                planned.anchor = lo; planned.caret = hi;
                result = planned; return true;
            }
            const auto after = cStart+indentationBytes(target);
            const auto move = [&](uint64_t position) {
                if (after > before && position >= before) return position+(after-before);
                if (after < before && position >= after)
                    return position >= before ? position-(before-after) : after;
                return position;
            };
            planned.anchor = move(lo); planned.caret = move(hi);
            return publish([&](const FileByteSink &sink,std::string &failure) {
                return copy(0,cStart,sink,failure) && writeIndent(target,sink,failure) && copy(before,size,sink,failure);
            });
        }
        if (!multiline) {
            uint64_t columns = 0;
            // Forward Tab first removes a same-line selection, then evaluates indentation.
            const auto removedBegin = forwards ? lo : size,removedEnd = forwards ? hi : size;
            const auto prefixEnd = indent(cStart,removedBegin,removedEnd,columns);
            const auto caret = forwards ? lo : c;
            const auto column = columnAt(cStart,caret);
            if (backspace && (a != c || !request.backspaceUnindents || !column || column > columns)) {
                if (!planDiskNavigation(document,request,planned,progress,error)) return false;
                const auto range = planned.erase;
                check();
                if (range.begin != range.end && !document.replace(range.begin,range.end-range.begin,{},error)) return false;
                result = planned; return true;
            }
            if (column <= columns && (backspace || request.tabIndents)) {
                const auto target = forwards ? columns+step-columns%step :
                    columns-std::min(columns,backspace ? (columns%step ? columns%step : step) : step);
                if (target == columns) {
                    // SetLineIndentation preserves the exact whitespace when its width is unchanged.
                    check();
                    if (forwards && lo != hi && !document.replace(lo,hi-lo,{},error)) return false;
                    planned.anchor = planned.caret = prefixEnd-(forwards ? hi-lo : 0);
                    result = planned; return true;
                }
                planned.anchor = planned.caret = cStart+indentationBytes(target);
                return publish([&](const FileByteSink &sink,std::string &failure) {
                    return copy(0,cStart,sink,failure) && writeIndent(target,sink,failure) && copy(prefixEnd,size,sink,failure);
                });
            }
            if (!forwards) {
                const auto target = column ? ((column-1)/request.tabWidth)*request.tabWidth : 0;
                auto p = cStart; uint64_t width = 0,last = p;
                while (p < c) {
                    const auto unit = text.at(p);
                    if (unit.cp == '\r' || unit.cp == '\n') { last = c; break; }
                    width = nextColumn(width,unit.cp);
                    if (width > target) break;
                    last = p = unit.end;
                }
                planned.anchor = planned.caret = last; result = planned; return true;
            }
            std::string bytes;
            const auto insertion = request.useTabs ? std::string("\t") :
                std::string(static_cast<size_t>(request.tabWidth-column%request.tabWidth),' ');
            check();
            if (!encodeDiskFragment(insertion,document.encoding(),bytes,error) ||
                !document.replace(lo,hi-lo,bytes,error)) return false;
            planned.anchor = planned.caret = lo+bytes.size(); result = planned; return true;
        }
        auto begin = text.lineStart(lo),last = text.lineStart(hi);
        if (hi == last) last = last > begin ? text.lineStart(text.previous(last)) : begin;
        const auto end = hi == begin ? begin : text.afterLine(last);
        const auto wantedAnchor = aStart < cStart ? aStart : a == aStart ? aStart : text.afterLine(aStart);
        const auto wantedCaret = aStart < cStart && c != cStart ? text.afterLine(cStart) : cStart;
        bool changed = false;
        for (auto p = begin;p < end;) {
            uint64_t columns = 0;
            const auto prefixEnd = indent(p,size,size,columns);
            if (forwards ? (prefixEnd > p || (prefixEnd < size && text.at(prefixEnd).cp != '\r' &&
                    text.at(prefixEnd).cp != '\n')) : columns > 0) {
                changed = true; break;
            }
            p = text.afterLine(p);
        }
        if (!changed) {
            check(); planned.anchor = wantedAnchor; planned.caret = wantedCaret;
            result = planned; return true;
        }
        uint64_t out = 0;
        auto mappedCopy = [&](uint64_t b,uint64_t e,const FileByteSink &sink,std::string &failure,bool mapBegin = true) {
            if ((wantedAnchor > b || (mapBegin && wantedAnchor == b)) && wantedAnchor <= e) planned.anchor = out+wantedAnchor-b;
            if ((wantedCaret > b || (mapBegin && wantedCaret == b)) && wantedCaret <= e) planned.caret = out+wantedCaret-b;
            if (!copy(b,e,sink,failure)) return false;
            out += e-b; return true;
        };
        return publish([&](const FileByteSink &sink,std::string &failure) {
            if (!mappedCopy(0,begin,sink,failure)) return false;
            for (auto p = begin;p < end;) {
                uint64_t columns = 0;
                const auto prefixEnd = indent(p,size,size,columns),bodyEnd = text.lineEnd(p),next = text.afterLine(p);
                const auto target = forwards && p < bodyEnd ? columns+step : forwards ? columns : columns-std::min(columns,step);
                if (wantedAnchor == p) planned.anchor = out;
                if (wantedCaret == p) planned.caret = out;
                if (target == columns) {
                    if (!mappedCopy(p,prefixEnd,sink,failure)) return false;
                } else {
                    if (!writeIndent(target,sink,failure)) return false;
                    out += indentationBytes(target);
                }
                if (!mappedCopy(prefixEnd,next,sink,failure,prefixEnd != p)) return false;
                p = next;
            }
            return mappedCopy(end,size,sink,failure);
        });
    } catch (const std::exception &e) { error = e.what(); return false; }
}
bool planDiskNavigation(const DiskDocument &document,const DiskNavigationRequest &request,
    DiskNavigationResult &result,DiskDocument::Progress &progress,std::string &error) {
    error.clear();
    if (!diskNavigationMessage(request.message) || document.binary()) { error = "全文文本导航动作无效。"; return false; }
    if (progress.cancel) { error = "全文导航已取消。"; return false; }
    try {
        Cursor text(document,progress,error);
        const auto a = std::clamp(request.anchor,text.first(),text.end());
        const auto c = std::clamp(request.caret,text.first(),text.end());
        auto p = c;
        bool extend;
        const auto message = plain(request.message,extend);
        if (request.moveExtends) switch (message) {
        case SCI_CHARLEFT: case SCI_CHARRIGHT: case SCI_WORDLEFT: case SCI_WORDRIGHT:
        case SCI_WORDLEFTEND: case SCI_WORDRIGHTEND: case SCI_WORDPARTLEFT: case SCI_WORDPARTRIGHT:
        case SCI_HOME: case SCI_VCHOME: case SCI_LINEEND:
        case SCI_DOCUMENTSTART: case SCI_DOCUMENTEND: case SCI_PARAUP: case SCI_PARADOWN:
            extend = true; break;
        default: break;
        }
        bool erase = false,keepSelection = false;
        DiskNavigationResult planned; planned.anchor = a; planned.caret = c;
        switch (message) {
        case SCI_DOCUMENTSTART: p = text.first(); break;
        case SCI_DOCUMENTEND: p = text.end(); break;
        case SCI_CHARLEFT: p = !extend && a != c ? std::min(a,c) : text.outsideCRLF(text.previous(c),-1); break;
        case SCI_CHARRIGHT: p = !extend && a != c ? std::max(a,c) : text.outsideCRLF(text.next(c),1); break;
        case SCI_WORDLEFT: case SCI_DELWORDLEFT: p = word(text,c,true,false); break;
        case SCI_WORDRIGHT: case SCI_DELWORDRIGHT: p = word(text,c,false,false); break;
        case SCI_WORDLEFTEND: p = word(text,c,true,true); break;
        case SCI_WORDRIGHTEND: case SCI_DELWORDRIGHTEND: p = word(text,c,false,true); break;
        case SCI_WORDPARTLEFT: p = text.outsideCRLF(part(text,c,true),-1); break;
        case SCI_WORDPARTRIGHT: p = text.outsideCRLF(part(text,c,false),1); break;
        case SCI_HOME: case SCI_DELLINELEFT: p = text.lineStart(c); break;
        case SCI_LINEEND: p = text.lineEnd(c); break;
        case SCI_DELLINERIGHT: p = std::max(c,text.lineEnd(c)); break;
        case SCI_VCHOME: {
            const auto start = text.lineStart(c); p = start;
            while (p < text.end() && (text.at(p).cp == ' ' || text.at(p).cp == '\t')) p = text.next(p);
            if (p == c) p = start;
            break;
        }
        case SCI_PARAUP: {
            p = text.lineStart(c);
            // Original ParaUp starts with the previous line only at line start.
            if (p == c && p > text.first()) p = text.lineStart(text.previous(p));
            while (p > text.first() && text.whiteLine(p)) p = text.lineStart(text.previous(p));
            while (p > text.first()) {
                const auto previous = text.lineStart(text.previous(p));
                if (text.whiteLine(previous)) break;
                p = previous;
            }
            break;
        }
        case SCI_PARADOWN:
            p = text.lineStart(c);
            while (p < text.end() && !text.whiteLine(p)) p = text.afterLine(p);
            while (p < text.end() && text.whiteLine(p)) p = text.afterLine(p);
            break;
        case SCI_GOTOLINE: {
            DiskDocument::Location location;
            if (!document.buildLineIndex(progress,error)) return false;
            if (request.position >= document.lineCount()) p = text.end();
            else {
                if (!document.linePosition(request.position+1,1,location,progress,error)) return false;
                p = location.byte;
            }
            break;
        }
        case SCI_GOTOPOS: {
            uint64_t count = 0; p = text.first();
            while (p < text.end() && count < request.position) {
                const auto cp = text.at(p).cp;
                count += cp <= 0x7f ? 1 : cp <= 0x7ff ? 2 : cp <= 0xffff ? 3 : 4;
                p = text.next(p);
            }
            break;
        }
        case SCI_DELETEBACK: case SCI_DELETEBACKNOTLINE: case SCI_CLEAR:
            erase = true;
            if (a != c) { planned.erase = {std::min(a,c),std::max(a,c)}; p = planned.erase.begin; break; }
            if (message == SCI_CLEAR) p = text.outsideCRLF(text.next(c),1);
            else if (message != SCI_DELETEBACKNOTLINE || c != text.lineStart(c)) p = text.outsideCRLF(text.previous(c),-1);
            planned.erase = {std::min(c,p),std::max(c,p)}; p = planned.erase.begin;
            break;
        case SCI_CLEARALL: erase = true; planned.erase = {text.first(),text.end()}; p = text.first(); break;
        case SCI_LINECOPY: case SCI_LINECUT: case SCI_COPYALLOWLINE: case SCI_CUTALLOWLINE:
            planned.clipboard = true;
            planned.cut = message == SCI_LINECUT || message == SCI_CUTALLOWLINE;
            planned.clipboardRange = {std::min(a,c),std::max(a,c)};
            if (a == c || message == SCI_LINECOPY || message == SCI_LINECUT) {
                planned.clipboardRange.begin = text.lineStart(std::min(a,c));
                planned.clipboardRange.end = text.afterLine(std::max(a,c));
                if (message == SCI_COPYALLOWLINE || message == SCI_CUTALLOWLINE) {
                    planned.clipboardRange.end = text.lineEnd(c);
                    planned.clipboardSuffix = request.eol;
                    planned.erase = {planned.clipboardRange.begin,text.afterLine(c)};
                }
            }
            result = planned; return true;
        }
        switch (message) {
        case SCI_DELWORDLEFT: case SCI_DELWORDRIGHT: case SCI_DELWORDRIGHTEND: case SCI_DELLINELEFT: case SCI_DELLINERIGHT:
            erase = keepSelection = true; planned.erase = {std::min(c,p),std::max(c,p)}; break;
        }
        if (keepSelection) {
            const auto range = planned.erase;
            auto shifted = [&](uint64_t position) { return position <= range.begin ? position :
                position >= range.end ? position-(range.end-range.begin) : range.begin; };
            const bool left = message == SCI_DELWORDLEFT || message == SCI_DELLINELEFT;
            planned.anchor = shifted(left ? a : c); planned.caret = shifted(c);
        } else {
            planned.caret = p; planned.anchor = extend && !erase ? a : p;
        }
        if (progress.cancel) { error = "全文导航已取消。"; return false; }
        result = planned; return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}
