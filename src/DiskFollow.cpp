#include "DiskDocument.h"
#include "FileFollower.h"
#include "picosha2.h"
#include <chrono>
#include <filesystem>
#include <limits>

struct DiskDocument::FollowState {
    FileFollower reader;
    picosha2::hash256_one_by_one hash;
    bool reset = false;
};

bool DiskDocument::beginFollow(Progress &progress,std::string &error) {
    error.clear();
    if (following()) return true;
    if (modified_ || sourceMissing_ || binary_ || sharedEdits_) {
        error = "日志跟随需要已保存的文本文件。"; return false;
    }
    auto next = std::make_shared<FollowState>();
    if (!buildLineIndex(progress,error) ||
        !stream([&](const char *bytes,size_t n) { next->hash.process(bytes,bytes+n); return true; },progress,error)) return false;
    auto hash = next->hash; hash.finish();
    if (picosha2::get_hash_hex_string(hash) != baseline_) {
        error = "文档与保存基线不一致，请重新打开。"; return false;
    }
    if (!next->reader.startFrom(path_,encoding_,size_,baseline_,[&] { return progress.cancel.load(); },error)) return false;
    if (progress.cancel) { error = "已取消开启跟随。"; return false; }
    undo_.clear(); redo_.clear(); undoDepth_ = 0; groupRemembered_ = false;
    follow_ = std::move(next); return true;
}

void DiskDocument::stopFollow() { follow_.reset(); }

bool DiskDocument::compactFollow(bool reset,const std::string &bytes,const std::string &hash,
                                 const std::string &encoding,uint64_t bom,Progress &progress,std::string &error) {
    namespace fs = std::filesystem;
    const auto suffix = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto target = (fs::u8path(directory_)/("rewrite-"+suffix)).u8string();
    const auto edits = (fs::u8path(directory_)/("edits-"+suffix)).u8string();
    struct Cleanup {
        std::vector<std::string> files;
        ~Cleanup() { std::error_code ec; for (const auto &f : files) fs::remove(fs::u8path(f),ec); }
    } cleanup{{target,edits}};
    if (!writeStreamAtomic(target,[&](const FileByteSink &sink,std::string &failure) {
        if (!reset && !stream(sink,progress,failure)) return false;
        if (progress.cancel) { failure = "已取消日志跟随。"; return false; }
        return sink(bytes.data(),bytes.size());
    },{},error) || !createFileExclusive(edits,{},error)) return false;
    const auto nextSize = (reset ? 0 : size_)+bytes.size();
    std::vector<Piece> pieces;
    if (nextSize) pieces.push_back({false,0,nextSize});
    auto oldSnapshots = snapshots_;
    const auto oldSnapshot = snapshot_,oldEdits = edits_,oldHash = snapshotHash_,oldBaseline = baseline_,oldEncoding = encoding_;
    const auto oldBom = bom_;
    std::unique_ptr<DiskChangeHistory> oldHistory;
    const auto historyCheckpoint = changeHistory_ ? changeHistory_->checkpoint() : 0;
    if (reset) {
        oldHistory = std::move(changeHistory_);
        // A freshly followed baseline has no changed characters.
    } else if (changeHistory_ && !bytes.empty()) {
        std::string text; size_t consumed = 0;
        if (!TextEncoding::decodeAvailable(bytes,encoding_,text,consumed,error) || consumed != bytes.size()) return false;
        changeHistory_->appendOriginal(changeHistory_->length(),changeHistory_->sourceBytes() ? bytes.size() : text.size());
    }
    auto oldBlocks = std::move(blocks_);
    snapshot_ = target; edits_ = edits; snapshotHash_ = baseline_ = hash;
    encoding_ = encoding; bom_ = bom; snapshots_ = {target}; blocks_.clear();
    if (progress.cancel || !persist(pieces,nextSize,false,error)) {
        snapshot_ = oldSnapshot; edits_ = oldEdits; snapshotHash_ = oldHash; baseline_ = oldBaseline;
        encoding_ = oldEncoding; bom_ = oldBom; snapshots_ = std::move(oldSnapshots); blocks_ = std::move(oldBlocks);
        if (reset) changeHistory_ = std::move(oldHistory);
        else rollbackChange(historyCheckpoint);
        if (error.empty()) error = "已取消日志跟随。";
        return false;
    }
    const bool incremental = !reset && (linesReady_ || linesAppend_);
    size_ = nextSize; pieces_ = std::move(pieces); editSize_ = 0;
    index(); linesAppend_ = incremental;
    undo_.clear(); redo_.clear(); savedState_ = historyState_ = ++nextState_; modified_ = keep_ = false;
    detection_ = {}; detection_.encoding = encoding_;
    // Old search snapshots own hard links. Only unlink our names, never truncate a shared inode.
    cleanup.files = std::move(oldSnapshots); cleanup.files.push_back(oldEdits);
    return true;
}

