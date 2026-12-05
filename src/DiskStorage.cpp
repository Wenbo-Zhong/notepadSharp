#include "DiskDocument.h"
#include "picosha2.h"
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <set>
#include <cstring>

bool DiskDocument::snapshotChangeFrom(const DiskDocument &before,Match &range,Progress *progress) const {
    if (!before.overlayBase_) {
        if (exactChangeFrom(before,range)) return true;
        if (snapshotChangeSource_ != (before.originVersion_.empty() ? before.version() : before.originVersion_)) return false;
        range = change_; return true;
    }
    if (overlayBase_ && before.overlayBase_->originVersion_ == overlayBase_->originVersion_ &&
        before.overlayRange_.begin == overlayRange_.begin && before.overlayRange_.end == overlayRange_.end) {
        range = {overlayRange_.begin,overlayRange_.begin+before.overlayBytes_->size()}; return true;
    }
    // A live syntax snapshot may already contain the page that was just
    // committed. Its origin identifies the old baseline, not its visible bytes.
    // Verify that exact publication before relating the next draft to it.
    const auto applied = [&](const DiskDocument &base) {
        if (base.overlayBase_ || base.encoding_ != before.encoding_ || base.size_ != before.size_ ||
            base.snapshotChangeSource_ != before.overlayBase_->originVersion_ ||
            base.change_.begin != before.overlayRange_.begin || base.change_.end != before.overlayRange_.end) return false;
        for (size_t p = 0;p < before.overlayBytes_->size();) {
            if (progress && progress->cancel) return false;
            const auto n = std::min<size_t>(PageBytes,before.overlayBytes_->size()-p);
            std::string bytes,error;
            if (!base.read(before.overlayRange_.begin+p,n,bytes,error) ||
                std::memcmp(bytes.data(),before.overlayBytes_->data()+p,n) != 0) return false;
            p += n;
        }
        return true;
    };
    if (overlayBase_ && applied(*overlayBase_)) { range = overlayRange_; return true; }
    if (!overlayBase_ && applied(*this)) { range = {bom_,bom_}; return true; }
    return false;
}

bool DiskDocument::readText(uint64_t begin,uint64_t end,uint64_t limit,std::string &text,
    Progress &progress,std::string &error) const {
    text.clear(); error.clear();
    if (begin > end || end > size_ || binary_) { error = "文本范围无效或文档为二进制。"; return false; }
    bool complete = true;
    const bool scanned = TextEncoding::scan([&](uint64_t p,size_t n,std::string &bytes,std::string &failure) {
        return read(p,n,bytes,failure);
    },end,std::max(begin,contentStart()),encoding_,[&](uint32_t cp,uint64_t,uint64_t position) {
        char value[4]; size_t n = 0;
        if (cp < 0x80) value[n++] = static_cast<char>(cp);
        else if (cp < 0x800) {
            value[n++] = static_cast<char>(0xc0|(cp>>6)); value[n++] = static_cast<char>(0x80|(cp&63));
        } else if (cp < 0x10000) {
            value[n++] = static_cast<char>(0xe0|(cp>>12)); value[n++] = static_cast<char>(0x80|((cp>>6)&63));
            value[n++] = static_cast<char>(0x80|(cp&63));
        } else {
            value[n++] = static_cast<char>(0xf0|(cp>>18)); value[n++] = static_cast<char>(0x80|((cp>>12)&63));
            value[n++] = static_cast<char>(0x80|((cp>>6)&63)); value[n++] = static_cast<char>(0x80|(cp&63));
        }
        if (text.size() > limit || n > limit-text.size()) {
            complete = false; error = "文本输入超过设置中的资源预算。"; return false;
        }
        text.append(value,n); progress.bytes = position; return true;
    },[&] { return progress.cancel.load(); },error);
    if (!scanned || !complete) { text.clear(); return false; }
    return true;
}

DiskDocument::HistoryFile::~HistoryFile() {
    std::error_code ec; std::filesystem::remove(std::filesystem::u8path(path),ec);
}

