#include "CustomLanguages.h"
#include "UdlTokens.h"
#include "ILexer.h"
#include "Scintilla.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <map>
#include <stdexcept>
#include <tuple>

namespace {
// Physical lines and multipart lookahead may span gigabytes. Cache bytes rather
// than copying the line; the document owns cancellation and read validation.
class RangeText {
    Scintilla::IDocument *document_;
    Sci_Position begin_;
    size_t length_;
    mutable size_t cached_ = std::string::npos, count_ = 0;
    mutable std::array<char,16384> bytes_{};
    mutable std::map<std::string,size_t> first_;
public:
    RangeText(Scintilla::IDocument *document,Sci_Position begin,Sci_Position end)
        : document_(document),begin_(begin),length_(static_cast<size_t>(end-begin)) {}
    size_t size() const { return length_; }
    char operator[](size_t position) const {
        if (position >= length_) return '\0';
        if (cached_ == std::string::npos || position < cached_ || position-cached_ >= count_) {
            cached_ = position/bytes_.size()*bytes_.size();
            count_ = std::min(bytes_.size(),length_-cached_);
            document_->GetCharRange(bytes_.data(),begin_+cached_,count_);
        }
        return bytes_[position-cached_];
    }
    size_t find_first_not_of(const char *characters,size_t position = 0) const {
        const bool cache = position == 0;
        if (cache) {
            const auto found = first_.find(characters);
            if (found != first_.end()) return found->second;
        }
        for (;position < size();++position)
            if ((*this)[position] == '\0' || !std::strchr(characters,(*this)[position])) {
                if (cache) first_[characters] = position;
                return position;
            }
        if (cache) first_[characters] = std::string::npos;
        return std::string::npos;
    }
    size_t find_last_not_of(const char *characters) const {
        for (size_t position = size();position;)
            if ((*this)[--position] == '\0' || !std::strchr(characters,(*this)[position])) return position;
        return std::string::npos;
    }
};
bool word(unsigned char c) { return c >= 128 || std::isalnum(c) || c == '_'; }
char folded(char c) { return c >= 'A' && c <= 'Z' ? c+'a'-'A' : c; }
struct Frame {
    int kind, branch; // 0..7 delimiters, 8 block comment, 9 line comment, 10..12 legacy quotes.
    bool operator<(const Frame &b) const { return std::tie(kind,branch) < std::tie(b.kind,b.branch); }
    bool operator==(const Frame &b) const { return kind == b.kind && branch == b.branch; }
};
struct Pair {
    std::vector<std::vector<std::string>> open, escape, close;
};
struct State {
    std::vector<Frame> stack;
    int low = 0, delta = 0;
    bool lineComment = false;
    size_t pending = 0;
    size_t dependency = 0;
    int pendingStyle = 0;
    bool operator<(const State &b) const {
        return std::tie(stack,low,delta,lineComment,pending,pendingStyle,dependency) <
            std::tie(b.stack,b.low,b.delta,b.lineComment,b.pending,b.pendingStyle,b.dependency);
    }
};
class Lexer final : public Scintilla::ILexer5 {
    CustomLanguage l_;
    UdlLimits limits_;
    std::array<Pair,10> pairs_;
    std::array<std::vector<std::string>,8> keywords_;
    std::array<std::array<std::vector<std::string>,3>,3> folders_;
    std::array<std::vector<std::string>,7> numbers_;
    std::vector<std::string> operators1_,operators2_;
    bool multilineRules_ = false;
    std::vector<State> states_{State{}};
    std::map<State,int> ids_{{State{},0}};
    int intern(const State &s) {
        const auto found = ids_.find(s);
        if (found != ids_.end()) return found->second;
        if (states_.size() >= limits_.states) throw std::runtime_error("UDL state budget");
        const int id = static_cast<int>(states_.size());
        states_.push_back(s); ids_.emplace(s,id); return id;
    }
    bool match(const RangeText &s,size_t p,const std::string &token) const {
        if (token.empty() || p > s.size() || token.size() > s.size()-p) return false;
        for (size_t i = 0; i < token.size(); ++i)
            if ((l_.ignoreCase ? folded(s[p+i]) : s[p+i]) != (l_.ignoreCase ? folded(token[i]) : token[i])) return false;
        return true;
    }
    size_t matchAny(const RangeText &s,size_t p,const std::vector<std::string> &tokens) const {
        size_t size = 0;
        for (const auto &t : tokens) if (t.size() > size && match(s,p,t)) size = t.size();
        return size;
    }
    size_t branchToken(const RangeText &s,size_t p,const std::vector<std::vector<std::string>> &v,int b) const {
        return b >= 0 && static_cast<size_t>(b) < v.size() ? matchAny(s,p,v[b]) : 0;
    }
    size_t backwardMatch(const RangeText &s,size_t p,const std::string &token,size_t &checked) const {
        struct Check {
            size_t &checked,&position,length;
            ~Check() { checked = std::max(checked,std::min(position+1,length)); }
        } check{checked,p,s.size()};
        const size_t begin = p;
        for (char c : token) {
            if (c == '\v' || c == '\b') {
                const size_t from = p;
                while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || (c == '\v' && (s[p] == '\r' || s[p] == '\n')))) ++p;
                if (from == p) return 0;
            } else {
                if (p == s.size() || (l_.ignoreCase ? folded(s[p]) : s[p]) != (l_.ignoreCase ? folded(c) : c)) return 0;
                ++p;
            }
        }
        return p-begin;
    }
    int style(const Frame &f) const {
        return f.kind < 8 ? Udl::delimiterStyle(f.kind) : f.kind == 8 ? 1 :
            f.kind == 9 ? (l_.separateLineStyle ? 20 : 1) : 4;
    }
    uint32_t mask(const std::vector<Frame> &stack) const {
        if (stack.empty()) return Udl::allMask;
        const auto &f = stack.back();
        return l_.nesting[style(f)] | (f.kind == 8 || f.kind == 9 ? Udl::commentFoldersMask : 0);
    }
    bool lineAllowed(const RangeText &s,size_t p) const {
        if (l_.pureLineComment == 0) return true;
        if (l_.pureLineComment == 1) return p == 0;
        return s.find_first_not_of(" \t",0) >= p;
    }
    bool boundary(const RangeText &s,size_t p,const std::vector<Frame> &stack) const {
        if (p >= s.size() || std::isspace(static_cast<unsigned char>(s[p]))) return true;
        if (!stack.empty()) {
            const auto &f = stack.back();
            if (f.kind < 10 && branchToken(s,p,pairs_[f.kind].close,f.branch)) return true;
            if (f.kind >= 10 && s[p] == l_.quotes[f.kind-10]) return true;
        }
        const auto allowed = mask(stack);
        if ((allowed&0x1000000) && matchAny(s,p,operators1_)) return true;
        for (int k = 0; k < 10; ++k) {
            const uint32_t bit = k < 8 ? 1u<<k : k == 8 ? 0x100 : 0x200;
            if (!(allowed&bit)) continue;
            for (const auto &g : pairs_[k].open) if (matchAny(s,p,g)) return true;
        }
        return false;
    }
    size_t number(const RangeText &s,size_t p,const std::vector<Frame> &stack) const {
        const auto digit = [&](size_t n) { return n < s.size() && s[n] >= '0' && s[n] <= '9'; };
        const auto decimal = [&](char c) { return (c == '.' && l_.decimalSeparator != 1) || (c == ',' && l_.decimalSeparator != 0); };
        size_t i = p;
        if (i < s.size() && (s[i] == '-' || s[i] == '+')) ++i;
        bool ranged = false;
        for (;;) {
            bool prefixed = false, extended = false, needsSuffix = false, suffix1 = false, terminal = false;
            bool dot = false, exponent = false, have = false;
            auto n = matchAny(s,i,numbers_[1]);
            if (n && (digit(i+n) || matchAny(s,i+n,numbers_[2]))) {
                i += n; prefixed = extended = exponent = true;
            } else {
                n = matchAny(s,i,numbers_[0]);
                if (n && digit(i+n)) { i += n; prefixed = exponent = true; }
            }
            for (;;) {
                // A range is tested before a decimal point or punctuation boundary.
                const auto range = !ranged ? matchAny(s,i,numbers_[6]) : 0;
                if (have && range && (!needsSuffix || suffix1)) {
                    i += range; ranged = true; break;
                }
                if (have && boundary(s,i,stack)) return needsSuffix && !suffix1 ? 0 : i-p;
                if (terminal) return 0;
                if (extended && (n = matchAny(s,i,numbers_[2]))) { i += n; have = true; continue; }
                if (!prefixed && !suffix1 && (n = matchAny(s,i,numbers_[4]))) {
                    if (!have) return 0;
                    i += n; suffix1 = true; needsSuffix = false; continue;
                }
                if (!prefixed && !suffix1 && (n = matchAny(s,i,numbers_[3]))) {
                    i += n; needsSuffix = exponent = have = true; continue;
                }
                if (have && (n = matchAny(s,i,numbers_[5]))) { i += n; terminal = true; continue; }
                if (digit(i)) { ++i; have = true; continue; }
                if (!dot && i < s.size() && decimal(s[i]) && digit(i+1)) {
                    ++i; dot = true; continue;
                }
                if (!exponent && have && i < s.size() && folded(s[i]) == 'e') {
                    size_t next = i+1;
                    if (next < s.size() && (s[next] == '+' || s[next] == '-')) ++next;
                    if (digit(next)) { i = next; exponent = true; continue; }
                }
                return 0;
            }
            if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
        }
    }
