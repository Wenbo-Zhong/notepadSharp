#include "DiskChangeHistory.h"
#include "DiskDocument.h"
#include "EncodedPositions.h"
#include "StreamArtifacts.h"
#include "NativeCase.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include "ScintillaTypes.h"
#include "Debugging.h"
#include "Position.h"
#include "SplitVector.h"
#include "Partitioning.h"
#include "RunStyles.h"
#include "SparseVector.h"
#include "ChangeHistory.h"
#include "CaseConvert.h"

using Scintilla::Internal::ChangeHistory;
const char *nativeCaseMapping(uint32_t scalar,bool upper) {
    return Scintilla::Internal::CaseConvert(scalar,upper ? Scintilla::Internal::CaseConversion::upper :
        Scintilla::Internal::CaseConversion::lower);
}
namespace Scintilla::Internal::Platform {
void Assert(const char *condition,const char *file,int line) noexcept {
    std::fprintf(stderr,"Change history assertion: %s (%s:%d)\n",condition,file,line);
    std::abort();
}
}
struct DiskChangeHistory::Impl {
    struct Action { uint64_t begin,length; bool insert; };
    struct Event { uint64_t kind,begin,length; };
    uint64_t initial;
    std::unique_ptr<ChangeHistory> history;
    std::vector<Action> actions;
    std::vector<Event> journal;
    size_t current = 0;
    int64_t saved = 0,detached = -1;
    bool sourceBytes = false;
    explicit Impl(uint64_t length) : initial(length),history(std::make_unique<ChangeHistory>(length)) {}
    void event(Event e) {
        const auto size = static_cast<uint64_t>(history->Length());
        if (e.kind <= 1) {
            if (!e.length || e.begin > size || (!e.kind && e.length > size-e.begin) ||
                (e.kind && e.length > INT64_MAX-size)) throw std::runtime_error("修改轨迹范围无效。");
            // UndoHistory::AppendAction, followed by CellBuffer's history update.
            if (saved >= 0 && current < static_cast<uint64_t>(saved)) {
                saved = -1; if (detached < 0) detached = current;
            } else if (detached >= 0 && static_cast<uint64_t>(detached) > current) detached = current;
            actions.resize(current);
            actions.push_back({e.begin,e.length,e.kind == 1}); ++current;
            const bool beforeSave = saved > 0 && static_cast<uint64_t>(saved) > current;
            if (e.kind) history->Insert(e.begin,e.length,true,beforeSave);
            else history->DeleteRangeSavingHistory(e.begin,e.length,beforeSave,
                detached >= 0 && static_cast<uint64_t>(detached) <= current);
        } else if (e.kind == 2) {
            if (e.begin > actions.size()) throw std::runtime_error("修改轨迹撤销位置无效。");
            while (current > e.begin) {
                const auto &a = actions[current-1];
                const bool before = saved < 0 || static_cast<uint64_t>(saved) >= current;
                const bool detach = detached >= 0 && static_cast<uint64_t>(detached) < current;
                if (before) history->StartReversion();
                if (a.insert) history->DeleteRange(a.begin,a.length,before && !detach);
                else history->UndoDeleteStep(a.begin,a.length,detach);
                --current;
            }
            while (current < e.begin) {
                const auto &a = actions[current];
                const bool before = saved < 0 || static_cast<uint64_t>(saved) > current;
                const bool detach = detached >= 0 && static_cast<uint64_t>(detached) <= current;
                if (a.insert) history->Insert(a.begin,a.length,true,before && !detach);
                else history->DeleteRangeSavingHistory(a.begin,a.length,
                    saved > 0 && static_cast<uint64_t>(saved) > current,detach);
                if (saved >= 0 && static_cast<uint64_t>(saved) <= current) history->EndReversion();
                ++current;
            }
        } else if (e.kind == 3) {
            saved = current; detached = -1; history->SetSavePoint();
        } else if (e.kind == 4) {
            if (e.begin != size || e.length > INT64_MAX-size) throw std::runtime_error("日志修改轨迹范围无效。");
            history->Insert(e.begin,e.length,false,false);
        } else if (e.kind >= 5 && e.kind <= 12) {
            const bool deletion = e.kind >= 9;
            const int edition = static_cast<int>(e.kind-(deletion ? 8 : 4));
            if (e.begin > size || e.length > size-e.begin || (deletion && e.length))
                throw std::runtime_error("修改轨迹初始标记范围无效。");
            history->EditionCreateCurrent(e.begin,e.length,edition);
        } else throw std::runtime_error("修改轨迹事件无效。");
        journal.push_back(e);
    }
};
DiskChangeHistory::DiskChangeHistory(uint64_t length) : impl_(std::make_unique<Impl>(length)) {
    if (length > INT64_MAX) throw std::runtime_error("修改轨迹超过平台文件大小。");
}
DiskChangeHistory::~DiskChangeHistory() = default;
size_t DiskChangeHistory::position() const { return impl_->current; }
size_t DiskChangeHistory::checkpoint() const { return impl_->journal.size(); }
uint64_t DiskChangeHistory::length() const { return impl_->history->Length(); }
bool DiskChangeHistory::sourceBytes() const { return impl_->sourceBytes; }
void DiskChangeHistory::seed(const std::vector<Span> &spans) {
    if (!impl_->journal.empty()) throw std::runtime_error("修改轨迹初始标记只能载入一次。");
    for (const auto &s : spans) {
        if (s.edition < 1 || s.edition > 4 || s.end < s.begin)
            throw std::runtime_error("修改轨迹初始标记无效。");
        impl_->event({(s.deletion ? 8u : 4u)+s.edition,s.begin,s.deletion ? 0 : s.end-s.begin});
    }
}
bool DiskChangeHistory::descendsFrom(const DiskChangeHistory &before) const {
    const auto &a = before.impl_->journal,&b = impl_->journal;
    return impl_->initial == before.impl_->initial && impl_->sourceBytes == before.impl_->sourceBytes &&
        b.size() >= a.size() && std::equal(a.begin(),a.end(),b.begin(),[](const auto &x,const auto &y) {
            return x.kind == y.kind && x.begin == y.begin && x.length == y.length;
        });
}
void DiskChangeHistory::replace(uint64_t begin,uint64_t removed,uint64_t inserted) {
    if (removed) impl_->event({0,begin,removed});
    if (inserted) impl_->event({1,begin,inserted});
}
void DiskChangeHistory::move(size_t position) { impl_->event({2,position,0}); }
void DiskChangeHistory::save() { impl_->event({3,0,0}); }
void DiskChangeHistory::appendOriginal(uint64_t begin,uint64_t length) { impl_->event({4,begin,length}); }
void DiskChangeHistory::rollback(size_t checkpoint) {
    auto next = std::make_unique<Impl>(impl_->initial);
    next->sourceBytes = impl_->sourceBytes;
    for (size_t i = 0;i < checkpoint;++i) next->event(impl_->journal[i]);
    impl_ = std::move(next);
}
std::unique_ptr<DiskChangeHistory> DiskChangeHistory::clone() const {
    auto result = std::make_unique<DiskChangeHistory>(impl_->initial);
    result->impl_->sourceBytes = impl_->sourceBytes;
    for (const auto &e : impl_->journal) result->impl_->event(e);
    return result;
}
std::vector<DiskChangeHistory::Span> DiskChangeHistory::spans(uint64_t begin,uint64_t end) const {
    std::vector<Span> result;
    auto &h = *impl_->history;
    end = std::min<uint64_t>(end,h.Length()); begin = std::min(begin,end);
    for (uint64_t p = begin;p < end;) {
        const auto next = std::min<uint64_t>(end,h.EditionEndRun(p));
        const auto edition = h.EditionAt(p);
        if (edition > 0) result.push_back({p,next,static_cast<unsigned>(edition),false});
        if (next <= p) break;
        p = next;
    }
    for (uint64_t p = begin;p <= end;) {
        const auto mask = h.EditionDeletesAt(p);
        for (unsigned edition = 1;edition <= 4;++edition)
            if (mask&(1u<<(edition-1))) result.push_back({p,p,edition,true});
        const auto next = static_cast<uint64_t>(h.EditionNextDelete(p));
        if (next <= p) break;
        p = next;
    }
    return result;
}
bool DiskChangeHistory::write(const FileByteSink &sink) const {
    const uint64_t header[]{impl_->sourceBytes ? 0x4e53434849535431ULL : 0x4e53434849535432ULL,
        impl_->initial,impl_->journal.size()};
    if (!sink(reinterpret_cast<const char *>(header),sizeof(header))) return false;
    for (const auto &e : impl_->journal)
        if (!sink(reinterpret_cast<const char *>(&e),sizeof(e))) return false;
    return true;
}
std::unique_ptr<DiskChangeHistory> DiskChangeHistory::read(const std::string &path,uint64_t expectedLength,
    const std::function<bool()> &cancel,std::string &error) {
    try {
        std::ifstream in(std::filesystem::u8path(path),std::ios::binary|std::ios::ate);
        const auto bytes = in.tellg(); in.seekg(0);
        uint64_t header[3]{};
        if (!in.read(reinterpret_cast<char *>(header),sizeof(header)) ||
            (header[0] != 0x4e53434849535431ULL && header[0] != 0x4e53434849535432ULL) ||
            header[1] > INT64_MAX || bytes < static_cast<std::streamoff>(sizeof(header)) ||
            header[2] != (static_cast<uint64_t>(bytes)-sizeof(header))/sizeof(Impl::Event) ||
            (static_cast<uint64_t>(bytes)-sizeof(header))%sizeof(Impl::Event))
            throw std::runtime_error("修改轨迹文件损坏。");
        auto result = std::make_unique<DiskChangeHistory>(header[1]);
        result->impl_->sourceBytes = header[0] == 0x4e53434849535431ULL;
        for (uint64_t i = 0;i < header[2];++i) {
            if (cancel && cancel()) throw std::runtime_error("已取消恢复修改轨迹。");
            Impl::Event e{};
            if (!in.read(reinterpret_cast<char *>(&e),sizeof(e))) throw std::runtime_error("修改轨迹事件缺失。");
            result->impl_->event(e);
        }
        if (expectedLength != UINT64_MAX && result->length() != expectedLength)
            throw std::runtime_error("修改轨迹与文档长度不一致。");
        return result;
    } catch (const std::exception &e) { error = e.what(); return {}; }
}