void DiskDocument::spillHistory() {
    size_t memory = 0;
    for (const auto &s : undo_) memory += s.pieces.size()*sizeof(Piece);
    for (const auto &s : redo_) memory += s.pieces.size()*sizeof(Piece);
    static std::atomic<uint64_t> serial{0};
    const auto spill = [&](State &state) {
        if (memory <= historyMemoryBudget_ || state.pieces.empty()) return;
        const auto path = (std::filesystem::u8path(directory_)/("history-"+std::to_string(++serial))).u8string();
        std::string error;
        if (!writeStreamAtomic(path,[&](const FileByteSink &sink,std::string &) {
            const auto count = static_cast<uint64_t>(state.pieces.size());
            return sink(reinterpret_cast<const char *>(&count),sizeof(count)) &&
                sink(reinterpret_cast<const char *>(state.pieces.data()),state.pieces.size()*sizeof(Piece));
        },{},error)) return; // Retain exact undo in memory if the cache disk is full.
        auto owner = std::make_shared<HistoryFile>(); owner->path = path;
        state.history = std::move(owner);
        memory -= state.pieces.size()*sizeof(Piece);
        std::vector<Piece>().swap(state.pieces);
    };
    for (auto &s : undo_) spill(s);
    for (auto &s : redo_) spill(s);
}

bool DiskDocument::loadHistory(State &state,std::string &error) const {
    if (!state.history) return true;
    std::ifstream in(std::filesystem::u8path(state.history->path),std::ios::binary);
    uint64_t count = 0;
    if (!in.read(reinterpret_cast<char *>(&count),sizeof(count)) || count > 32768) {
        error = "无法读取磁盘撤销索引。"; return false;
    }
    state.pieces.resize(static_cast<size_t>(count));
    if (!in.read(reinterpret_cast<char *>(state.pieces.data()),state.pieces.size()*sizeof(Piece))) {
        error = "磁盘撤销索引不完整。"; return false;
    }
    state.history.reset(); return true;
}

std::unique_ptr<DiskDocument> DiskDocument::snapshotWithEdit(uint64_t begin,uint64_t count,const std::string &bytes,
    Progress &progress,std::string &error) const {
    error.clear();
    if (begin > size_ || count > size_-begin || bytes.size() > INT64_MAX-(size_-count) || progress.cancel) {
        error = "语法预览的页范围无效。"; return {};
    }
    auto base = snapshot(error);
    if (!base) return {};
    auto result = base->snapshot(error);
    if (!result) return {};
    if (!result->prepareChange(begin,count,bytes,progress,error)) return {};
    result->overlayBase_ = std::shared_ptr<const DiskDocument>(std::move(base));
    result->overlayBytes_ = std::make_shared<const std::string>(bytes);
    result->overlayRange_ = {begin,begin+count};
    result->changeSource_ = originVersion_.empty() ? version() : originVersion_;
    result->snapshotChangeSource_ = result->changeSource_;
    result->change_ = result->overlayRange_;
    result->size_ = size_-count+bytes.size();
    result->historyPositions_.reset();
    return result;
}

bool DiskDocument::saveCopy(const std::string &target,Progress &progress,std::string &error) const {
    namespace fs = std::filesystem;
    error.clear();
    std::error_code ec;
    const auto absolute = fs::absolute(fs::u8path(target),ec).lexically_normal().u8string();
    if (ec || target.empty()) { error = "副本路径无效。"; return false; }
    if (absolute == path_ || (fs::equivalent(fs::u8path(absolute),fs::u8path(path_),ec) && !ec)) {
        error = "副本不能覆盖当前文档的源文件。"; return false;
    }
    std::function<bool()> validator;
    const auto status = fs::symlink_status(fs::u8path(absolute),ec);
    if (ec && ec != std::errc::no_such_file_or_directory) { error = "无法检查副本目标。"; return false; }
    if (fs::exists(status)) {
        std::string expected;
        if (!sourceDigest(absolute,expected,progress)) { error = "副本目标不是可读的普通文件或已取消。"; return false; }
        validator = [&,expected] { std::string hash; return sourceDigest(absolute,hash,progress) && hash == expected; };
    }
    return writeStreamAtomic(absolute,[&](const FileByteSink &sink,std::string &failure) {
        return stream(sink,progress,failure);
    },validator,error);
}