public:
    explicit Lexer(const CustomLanguage &l,const UdlLimits &limits) : l_(l),limits_(limits) {
        for (int i = 0; i < 8; ++i) {
            Udl::groups(l.delimiters[i].open,pairs_[i].open);
            Udl::groups(l.delimiters[i].escape,pairs_[i].escape);
            Udl::groups(l.delimiters[i].close,pairs_[i].close);
            Udl::backwardTokens(i == 0 ? l.keywords : i == 1 ? l.keywords2 : l.extraKeywords[i-2],keywords_[i]);
        }
        Udl::groups(l.blockOpen,pairs_[8].open); Udl::groups(l.blockClose,pairs_[8].close);
        Udl::groups(l.lineComments,pairs_[9].open);
        if (!l.lineComment.empty()) pairs_[9].open.push_back({l.lineComment});
        Udl::groups(l.lineContinue,pairs_[9].escape); Udl::groups(l.lineClose,pairs_[9].close);
        folders_[0] = {Udl::tokens(l.foldOpen),Udl::tokens(l.foldMiddle),Udl::tokens(l.foldClose)};
        for (int g = 0; g < 2; ++g) for (int k = 0; k < 3; ++k) Udl::backwardTokens(l.folders[g][k],folders_[g+1][k]);
        for (size_t i = 0; i < numbers_.size(); ++i) numbers_[i] = Udl::tokens(l.numbers[i]);
        operators1_ = Udl::tokens(l.operatorTokens);
        for (char c : l.operators) operators1_.push_back(std::string(1,c));
        Udl::backwardTokens(l.operatorWords,operators2_);
        const auto multiline = [&](const std::vector<std::string> &tokens) {
            for (const auto &t : tokens) multilineRules_ |= t.find('\v') != std::string::npos;
        };
        for (const auto &tokens : keywords_) multiline(tokens);
        for (const auto &g : folders_) for (const auto &tokens : g) multiline(tokens);
        multiline(operators2_);
    }
    int SCI_METHOD Version() const override { return Scintilla::lvRelease5; }
    void SCI_METHOD Release() override { delete this; }
    const char *SCI_METHOD GetName() override { return "notepadsharp_custom"; }
    int SCI_METHOD GetIdentifier() override { return 0; }
    const char *SCI_METHOD PropertyNames() override { return ""; }
    int SCI_METHOD PropertyType(const char *) override { return 0; }
    const char *SCI_METHOD DescribeProperty(const char *) override { return ""; }
    Sci_Position SCI_METHOD PropertySet(const char *,const char *) override { return -1; }
    const char *SCI_METHOD PropertyGet(const char *) override { return ""; }
    const char *SCI_METHOD DescribeWordListSets() override { return ""; }
    Sci_Position SCI_METHOD WordListSet(int,const char *) override { return -1; }
    void *SCI_METHOD PrivateCall(int,void *) override { return nullptr; }
    int SCI_METHOD LineEndTypesSupported() override { return 0; }
    int SCI_METHOD AllocateSubStyles(int,int) override { return -1; }
    int SCI_METHOD SubStylesStart(int) override { return -1; }
    int SCI_METHOD SubStylesLength(int) override { return 0; }
    int SCI_METHOD StyleFromSubStyle(int n) override { return n; }
    int SCI_METHOD PrimaryStyleFromStyle(int n) override { return n; }
    void SCI_METHOD FreeSubStyles() override {}
    void SCI_METHOD SetIdentifiers(int,const char *) override {}
    int SCI_METHOD DistanceToSecondaryStyles() override { return 0; }
    const char *SCI_METHOD GetSubStyleBases() override { return ""; }
    int SCI_METHOD NamedStyles() override { return 24; }
    const char *SCI_METHOD NameOfStyle(int n) override {
        static const char *names[] = {"default","comment","keyword","keyword2","string","number","operator",
            "keyword3","keyword4","keyword5","keyword6","keyword7","keyword8",
            "delimiter2","delimiter3","delimiter4","delimiter5","delimiter6","delimiter7","delimiter8",
            "linecomment","foldercode1","foldercode2","foldercomment"};
        return n >= 0 && n < 24 ? names[n] : "";
    }
    const char *SCI_METHOD TagsOfStyle(int n) override { return NameOfStyle(n); }
    const char *SCI_METHOD DescriptionOfStyle(int n) override { return NameOfStyle(n); }
    void SCI_METHOD Lex(Sci_PositionU start,Sci_Position length,int,Scintilla::IDocument *doc) override {
        try {
            const auto total = doc->Length();
            const auto requestedEnd = std::min(total,static_cast<Sci_Position>(start)+length);
            auto line = doc->LineFromPosition(start);
            // Both successful and failed multipart matches record their forward
            // dependencies. Revisit the first word even beyond 64 KiB, without
            // rescanning unrelated text before every edit.
            while (line) {
                const auto id = doc->GetLineState(line-1);
                if (id < 0 || static_cast<size_t>(id) >= states_.size() ||
                    (!states_[id].pending && !states_[id].dependency)) break;
                --line;
            }
            const auto prior = line ? doc->GetLineState(line-1) : 0;
            std::vector<Frame> stack = prior >= 0 && static_cast<size_t>(prior) < states_.size() ? states_[prior].stack : std::vector<Frame>{};
            size_t pending = 0,dependency = 0; int pendingStyle = 0;
            bool propagate = false;
            while (doc->LineStart(line) < total && (doc->LineStart(line) < requestedEnd || propagate)) {
                const auto begin = doc->LineStart(line), end = std::min(total,doc->LineStart(line+1));
                const int previous = doc->GetLineState(line);
                State state; state.stack = stack;
                state.lineComment = std::any_of(stack.begin(),stack.end(),[](const Frame &f) { return f.kind == 9; });
                RangeText s(doc,begin,end);
                RangeText ahead(doc,begin,total);
                size_t checked = dependency;
                const auto &lookAhead = [&]() -> const RangeText & { return ahead; };
                size_t runBegin = 0,runEnd = 0; int runColour = -1;
                const auto flush = [&] {
                    if (runEnd == runBegin) return;
                    doc->StartStyling(begin+runBegin);
                    if (!doc->SetStyleFor(runEnd-runBegin,static_cast<char>(runColour)))
                        throw std::runtime_error("UDL style write failed");
                    runBegin = runEnd;
                };
                const auto paint = [&](size_t from,size_t to,int colour) {
                    if (from == to) return;
                    if (runColour != colour || runEnd != from) {
                        flush(); runBegin = from; runColour = colour;
                    }
                    runEnd = to;
                };
                const auto folder = [&](int action) {
                    if (action != 0) --state.delta;
                    state.low = std::min(state.low,state.delta);
                    if (action != 2) ++state.delta;
                };
                size_t i = std::min(pending,s.size());
                if (pending) {
                    paint(0,i,pendingStyle);
                    pending -= i;
                }
                while (i < s.size()) {
                    const auto from = i; int colour = stack.empty() ? 0 : style(stack.back());
                    uint32_t allowed = mask(stack);
                    if (!stack.empty()) {
                        const auto f = stack.back();
                        if (f.kind >= 10) {
                            if (s[i] == '\\') i += std::min<size_t>(2,s.size()-i);
                            else if (s[i++] == l_.quotes[f.kind-10]) stack.pop_back();
                            paint(from,i,colour); continue;
                        }
                        auto n = f.kind < 8 ? branchToken(s,i,pairs_[f.kind].escape,f.branch) : 0;
                        if (n) {
                            i += n;
                            if (i < s.size()) {
                                const auto c = static_cast<unsigned char>(s[i]);
                                i += std::min(s.size()-i,c < 0x80 ? size_t(1) : c < 0xe0 ? size_t(2) : c < 0xf0 ? size_t(3) : size_t(4));
                            }
                            paint(from,i,colour); continue;
                        }
                        n = branchToken(s,i,pairs_[f.kind].close,f.branch);
                        if (n) {
                            i += n; stack.pop_back();
                            if (f.kind == 8 && l_.foldComments) folder(2);
                            paint(from,i,colour); continue;
                        }
                    }
                    bool found = false;
                    // Forward constructs take priority over backward keyword lists.
                    for (int k = 0; k < 10 && !found; ++k) {
                        if (!(allowed&(k < 8 ? 1u<<k : k == 8 ? 0x100 : 0x200)) || (k == 9 && !lineAllowed(s,i))) continue;
                        size_t best = 0; int branch = 0;
                        for (size_t b = 0; b < pairs_[k].open.size(); ++b) {
                            const auto n = matchAny(s,i,pairs_[k].open[b]);
                            if (n > best) { best = n; branch = static_cast<int>(b); }
                        }
                        if (best) {
                            if (stack.size() >= limits_.nesting) throw std::runtime_error("UDL nesting budget");
                            stack.push_back({k,branch}); colour = style(stack.back()); i += best; found = true;
                            if (k == 8 && l_.foldComments) folder(0);
                            if (k == 9 && s.find_first_not_of(" \t") == from) state.lineComment = true;
                        }
                    }
                    if (!found && stack.empty() && l_.quotes.find(s[i]) != std::string::npos) {
                        stack.push_back({10+static_cast<int>(l_.quotes.find(s[i])),0}); ++i; colour = 4; found = true;
                    }
                    if (!found && (allowed&0x4000000) && (!i || !word(s[i-1]) || boundary(s,i-1,stack))) {
                        const auto n = number(s,i,stack);
                        if (n) { i += n; colour = 5; found = true; }
                    }
                    for (int g = 0; g < 3 && !found; ++g) for (int k = 0; k < 3 && !found; ++k) {
                        const uint32_t bit = g == 1 ? 0x40000u<<k : 0x200000u<<k;
                        if ((g == 0 && !stack.empty()) || (g != 0 && !(allowed&bit))) continue;
                        for (const auto &t : folders_[g][k]) {
                            const auto &source = t.find_first_of("\v\b") == std::string::npos ? s : lookAhead();
                            const auto n = g == 0 ? (match(s,i,t) ? t.size() : 0) : backwardMatch(source,i,t,checked);
                            if (!n || (word(t.front()) && i && word(s[i-1])) ||
                                (word(t.back()) && !boundary(source,i+n,stack))) continue;
                            colour = 21+g; folder(k); found = true;
                            const auto take = std::min(n,s.size()-i); i += take;
                            pending = n-take; pendingStyle = colour; break;
                        }
                    }
                    if (!found && (allowed&0x1000000)) {
                        const auto n = matchAny(s,i,operators1_);
                        if (n) { i += n; colour = 6; found = true; }
                    }
                    if (!found && (!i || boundary(s,i-1,stack) || !word(s[i-1]))) {
                        auto backward = [&](const std::vector<std::string> &tokens,int st,bool prefix) {
                            for (const auto &t : tokens) {
                                const bool multipart = t.find_first_of("\v\b") != std::string::npos;
                                const auto &source = multipart ? lookAhead() : s;
                                const auto n = backwardMatch(source,i,t,checked);
                                if (!n || ((!prefix || multipart) && !boundary(source,i+n,stack))) continue;
                                size_t to = i+n;
                                if (prefix && !multipart) while (to < s.size() && !boundary(s,to,stack)) ++to;
                                if (prefix && multipart && to < source.size() && std::isspace(static_cast<unsigned char>(source[to]))) {
                                    size_t next = to;
                                    while (next < source.size() && (source[next] == ' ' || source[next] == '\t' ||
                                        (t.find('\v') != std::string::npos && (source[next] == '\r' || source[next] == '\n')))) ++next;
                                    size_t wordEnd = next;
                                    while (wordEnd < source.size() && !boundary(source,wordEnd,stack)) ++wordEnd;
                                    if (wordEnd > next) to = wordEnd;
                                    checked = std::max(checked,std::min(wordEnd+1,source.size()));
                                }
                                pending = to > s.size() ? to-s.size() : 0; pendingStyle = st;
                                i = std::min(to,s.size());
                                colour = st; return true;
                            }
                            return false;
                        };
                        if (allowed&0x2000000) found = backward(operators2_,6,false);
                        for (int g = 0; g < 8 && !found; ++g)
                            if (allowed&(0x400u<<g)) found = backward(keywords_[g],Udl::keywordStyle(g),l_.keywordPrefixes[g]);
                    }
                    if (!found) {
                        ++i;
                        if (word(s[from])) while (i < s.size() && !boundary(s,i,stack)) ++i;
                    }
                    paint(from,i,colour);
                }
                flush();
                // A continued line comment belongs to the following physical line only
                // when the paired continuation token is immediately before its EOL.
                const auto eol = s.find_last_not_of("\r\n");
                for (size_t n = stack.size(); n > 0; --n) if (stack[n-1].kind == 9) {
                    const auto f = stack[n-1]; bool continued = false;
                    if (eol != std::string::npos && branchToken(s,eol+1,pairs_[9].close,f.branch) == 0 &&
                        static_cast<size_t>(f.branch) < pairs_[9].escape.size()) {
                        for (const auto &t : pairs_[9].escape[f.branch])
                            if (eol+1 >= t.size() && match(s,eol+1-t.size(),t)) continued = true;
                    }
                    if (!continued) stack.resize(n-1);
                    break;
                }
                state.stack = stack;
                dependency = checked > s.size() ? checked-s.size() : 0;
                state.dependency = dependency;
                state.pending = pending; state.pendingStyle = pending ? pendingStyle : 0;
                const int id = intern(state);
                doc->SetLineState(line,id);
                propagate = previous != id;
                if (propagate && end < total) doc->ChangeLexerState(end,total);
                ++line;
            }
        } catch (...) { doc->SetErrorStatus(SC_STATUS_FAILURE); }
    }
    void SCI_METHOD Fold(Sci_PositionU start,Sci_Position length,int,Scintilla::IDocument *doc) override {
        try {
            const auto total = doc->Length(), requestedEnd = std::min(total,static_cast<Sci_Position>(start)+length);
            auto line = doc->LineFromPosition(start);
            if (multilineRules_) while (line) {
                const auto id = doc->GetLineState(line-1);
                if (id < 0 || static_cast<size_t>(id) >= states_.size() ||
                    (!states_[id].pending && !states_[id].dependency)) break;
                --line;
            }
            if (line) --line; // The preceding line may start/end a comment fold run.
            int depth = line ? (doc->GetLevel(line-1)>>16)&SC_FOLDLEVELNUMBERMASK : SC_FOLDLEVELBASE;
            if (l_.foldComments && line) {
                const int a = doc->GetLineState(line-1), b = doc->GetLineState(line);
                if (a >= 0 && b >= 0 && static_cast<size_t>(a) < states_.size() && static_cast<size_t>(b) < states_.size() &&
                    states_[a].lineComment && states_[b].lineComment && states_[a].stack.empty()) --depth;
            }
            bool propagate = false;
            while (doc->LineStart(line) < total && (doc->LineStart(line) < requestedEnd || propagate)) {
                const auto begin = doc->LineStart(line), end = std::min(total,doc->LineStart(line+1));
                const auto id = doc->GetLineState(line);
                const auto &s = id >= 0 && static_cast<size_t>(id) < states_.size() ? states_[id] : states_[0];
                const int minimum = std::max(SC_FOLDLEVELBASE,depth+s.low);
                depth = std::clamp(depth+s.delta,SC_FOLDLEVELBASE,SC_FOLDLEVELNUMBERMASK);
                RangeText text(doc,begin,end);
                bool content = text.find_first_not_of(" \t\r\n") != std::string::npos;
                int shown = minimum, next = depth;
                if (l_.foldComments && s.lineComment && s.stack.empty()) {
                    const auto beforeId = line ? doc->GetLineState(line-1) : 0;
                    const auto afterId = end < total ? doc->GetLineState(line+1) : 0;
                    const bool before = beforeId >= 0 && static_cast<size_t>(beforeId) < states_.size() && states_[beforeId].lineComment;
                    const bool after = afterId >= 0 && static_cast<size_t>(afterId) < states_.size() && states_[afterId].lineComment;
                    if (before) ++shown;
                    if (after) ++next;
                }
                const int level = shown|(next<<16)|(next > shown ? SC_FOLDLEVELHEADERFLAG : 0)|
                    (!content && l_.foldCompact ? SC_FOLDLEVELWHITEFLAG : 0);
                propagate = doc->GetLevel(line) != level; doc->SetLevel(line,level);
                if (propagate && end < total) doc->ChangeLexerState(end,total);
                ++line;
            }
            if (doc->LineStart(line) == total) doc->SetLevel(line,depth|(depth<<16)|(l_.foldCompact ? SC_FOLDLEVELWHITEFLAG : 0));
        } catch (...) { doc->SetErrorStatus(SC_STATUS_FAILURE); }
    }
};
}
Scintilla::ILexer5 *createCustomLexer(const CustomLanguage &language,const UdlLimits &limits) { return new Lexer(language,limits); }
