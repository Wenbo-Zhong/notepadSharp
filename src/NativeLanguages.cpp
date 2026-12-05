#include "NativeLanguages.h"
#include "ILexer.h"
#include "Lexilla.h"
#include "Scintilla.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <climits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>
#include <vector>

namespace {
class Bytes {
    Scintilla::IDocument *doc_;
    mutable std::array<char,16384> cache_{};
    mutable Sci_Position start_ = -1, count_ = 0;
public:
    explicit Bytes(Scintilla::IDocument *doc) : doc_(doc) {}
    char operator[](Sci_Position p) const {
        if (p < 0 || p >= doc_->Length()) return 0;
        if (start_ < 0 || p < start_ || p >= start_+count_) {
            start_ = p/cache_.size()*cache_.size();
            count_ = std::min<Sci_Position>(cache_.size(),doc_->Length()-start_);
            doc_->GetCharRange(cache_.data(),start_,count_);
        }
        return cache_[p-start_];
    }
    bool match(Sci_Position p,const std::string &token) const {
        for (char c : token) if ((*this)[p++] != c) return false;
        return true;
    }
};
bool word(char c) { return static_cast<unsigned char>(c) >= 128 || std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }
struct Frame {
    int kind = 0, hashes = 0, depth = 0; // comment, string, interpolation
    char quote = 0;
    bool triple = false, raw = false;
    auto key() const { return std::tie(kind,hashes,depth,quote,triple,raw); }
    bool operator<(const Frame &b) const { return key() < b.key(); }
    bool operator==(const Frame &b) const { return key() == b.key(); }
};
struct State {
    std::vector<Frame> frames;
    int level = 0;
    bool expression = true;
    bool operator<(const State &b) const { return std::tie(frames,level,expression) < std::tie(b.frames,b.level,b.expression); }
};
class Lexer final : public Scintilla::ILexer5 {
    std::string name_;
    std::set<std::string> keywords_;
    size_t keywordBytes_ = 6; // Includes intrinsic expression words such as return.
    std::vector<State> states_{State{}};
    std::map<State,int> ids_{{State{},0}};
    bool fold_ = true;
    UdlLimits limits_;
    int intern(const State &s) {
        auto found = ids_.find(s);
        if (found != ids_.end()) return found->second;
        if (states_.size() >= limits_.states || states_.size() >= INT_MAX)
            throw std::runtime_error("语言状态超过资源限额，请在偏好设置中调整词法器状态预算。");
        auto id = static_cast<int>(states_.size()); states_.push_back(s); ids_.emplace(s,id); return id;
    }
public:
    explicit Lexer(std::string name,const UdlLimits &limits) : name_(std::move(name)),limits_(limits) {}
    int SCI_METHOD Version() const override { return Scintilla::lvRelease5; }
    void SCI_METHOD Release() override { delete this; }
    const char *SCI_METHOD GetName() override { return name_.c_str(); }
    int SCI_METHOD GetIdentifier() override { return 0; }
    const char *SCI_METHOD PropertyNames() override { return "fold"; }
    int SCI_METHOD PropertyType(const char *) override { return 0; }
    const char *SCI_METHOD DescribeProperty(const char *) override { return "Fold language blocks"; }
    Sci_Position SCI_METHOD PropertySet(const char *key,const char *value) override {
        if (std::string(key) != "fold") return -1;
        fold_ = std::string(value) != "0"; return 0;
    }
    const char *SCI_METHOD PropertyGet(const char *) override { return fold_ ? "1" : "0"; }
    const char *SCI_METHOD DescribeWordListSets() override { return "Keywords"; }
    Sci_Position SCI_METHOD WordListSet(int index,const char *words) override {
        if (index) return -1;
        keywords_.clear(); std::istringstream in(words); std::string word;
        keywordBytes_ = 6;
        while (in >> word) {
            keywordBytes_ = std::max(keywordBytes_,word.size());
            keywords_.insert(word);
        }
        return 0;
    }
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
    int SCI_METHOD NamedStyles() override { return 15; }
    const char *SCI_METHOD NameOfStyle(int n) override {
        static const char *names[] = {"default","comment","comment.line","comment.doc","number",
            "keyword","string","character","identifier.quoted","preprocessor","operator","identifier","string.error",
            "string.raw","regex"};
        return n >= 0 && n < 15 ? names[n] : "";
    }
    const char *SCI_METHOD TagsOfStyle(int n) override { return NameOfStyle(n); }
    const char *SCI_METHOD DescriptionOfStyle(int n) override { return NameOfStyle(n); }
    void SCI_METHOD Lex(Sci_PositionU begin,Sci_Position length,int,Scintilla::IDocument *doc) override {
        const bool go = name_ == "go", kotlin = name_ == "kotlin";
        Bytes text(doc);
        auto line = doc->LineFromPosition(begin);
        Sci_Position p = doc->LineStart(line);
        const auto end = std::min(doc->Length(),doc->LineStart(doc->LineFromPosition(begin+length)+1));
        State state;
        if (line) {
            const int id = doc->GetLineState(line-1);
            if (id < 0 || static_cast<size_t>(id) >= states_.size()) throw std::runtime_error("语言续行状态无效。");
            state = states_[id];
        }
        doc->StartStyling(p);
        int low = state.level;
        bool nonwhite = false;
        Sci_Position pending = 0;
        int pendingStyle = 0;
        auto flush = [&] {
            if (pending) doc->SetStyleFor(pending,static_cast<char>(pendingStyle));
            pending = 0;
        };
        auto emit = [&](Sci_Position count,int style) {
            // Keep reads cancellable even for a single enormous token.
            for (auto q = p;q < p+count;q += 16384) (void)text[q];
            if (pending && style != pendingStyle) flush();
            pendingStyle = style;
            p += count;
            while (count) {
                const auto take = std::min<Sci_Position>(count,16384-pending);
                pending += take; count -= take;
                if (pending == 16384) flush();
            }
        };
        auto push = [&](Frame f) {
            if (state.frames.size() >= limits_.nesting) throw std::runtime_error("语言嵌套超过资源限额。");
            state.frames.push_back(f);
        };
        auto raise = [&] {
            if (state.level == INT_MAX) throw std::runtime_error("语言折叠深度超过位置范围。");
            ++state.level;
        };
        auto finishLine = [&] {
            flush();
            int level = SC_FOLDLEVELBASE+std::min(low,SC_FOLDLEVELNUMBERMASK-SC_FOLDLEVELBASE);
            if (!nonwhite) level |= SC_FOLDLEVELWHITEFLAG;
            if (fold_ && state.level > low) level |= SC_FOLDLEVELHEADERFLAG;
            doc->SetLevel(line,fold_ ? level : SC_FOLDLEVELBASE);
            doc->SetLineState(line,intern(state)); ++line; low = state.level; nonwhite = false;
        };
        while (p < end) {
            const char c = text[p],next = text[p+1];
            if (c == '\r' || c == '\n') {
                int style = state.frames.empty() ? 0 : state.frames.back().kind == 0 ? 1 : state.frames.back().kind == 3 ? 14 : 6;
                if (!state.frames.empty() && state.frames.back().kind == 1 &&
                    !state.frames.back().triple && (!state.frames.back().raw || (kotlin && state.frames.back().quote == '`'))) {
                    state.frames.pop_back(); style = 12;
                }
                if (!state.frames.empty() && state.frames.back().kind == 3 && !state.frames.back().hashes) {
                    state.frames.pop_back(); style = 12;
                }
                if (state.frames.empty()) state.expression = true;
                emit(c == '\r' && next == '\n' ? 2 : 1,style); finishLine(); continue;
            }
            nonwhite |= c != ' ' && c != '\t';
            if (!state.frames.empty()) {
                auto &frame = state.frames.back();
                if (frame.kind == 3) {
                    if (c == '\\' && p+1 < end && next != '\r' && next != '\n') { emit(2,14); continue; }
                    if (c == '[') ++frame.depth;
                    else if (c == ']' && frame.depth) --frame.depth;
                    const auto close = "/"+std::string(frame.hashes,'#');
                    if (!frame.depth && text.match(p,close)) {
                        state.frames.pop_back(); state.expression = false; emit(close.size(),14);
                    } else emit(1,14);
                    continue;
                }
                if (frame.kind == 0) {
                    if (!go && c == '/' && next == '*') {
                        if (size_t(frame.depth) >= limits_.nesting || frame.depth == INT_MAX)
                            throw std::runtime_error("语言注释嵌套超过资源限额。");
                        raise(); ++frame.depth; emit(2,1);
                    }
                    else if (c == '*' && next == '/') {
                        --frame.depth; state.level = std::max(0,state.level-1); low = std::min(low,state.level);
                        if (!frame.depth) state.frames.pop_back();
                        emit(2,1);
                    } else emit(1,1);
                    continue;
                }
                if (frame.kind == 1) {
                    const int style = frame.quote == '\'' ? 7 : frame.quote == '`' && !go ? 8 : 6;
                    const std::string close = std::string(frame.triple ? 3 : 1,frame.quote)+std::string(frame.hashes,'#');
                    if (text.match(p,close)) {
                        const bool multiline = frame.triple || (frame.raw && go);
                        state.frames.pop_back();
                        state.expression = false;
                        if (multiline) { state.level = std::max(0,state.level-1); low = std::min(low,state.level); }
                        emit(close.size(),style); continue;
                    }
                    if (kotlin && frame.quote == '"' && c == '$') {
                        if (next == '{') { push({2,0,1,'}'}); emit(2,10); continue; }
                        if (word(next) && !std::isdigit(static_cast<unsigned char>(next))) {
                            auto q = p+2; while (word(text[q])) ++q;
                            emit(q-p,11); continue;
                        }
                    }
                    const std::string escape = "\\"+std::string(frame.hashes,'#');
                    if (!go && !kotlin && text.match(p,escape+"(")) {
                        push({2,0,1,')'}); emit(escape.size()+1,10); continue;
                    }
                    if (!frame.raw && text.match(p,escape) && p+static_cast<Sci_Position>(escape.size()) < end) {
                        const auto q = p+escape.size();
                        // Leave physical line endings to the line-state writer.
                        if (text[q] != '\r' && text[q] != '\n') { emit(escape.size()+1,style); continue; }
                    }
                    emit(1,style); continue;
                }
                if ((c == '(' && frame.quote == ')') || (c == '{' && frame.quote == '}')) {
                    if (frame.depth == INT_MAX) throw std::runtime_error("语言插值深度超过位置范围。");
                    ++frame.depth;
                }
                if (c == frame.quote && --frame.depth == 0) { state.frames.pop_back(); state.expression = false; emit(1,10); continue; }
            }
            if (c == '/' && next == '/') {
                auto q = p+2; while (q < end && text[q] != '\r' && text[q] != '\n') ++q;
                emit(q-p,2); continue;
            }
            if (c == '/' && next == '*') { push({0,0,1}); raise(); emit(2,1); continue; }
            int hashes = 0;
            if (!go && !kotlin && c == '#') {
                auto q = p;
                while (text[q] == '#') {
                    if (size_t(hashes) >= limits_.nesting || hashes == INT_MAX)
                        throw std::runtime_error("Swift 原始字面量分隔符超过词法器预算。");
                    ++hashes; ++q;
                }
                if (text[q] != '"' && text[q] != '/') hashes = 0;
            }
            const char quote = text[p+hashes];
            if (!go && !kotlin && quote == '/' &&
                (hashes || (state.expression && next != ' ' && next != '\t' && next != '\r' && next != '\n'))) {
                push({3,hashes,0,'/'}); emit(hashes+1,14); continue;
            }
            if (quote == '"' || (quote == '\'' && (go || kotlin)) || (quote == '`' && (go || kotlin))) {
                const bool triple = !go && quote == '"' && text.match(p+hashes,"\"\"\"");
                const bool raw = quote == '`' || (kotlin && triple);
                push({1,hashes,0,quote,triple,raw});
                if (triple || (raw && go)) raise();
                emit(hashes+(triple ? 3 : 1),quote == '\'' ? 7 : quote == '`' && kotlin ? 8 : 6); continue;
            }
            if (std::isdigit(static_cast<unsigned char>(c))) {
                auto q = p+1;
                const bool hex = c == '0' && (next == 'x' || next == 'X');
                while (word(text[q]) || (text[q] == '.' && text[q+1] != '.' &&
                    (hex ? std::isxdigit(static_cast<unsigned char>(text[q+1])) : std::isdigit(static_cast<unsigned char>(text[q+1])))) ||
                    ((text[q] == '+' || text[q] == '-') && (text[q-1] == 'e' || text[q-1] == 'E' || text[q-1] == 'p' || text[q-1] == 'P'))) ++q;
                state.expression = false; emit(q-p,4); continue;
            }
            if (word(c) || ((!go && !kotlin) && (c == '#' || c == '@'))) {
                auto q = p+1; std::string token(1,c); bool complete = true;
                while (word(text[q])) {
                    if (token.size() < keywordBytes_) token += text[q];
                    else complete = false;
                    ++q;
                }
                state.expression = complete && (token == "return" || token == "throw" || token == "case" ||
                    token == "in" || token == "try" || token == "await" || token == "if" ||
                    token == "while" || token == "guard" || token == "switch");
                emit(q-p,complete && keywords_.count(token) ? 5 : c == '#' || c == '@' ? 9 : 11); continue;
            }
            if (c == '{') raise();
            else if (c == '}') { state.level = std::max(0,state.level-1); low = std::min(low,state.level); }
            if (!std::isspace(static_cast<unsigned char>(c))) state.expression = c != ')' && c != ']' && c != '}';
            emit(1,std::isspace(static_cast<unsigned char>(c)) ? 0 : 10);
        }
        if (p == doc->Length()) finishLine();
        else flush();
    }
    void SCI_METHOD Fold(Sci_PositionU,Sci_Position,int,Scintilla::IDocument *) override {}
};
}

Scintilla::ILexer5 *createLanguageLexer(const std::string &name,const UdlLimits &limits) {
    if (name == "go" || name == "kotlin" || name == "swift") return new Lexer(name,limits);
    return CreateLexer(name.c_str());
}