bool DiskDocument::renameSource(const std::string &target,Progress &progress,std::string &error) {
    namespace fs = std::filesystem;
    error.clear();
    if (following() || sharedEdits_ || sourceMissing_) { error = "当前文档不能重命名源文件。"; return false; }
    std::error_code ec;
    const auto next = fs::absolute(fs::u8path(target),ec).lexically_normal().u8string();
    if (ec || target.empty()) { error = "目标路径无效。"; return false; }
    auto validator = [&](const std::string &p) {
        std::string hash; return sourceDigest(p,hash,progress) && hash == baseline_;
    };
    if (next == path_) return validator(path_);
    const auto old = path_;
    if (!renameFileValidated(old,next,validator,error)) return false;
    path_ = next;
    if (!persist(pieces_,size_,modified_,error)) {
        // Do not let a late cancellation prevent rollback of the file name.
        Progress rollback; std::string failure;
        auto reviewed = [&](const std::string &p) { std::string hash; return sourceDigest(p,hash,rollback) && hash == baseline_; };
        if (renameFileValidated(next,old,reviewed,failure)) path_ = old;
        else error += "；重命名已发生，内容仍保留于 "+next+"："+failure;
        return false;
    }
    return true;
}

bool DiskDocument::deleteSource(Progress &progress,std::string &error,std::string *trashedPath) {
    error.clear();
    if (following() || sharedEdits_ || sourceMissing_) { error = "当前文档不能删除源文件。"; return false; }
    const bool oldModified = modified_,oldKeep = keep_;
    // Retain edits until the UI has safely closed every view after trash succeeds.
    sourceMissing_ = modified_ = keep_ = true;
    if (!persist(pieces_,size_,true,error)) { sourceMissing_ = false; modified_ = oldModified; keep_ = oldKeep; return false; }
    if (!trashFileValidated(path_,[&] {
        std::string hash; return sourceDigest(path_,hash,progress) && hash == baseline_;
    },error,trashedPath)) {
        sourceMissing_ = false; modified_ = oldModified; keep_ = oldKeep;
        std::string failure;
        if (!persist(pieces_,size_,modified_,failure)) error += "；恢复索引更新失败："+failure;
        return false;
    }
    return true;
}

void DiskDocument::collectSnapshots() {
    std::set<std::string> live{snapshot_};
    for (const auto &s : undo_) live.insert(s.snapshot);
    for (const auto &s : redo_) live.insert(s.snapshot);
    std::error_code ec;
    snapshots_.erase(std::remove_if(snapshots_.begin(),snapshots_.end(),[&](const std::string &path) {
        if (live.count(path)) return false;
        // Search snapshots own independent hard links. Removing our name is safe.
        std::filesystem::remove(std::filesystem::u8path(path),ec);
        return true;
    }),snapshots_.end());
}