void DiskDocument::changeHistoryEnabled(bool enabled) { changeHistoryEnabled_ = enabled; }
std::shared_ptr<EncodedPositions> DiskDocument::historyPositions(Progress &progress,std::string &error) const {
    if (!historyPositions_) historyPositions_ = EncodedPositions::create(
        [this](uint64_t p,size_t n,std::string &b,std::string &e) { return read(p,n,b,e); },
        size_,contentStart(),encoding_,binary_,[&] { return progress.cancel.load(); },error);
    return historyPositions_;
}
bool DiskDocument::utf8Position(uint64_t raw,uint64_t &text,Progress &progress,std::string &error) const {
    const auto positions = historyPositions(progress,error);
    return positions && positions->map([this](uint64_t p,size_t n,std::string &b,std::string &e) {
        return read(p,n,b,e);
    },raw,true,text,[&] { return progress.cancel.load(); },error);
}
bool DiskDocument::sourcePosition(uint64_t text,uint64_t &raw,Progress &progress,std::string &error) const {
    const auto positions = historyPositions(progress,error);
    return positions && positions->map([this](uint64_t p,size_t n,std::string &b,std::string &e) {
        return read(p,n,b,e);
    },text,false,raw,[&] { return progress.cancel.load(); },error);
}
std::vector<DiskChangeHistory::Span> DiskDocument::changeSpans(uint64_t begin,uint64_t end) const {
    if (!changeHistoryEnabled_ || !changeHistory_) return {};
    if (changeHistory_->sourceBytes()) return changeHistory_->spans(begin,end);
    Progress progress; std::string error;
    const auto positions = historyPositions(progress,error);
    const TextEncoding::ByteReader reader = [this](uint64_t p,size_t n,std::string &b,std::string &e) { return read(p,n,b,e); };
    uint64_t a = 0,b = 0;
    if (!positions || !positions->map(reader,begin,true,a,{},error) ||
        !positions->map(reader,end,true,b,{},error)) return {};
    std::vector<DiskChangeHistory::Span> result;
    for (auto span : changeHistory_->spans(a,b)) {
        const auto textBegin = span.begin;
        if (!positions->map(reader,span.begin,false,span.begin,{},error,!span.deletion) ||
            !positions->map(reader,span.end,false,span.end,{},error)) return {};
        if (span.deletion) {
            uint64_t exact = 0;
            if (!positions->map(reader,span.begin,true,exact,{},error)) return {};
            if (exact != textBegin) continue;
        }
        if (span.deletion || span.begin < span.end) result.push_back(span);
    }
    return result;
}
std::vector<DiskChangeHistory::Span> DiskDocument::changeTextSpans(uint64_t begin,uint64_t end) const {
    if (!changeHistoryEnabled_ || !changeHistory_) return {};
    if (!changeHistory_->sourceBytes()) return changeHistory_->spans(begin,end);
    Progress progress; std::string error;
    const auto positions = historyPositions(progress,error);
    const TextEncoding::ByteReader reader = [this](uint64_t p,size_t n,std::string &b,std::string &e) { return read(p,n,b,e); };
    uint64_t a = 0,b = 0;
    if (!positions || !positions->map(reader,begin,false,a,{},error) ||
        !positions->map(reader,end,false,b,{},error)) return {};
    auto spans = changeHistory_->spans(a,b);
    for (auto &span : spans)
        if (!positions->map(reader,span.begin,true,span.begin,{},error) ||
            !positions->map(reader,span.end,true,span.end,{},error)) return {};
    return spans;
}
bool DiskDocument::prepareChange(uint64_t begin,uint64_t removed,const std::string &bytes,
    Progress &progress,std::string &error) {
    if (!changeHistoryEnabled_ && !changeHistory_) return true;
    const auto positions = historyPositions(progress,error);
    if (!positions) return false;
    if (!changeHistory_) changeHistory_ = std::make_unique<DiskChangeHistory>(positions->size());
    const auto checkpoint = changeHistory_->checkpoint();
    if (changeHistory_->sourceBytes()) { changeHistory_->replace(begin,removed,bytes.size()); return true; }
    uint64_t a = 0,b = 0,inserted = bytes.size();
    if (!utf8Position(begin,a,progress,error) || !utf8Position(begin+removed,b,progress,error)) return false;
    if (!binary_ && TextEncoding::codecName(encoding_) != "UTF-8") {
        std::string text; size_t consumed = 0;
        if (!TextEncoding::decodeAvailable(bytes,encoding_,text,consumed,error) || consumed != bytes.size()) {
            if (error.empty()) error = "修改轨迹的插入文本截断了编码字符。";
            return false;
        }
        inserted = text.size();
    }
    try { changeHistory_->replace(a,b-a,inserted); return true; }
    catch (const std::exception &e) { rollbackChange(checkpoint); error = e.what(); return false; }
}
bool DiskDocument::prepareChanges(const std::vector<DiskChangeHistory::Edit> &changes,uint64_t expectedLength,
    std::string &error,const std::string &outputPath,const std::string &outputEncoding) {
    uint64_t length = size_;
    for (const auto &e : changes) {
        if (e.begin > length || e.removed > length-e.begin || e.inserted > INT64_MAX-(length-e.removed)) {
            error = "原生修改轨迹范围无效，文档保留。"; return false;
        }
        length = length-e.removed+e.inserted;
    }
    if (length != expectedLength) { error = "原生修改轨迹与提交长度不一致，文档保留。"; return false; }
    if (!changeHistoryEnabled_ && !changeHistory_) return true;
    Progress progress;
    const auto before = historyPositions(progress,error);
    if (!before) return false;
    if (!changeHistory_) changeHistory_ = std::make_unique<DiskChangeHistory>(before->size());
    std::shared_ptr<EncodedPositions> after;
    std::ifstream output;
    const TextEncoding::ByteReader reader = [&](uint64_t p,size_t n,std::string &bytes,std::string &failure) {
        output.clear(); output.seekg(static_cast<std::streamoff>(p)); bytes.resize(n);
        if (!output.read(bytes.data(),n)) { failure = "修改轨迹输出读取失败。"; return false; }
        return true;
    };
    const bool direct = binary_ || TextEncoding::codecName(encoding_) == "UTF-8";
    const bool needsMapping = !changeHistory_->sourceBytes() && !direct &&
        std::any_of(changes.begin(),changes.end(),[](const auto &e) { return e.textBegin == UINT64_MAX; });
    if (needsMapping) {
        if (outputPath.empty()) { error = "编码修改轨迹缺少原生字符坐标。"; return false; }
        output.open(std::filesystem::u8path(outputPath),std::ios::binary);
        const auto encoding = outputEncoding.empty() ? encoding_ : outputEncoding;
        std::string bom;
        if (!output || !TextEncoding::encode("",encoding,bom,error)) return false;
        after = EncodedPositions::create(reader,expectedLength,outputEncoding.empty() ? bom_ : bom.size(),
            encoding,binary_,{},error);
        if (!after) return false;
    }
    const auto checkpoint = changeHistory_ ? changeHistory_->checkpoint() : 0;
    try {
        const bool descending = changes.size() > 1 && changes.front().begin > changes.back().begin;
        int64_t rawDelta = 0,textDelta = 0;
        for (size_t i = 0;i < changes.size();++i) {
            const auto &e = changes[i];
            uint64_t begin = e.begin,removed = e.removed,inserted = e.inserted;
            if (!changeHistory_->sourceBytes()) {
                if (e.textBegin != UINT64_MAX) {
                    begin = e.textBegin; removed = e.textRemoved; inserted = e.textInserted;
                } else if (direct) begin -= binary_ ? 0 : contentStart();
                else {
                    const auto oldRaw = descending ? e.begin : uint64_t(int64_t(e.begin)-rawDelta);
                    uint64_t oldBegin = 0,oldEnd = 0,newBegin = 0,newEnd = 0;
                    int64_t laterDelta = 0;
                    if (descending) for (size_t j = i+1;j < changes.size();++j)
                        laterDelta += int64_t(changes[j].inserted)-int64_t(changes[j].removed);
                    const auto newRaw = uint64_t(int64_t(e.begin)+laterDelta);
                    if (!utf8Position(oldRaw,oldBegin,progress,error) ||
                        !utf8Position(oldRaw+e.removed,oldEnd,progress,error) ||
                        !after->map(reader,newRaw,true,newBegin,{},error) ||
                        !after->map(reader,newRaw+e.inserted,true,newEnd,{},error)) {
                        rollbackChange(checkpoint); return false;
                    }
                    begin = uint64_t(int64_t(oldBegin)+(descending ? 0 : textDelta));
                    removed = oldEnd-oldBegin; inserted = newEnd-newBegin;
                    rawDelta += int64_t(e.inserted)-int64_t(e.removed);
                    textDelta += int64_t(inserted)-int64_t(removed);
                }
            }
            changeHistory_->replace(begin,removed,inserted);
        }
        return true;
    } catch (const std::exception &e) { rollbackChange(checkpoint); error = e.what(); return false; }
}
void DiskDocument::rollbackChange(size_t checkpoint) {
    if (changeHistory_) changeHistory_->rollback(checkpoint);
}
bool DiskDocument::clearChangeHistory(std::string &error) {
    auto old = std::move(changeHistory_);
    if (changeHistoryEnabled_) {
        Progress progress;
        const auto positions = historyPositions(progress,error);
        if (!positions) { changeHistory_ = std::move(old); return false; }
        changeHistory_ = std::make_unique<DiskChangeHistory>(positions->size());
    }
    if (!persist(pieces_,size_,modified_,error)) { changeHistory_ = std::move(old); return false; }
    undo_.clear(); redo_.clear(); groupRemembered_ = false;
    return true;
}
bool DiskDocument::nextChange(uint64_t caret,bool backwards,Location &target,bool &found,
    Progress &progress,std::string &error) const {
    found = false;
    Location current;
    if (!location(caret,current,progress,error)) return false;
    if (!changeHistoryEnabled_ || !changeHistory_) return true;
    const auto positions = historyPositions(progress,error);
    if (!positions) return false;
    const TextEncoding::ByteReader reader = [this](uint64_t p,size_t n,std::string &b,std::string &e) { return read(p,n,b,e); };
    std::vector<std::pair<uint64_t,uint64_t>> intervals;
    for (const auto &span : changeHistory_->spans(0,changeHistory_->length())) {
        if (progress.cancel) { error = "已取消修改轨迹跳转。"; return false; }
        Location first,last,lineEnd;
        uint64_t begin = span.begin,end = span.deletion ? span.begin : span.end-1;
        if (!changeHistory_->sourceBytes() &&
            (!positions->map(reader,begin,false,begin,{},error) || !positions->map(reader,end,false,end,{},error))) return false;
        if (!location(begin,first,progress,error) || !location(end,last,progress,error)) return false;
        if (span.deletion && (!linePosition(first.line,UINT64_MAX,lineEnd,progress,error) || begin > lineEnd.byte)) continue;
        intervals.emplace_back(first.line,last.line);
    }
    std::sort(intervals.begin(),intervals.end());
    std::vector<std::pair<uint64_t,uint64_t>> blocks;
    for (const auto &r : intervals) {
        if (!blocks.empty() && r.first <= blocks.back().second+1) blocks.back().second = std::max(blocks.back().second,r.second);
        else blocks.push_back(r);
    }
    if (blocks.empty()) return true;
    uint64_t line = backwards ? blocks.back().second : blocks.front().first;
    if (backwards) {
        for (auto it = blocks.rbegin();it != blocks.rend();++it)
            if (it->second < current.line) { line = it->second; break; }
    } else for (const auto &r : blocks)
        if (r.first > current.line) { line = r.first; break; }
    found = true;
    return linePosition(line,1,target,progress,error);
}
bool DiskDocument::prepareRewriteChange(const std::string &path,uint64_t outputSize,
    Progress &progress,std::string &error,const std::string &outputEncoding) {
    if (!changeHistoryEnabled_ && !changeHistory_) return true;
    // Compare the text presented to Scintilla, independently of BOM and storage
    // encoding. A UTF-8/UTF-16 conversion therefore adds no text edit.
    DiskDocument output;
    output.directory_ = directory_; output.snapshot_ = path; output.edits_ = edits_;
    output.encoding_ = outputEncoding.empty() ? encoding_ : outputEncoding;
    output.size_ = outputSize; output.binary_ = binary_; output.keep_ = true;
    output.changeHistoryEnabled_ = false;
    std::string outputBom;
    if (!TextEncoding::encode("",output.encoding_,outputBom,error)) return false;
    output.bom_ = outputEncoding.empty() ? bom_ : outputBom.size();
    if (outputSize) output.pieces_.push_back({false,0,outputSize});
    output.index();
    const auto before = historyPositions(progress,error);
    if (!before) return false;
    if (!changeHistory_) changeHistory_ = std::make_unique<DiskChangeHistory>(before->size());
    std::shared_ptr<StreamArtifacts::PrintSnapshot> oldText,newText;
    const bool raw = binary_ || changeHistory_->sourceBytes();
    const bool direct = !raw && TextEncoding::codecName(encoding_) == "UTF-8" &&
        TextEncoding::codecName(output.encoding_) == "UTF-8";
    if (!raw && !direct) {
        oldText = StreamArtifacts::PrintSnapshot::create(*this,false,progress,error);
        newText = StreamArtifacts::PrintSnapshot::create(output,false,progress,error);
        if (!oldText || !newText) return false;
    }
    std::ifstream in(std::filesystem::u8path(path),std::ios::binary);
    if (!in) { error = "无法读取重写后的修改轨迹。"; return false; }
    const auto oldSize = raw ? size_ : direct ? size_-contentStart() : oldText->size();
    const auto newSize = raw ? outputSize : direct ? outputSize-output.contentStart() : newText->size();
    uint64_t begin = 0,common = std::min(oldSize,newSize),suffix = 0;
    auto compare = [&](uint64_t oldPosition,uint64_t newPosition,size_t n,std::string &a,std::string &b) {
        if (progress.cancel) { error = "已取消修改轨迹比较。"; return false; }
        if (direct) { oldPosition += contentStart(); newPosition += output.contentStart(); }
        else if (!raw) return oldText->read(oldPosition,n,a,error) && newText->read(newPosition,n,b,error);
        if (!read(oldPosition,n,a,error)) return false;
        b.resize(n); in.clear(); in.seekg(static_cast<std::streamoff>(newPosition));
        if (!in.read(b.data(),n)) { error = "重写后的修改轨迹读取失败。"; return false; }
        return true;
    };
    std::string a,b;
    while (begin < common) {
        const auto n = static_cast<size_t>(std::min<uint64_t>(PageBytes,common-begin));
        if (!compare(begin,begin,n,a,b)) return false;
        const auto mismatch = std::mismatch(a.begin(),a.end(),b.begin());
        begin += mismatch.first-a.begin();
        if (mismatch.first != a.end()) break;
    }
    while (suffix < common-begin) {
        const auto n = static_cast<size_t>(std::min<uint64_t>(PageBytes,common-begin-suffix));
        if (!compare(oldSize-suffix-n,newSize-suffix-n,n,a,b)) return false;
        const auto mismatch = std::mismatch(a.rbegin(),a.rend(),b.rbegin());
        suffix += mismatch.first-a.rbegin();
        if (mismatch.first != a.rend()) break;
    }
    changeHistory_->replace(begin,oldSize-begin-suffix,newSize-begin-suffix);
    return true;
}