bool DiskDocument::pollFollow(FollowUpdate &update,Progress &progress,std::string &error,size_t maximumBytes) {
    update = {}; error.clear();
    if (!follow_) { error = "日志跟随尚未开启。"; return false; }
    if (progress.cancel) { error = "已取消日志跟随。"; return false; }
    if (!maximumBytes) return true;
    auto next = std::make_shared<FollowState>(*follow_);
    update = next->reader.poll(std::min(maximumBytes,PageBytes));
    if (!update.error.empty() || update.missing) { error = update.error; return false; }
    next->reset = next->reset || update.reset || (size_ == 0 && update.bomBytes != 0);
    if (!update.ready) {
        if (progress.cancel) { error = "已取消日志跟随。"; return false; }
        follow_ = std::move(next); return true;
    }
    const bool reset = next->reset;
    if (reset) next->hash = picosha2::hash256_one_by_one{};
    next->hash.process(update.bytes.begin(),update.bytes.end());
    auto hash = next->hash; hash.finish();
    const auto baseline = picosha2::get_hash_hex_string(hash);
    if (update.bytes.size() > static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max())-(reset ? 0 : size_)) {
        error = "日志超过平台可寻址大小。"; return false;
    }
    if ((reset && (size_ || bom_ || !update.bytes.empty())) ||
        (!update.bytes.empty() && (editSize_ >= 64*1024*1024 || blocks_.size() >= 1024))) {
        if (!compactFollow(reset,update.bytes,baseline,update.encoding,reset ? update.bomBytes : bom_,progress,error)) return false;
    } else if (!update.bytes.empty()) {
        if (progress.cancel) { error = "已取消日志跟随。"; return false; }
        const auto offset = editSize_;
        if (!appendFileDurable(edits_,offset,update.bytes,error)) return false;
        blocks_.push_back({offset,update.bytes.size(),picosha2::hash256_hex_string(update.bytes)});
        editSize_ += update.bytes.size();
        auto pieces = pieces_;
        if (!pieces.empty() && pieces.back().edit && pieces.back().offset+pieces.back().length == offset)
            pieces.back().length += update.bytes.size();
        else pieces.push_back({true,offset,update.bytes.size()});
        const auto oldBaseline = baseline_; baseline_ = baseline;
        const auto historyCheckpoint = changeHistory_ ? changeHistory_->checkpoint() : 0;
        if (changeHistory_) {
            std::string text; size_t consumed = 0;
            if (!TextEncoding::decodeAvailable(update.bytes,encoding_,text,consumed,error) ||
                consumed != update.bytes.size()) return false;
            changeHistory_->appendOriginal(changeHistory_->length(),
                changeHistory_->sourceBytes() ? update.bytes.size() : text.size());
        }
        if (progress.cancel || !persist(pieces,size_+update.bytes.size(),false,error)) {
            baseline_ = oldBaseline;
            rollbackChange(historyCheckpoint);
            // Durable but unpublished bytes remain unreferenced. Retry rereads the source
            // and appends after them; no shared snapshot's extents are ever overwritten.
            if (error.empty()) error = "已取消日志跟随。";
            return false;
        }
        const bool incremental = linesReady_ || linesAppend_;
        size_ += update.bytes.size(); pieces_ = std::move(pieces);
        index(); linesAppend_ = incremental;
        savedState_ = historyState_ = ++nextState_; modified_ = keep_ = false;
    }
    if (progress.cancel && update.bytes.empty() && !reset) { error = "已取消日志跟随。"; return false; }
    next->reset = reset && update.bytes.empty();
    follow_ = std::move(next);
    update.reset = reset;
    progress.bytes += update.bytesRead;
    return true;
}