bool DiskDocument::compactStorage(Progress &progress,std::string &error) {
    namespace fs = std::filesystem;
    error.clear();
    if (sharedEdits_ || following()) { error = "不可变快照或日志跟随不能合并编辑历史。"; return false; }
    const auto suffix = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    std::vector<std::string> created;
    struct Cleanup {
        std::vector<std::string> &paths;
        ~Cleanup() { std::error_code ec; for (const auto &p : paths) fs::remove(fs::u8path(p),ec); }
    } cleanup{created};
    auto nextUndo = undo_,nextRedo = redo_;
    State current{pieces_,size_,snapshot_,snapshotHash_,encoding_,bom_,binary_};
    // Materialise only states referencing the old edit inode. Flat historical
    // snapshots can be retained as-is, including their noncanonical encoding bytes.
    auto flatten = [&](State &state,bool force) {
        if (!loadHistory(state,error)) return false;
        if (!force && std::none_of(state.pieces.begin(),state.pieces.end(),[](const Piece &p) { return p.edit; })) return true;
        const auto name = (fs::u8path(directory_)/("rewrite-"+suffix+std::to_string(created.size()))).u8string();
        created.push_back(name);
        picosha2::hash256_one_by_one hash;
        std::array<char,PageBytes> buffer{};
        if (!writeStreamAtomic(name,[&](const FileByteSink &sink,std::string &failure) {
            std::ifstream base(fs::u8path(state.snapshot),std::ios::binary),edits(fs::u8path(edits_),std::ios::binary);
            if (!base || !edits) { failure = "无法读取待合并的编辑历史。"; return false; }
            uint64_t written = 0;
            for (const auto &piece : state.pieces) {
                auto &in = piece.edit ? edits : base;
                in.clear(); in.seekg(static_cast<std::streamoff>(piece.offset));
                for (uint64_t remaining = piece.length;remaining;) {
                    if (progress.cancel) { failure = "已取消交换区合并，内容和历史保持不变。"; return false; }
                    const auto count = static_cast<size_t>(std::min<uint64_t>(remaining,buffer.size()));
                    in.read(buffer.data(),count);
                    if (static_cast<size_t>(in.gcount()) != count || !sink(buffer.data(),count)) {
                        failure = "交换区合并读取或写入失败。"; return false;
                    }
                    hash.process(buffer.begin(),buffer.begin()+count);
                    remaining -= count; written += count; progress.bytes += count;
                }
            }
            if (written != state.size) { failure = "编辑历史长度不一致。"; return false; }
            return true;
        },{},error)) return false;
        hash.finish(); state.snapshot = name; state.hash = picosha2::get_hash_hex_string(hash);
        state.pieces.clear(); if (state.size) state.pieces.push_back({false,0,state.size});
        return true;
    };
    if (!flatten(current,true)) return false;
    for (auto &s : nextUndo) if (!flatten(s,false)) return false;
    for (auto &s : nextRedo) if (!flatten(s,false)) return false;
    const auto nextEdits = (fs::u8path(directory_)/("edits-"+suffix)).u8string();
    created.push_back(nextEdits);
    if (!createFileExclusive(nextEdits,{},error)) return false;
    std::set<std::string> live{current.snapshot};
    for (const auto &s : nextUndo) live.insert(s.snapshot);
    for (const auto &s : nextRedo) live.insert(s.snapshot);
    const auto oldSnapshot = snapshot_,oldHash = snapshotHash_,oldEdits = edits_;
    auto oldSnapshots = snapshots_; auto oldBlocks = std::move(blocks_);
    snapshot_ = current.snapshot; snapshotHash_ = current.hash; edits_ = nextEdits;
    snapshots_.assign(live.begin(),live.end()); blocks_.clear();
    if (progress.cancel || !persist(current.pieces,size_,modified_,error)) {
        snapshot_ = oldSnapshot; snapshotHash_ = oldHash; edits_ = oldEdits;
        snapshots_ = std::move(oldSnapshots); blocks_ = std::move(oldBlocks);
        if (error.empty()) error = "已取消交换区合并。";
        return false;
    }
    pieces_ = std::move(current.pieces); undo_ = std::move(nextUndo); redo_ = std::move(nextRedo); editSize_ = 0;
    spillHistory();
    ends_.clear(); if (size_) ends_.push_back(size_);
    // Storage-only publication preserves source/version and all logical caches.
    created.clear();
    std::error_code ec;
    for (const auto &old : oldSnapshots) if (!live.count(old)) fs::remove(fs::u8path(old),ec);
    fs::remove(fs::u8path(oldEdits),ec);
    return true;
}
