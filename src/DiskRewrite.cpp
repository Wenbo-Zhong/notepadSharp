#include "DiskDocument.h"
#include "picosha2.h"
#include <chrono>
#include <filesystem>
#include <limits>

DiskDocument::Adoption::~Adoption() {
    if (!path.empty()) { std::error_code ec; std::filesystem::remove(std::filesystem::u8path(path),ec); }
}

std::unique_ptr<DiskDocument> DiskDocument::snapshot(std::string &error) const {
    namespace fs = std::filesystem;
    error.clear();
    auto copy = std::unique_ptr<DiskDocument>(new DiskDocument);
    static std::atomic<uint64_t> serial{0};
    const auto directory = fs::u8path(directory_).parent_path()/("snapshot-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+"-"+std::to_string(++serial));
    std::error_code ec;
    if (!fs::create_directory(directory,ec) || ec) { error = "无法创建搜索快照目录："+ec.message(); return {}; }
    copy->directory_ = directory.u8string();
    fs::permissions(directory,fs::perms::owner_all,fs::perm_options::replace,ec);
    if (ec) { error = ec.message(); return {}; }
    copy->snapshot_ = (directory/"snapshot").u8string();
    copy->edits_ = (directory/"edits").u8string();
    copy->manifest_ = (directory/"recovery.nspaged").u8string();
    if (!copy->lock(copy->directory_,error)) return {};
    fs::create_hard_link(fs::u8path(snapshot_),fs::u8path(copy->snapshot_),ec);
    if (!ec) fs::create_hard_link(fs::u8path(edits_),fs::u8path(copy->edits_),ec);
    if (ec) { error = "无法固定分页文档快照："+ec.message(); return {}; }
    copy->snapshots_.push_back(copy->snapshot_);
    copy->path_ = path_; copy->baseline_ = baseline_; copy->snapshotHash_ = snapshotHash_;
    copy->encoding_ = encoding_; copy->size_ = size_; copy->editSize_ = editSize_; copy->bom_ = bom_;
    copy->binary_ = binary_; copy->sourceMissing_ = sourceMissing_; copy->detection_ = detection_;
    copy->originalCharset_ = originalCharset_;
    copy->pieces_ = pieces_; copy->blocks_ = blocks_; copy->sharedEdits_ = true;
    copy->originVersion_ = originVersion_.empty() ? version() : originVersion_;
    copy->changeSource_ = changeSource_; copy->change_ = change_;
    copy->snapshotChangeSource_ = snapshotChangeSource_;
    copy->overlayBase_ = overlayBase_; copy->overlayBytes_ = overlayBytes_; copy->overlayRange_ = overlayRange_;
    copy->changeHistoryEnabled_ = changeHistoryEnabled_;
    copy->historySourceVersion_ = historySourceVersion_.empty() ? version() : historySourceVersion_;
    if (changeHistory_) copy->changeHistory_ = changeHistory_->clone();
    copy->index();
    return copy;
}

std::unique_ptr<DiskDocument::Adoption> DiskDocument::prepareAdoption(
    const DiskDocument &output,Progress &progress,std::string &error) const {
    namespace fs = std::filesystem;
    error.clear();
    auto prepared = std::make_unique<Adoption>();
    prepared->path = (fs::u8path(directory_)/("rewrite-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).u8string();
    prepared->size = output.size_; prepared->encoding = output.encoding_;
    prepared->bom = output.bom_; prepared->binary = output.binary_;
    prepared->originalCharset = output.originalCharset_;
    prepared->historySource = output.historySourceVersion_;
    if (output.changeHistory_) prepared->history = output.changeHistory_->clone();
    std::error_code ec;
    const bool flat = !output.overlayBase_ && (output.pieces_.empty() || (output.pieces_.size() == 1 &&
        !output.pieces_[0].edit && output.pieces_[0].offset == 0 && output.pieces_[0].length == output.size_));
    if (flat) {
        fs::create_hard_link(fs::u8path(output.snapshot_),fs::u8path(prepared->path),ec);
        if (!ec) prepared->hash = output.snapshotHash_;
    }
    if (prepared->hash.empty()) {
        picosha2::hash256_one_by_one hash;
        if (!writeStreamAtomic(prepared->path,[&](const FileByteSink &sink,std::string &failure) {
            return output.stream([&](const char *bytes,size_t size) {
                hash.process(bytes,bytes+size); return sink(bytes,size);
            },progress,failure);
        },{},error)) return {};
        hash.finish(); prepared->hash = picosha2::get_hash_hex_string(hash);
    }
    if (progress.cancel) { error = "已取消准备替换。"; return {}; }
    return prepared;
}

bool DiskDocument::adopt(Adoption &prepared,std::string &error) {
    if (following()) { error = "日志跟随期间文档只读。"; return false; }
    if (prepared.path.empty()) { error = "替换快照已应用。"; return false; }
    const auto oldSnapshot = snapshot_,oldHash = snapshotHash_,oldEncoding = encoding_;
    const auto oldBom = bom_; const bool oldBinary = binary_,oldCharset = originalCharset_;
    const auto historyPosition = changeHistory_ ? changeHistory_->position() : 0;
    const auto historyCheckpoint = changeHistory_ ? changeHistory_->checkpoint() : 0;
    Progress progress;
    std::unique_ptr<DiskChangeHistory> previousHistory;
    const bool inherit = prepared.history && prepared.historySource == version() &&
        (!changeHistory_ || prepared.history->descendsFrom(*changeHistory_));
    if (inherit) {
        previousHistory = std::move(changeHistory_); changeHistory_ = prepared.history->clone();
    } else if (!prepareRewriteChange(prepared.path,prepared.size,progress,error,prepared.encoding)) return false;
    std::vector<Piece> next; if (prepared.size) next.push_back({false,0,prepared.size});
    snapshots_.push_back(prepared.path);
    snapshot_ = prepared.path; snapshotHash_ = prepared.hash; encoding_ = prepared.encoding;
    bom_ = prepared.bom; binary_ = prepared.binary;
    originalCharset_ = prepared.originalCharset;
    const bool persisted = persist(next,prepared.size,true,error);
    snapshot_ = oldSnapshot; snapshotHash_ = oldHash; encoding_ = oldEncoding; bom_ = oldBom; binary_ = oldBinary;
    originalCharset_ = oldCharset;
    if (!persisted) {
        if (inherit) changeHistory_ = std::move(previousHistory);
        else rollbackChange(historyCheckpoint);
        snapshots_.pop_back(); return false;
    }
    remember(undo_,historyPosition); redo_.clear();
    snapshot_ = prepared.path; snapshotHash_ = prepared.hash; encoding_ = prepared.encoding;
    bom_ = prepared.bom; binary_ = prepared.binary; size_ = prepared.size; pieces_ = std::move(next);
    originalCharset_ = prepared.originalCharset;
    overlayBase_.reset(); overlayBytes_.reset(); originVersion_.clear(); changeSource_.clear(); snapshotChangeSource_.clear();
    detection_ = {}; detection_.encoding = encoding_;
    index(); historyState_ = ++nextState_; modified_ = keep_ = true; prepared.path.clear(); collectSnapshots();
    return true;
}

bool DiskDocument::rewrite(const FileStreamWriter &writer,Progress &progress,std::string &error,
                           const std::string &outputEncoding,const std::vector<DiskChangeHistory::Edit> *changes,
                           std::optional<bool> outputCharset) {
    error.clear();
    if (following()) { error = "日志跟随期间文档只读。"; return false; }
    std::string outputBom;
    if (!outputEncoding.empty() && !TextEncoding::encode("",outputEncoding,outputBom,error)) return false;
    const auto target = (std::filesystem::u8path(directory_)/("rewrite-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).u8string();
    struct Cleanup {
        std::string path;
        ~Cleanup() { if (!path.empty()) { std::error_code ec; std::filesystem::remove(std::filesystem::u8path(path),ec); } }
    } cleanup{target};
    picosha2::hash256_one_by_one hasher;
    uint64_t outputSize = 0;
    bool contentChanged = false;
    if (!writeStreamAtomic(target,[&](const FileByteSink &sink,std::string &failure) {
        if (progress.cancel) { failure = "已取消重写。"; return false; }
        return writer([&](const char *data,size_t n) {
            if (progress.cancel) { failure = "已取消重写，原修改保持不变。"; return false; }
            if (n > static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max())-outputSize) {
                failure = "重写输出超过平台大小。"; return false;
            }
            if (!contentChanged) {
                if (outputSize > size_ || n > size_-outputSize) contentChanged = true;
                else for (size_t p = 0;p < n && !contentChanged;) {
                    const auto count = std::min(PageBytes,n-p);
                    std::string original;
                    if (!read(outputSize+p,count,original,failure)) return false;
                    contentChanged = original.compare(0,count,data+p,count) != 0;
                    p += count;
                }
            }
            hasher.process(data,data+n); outputSize += n;
            return sink(data,n);
        },failure);
    },{},error)) return false;
    hasher.finish();
    const auto hash = picosha2::get_hash_hex_string(hasher);
    if (!contentChanged && outputSize == size_ && (outputEncoding.empty() || outputEncoding == encoding_) &&
        (!changes || changes->empty()) && (!outputCharset || *outputCharset == originalCharset_)) return true;
    const auto oldSnapshot = snapshot_,oldHash = snapshotHash_;
    const auto oldEncoding = encoding_;
    const auto oldBom = bom_;
    const bool oldBinary = binary_,oldCharset = originalCharset_;
    const auto historyPosition = changeHistory_ ? changeHistory_->position() : 0;
    const auto historyCheckpoint = changeHistory_ ? changeHistory_->checkpoint() : 0;
    if (changes) {
        if (!prepareChanges(*changes,outputSize,error,target,outputEncoding)) return false;
    } else if (!prepareRewriteChange(target,outputSize,progress,error,outputEncoding)) return false;
    std::vector<Piece> next; if (outputSize) next.push_back({false,0,outputSize});
    snapshots_.push_back(target);
    snapshot_ = target; snapshotHash_ = hash;
    if (!outputEncoding.empty()) { encoding_ = outputEncoding; bom_ = outputBom.size(); binary_ = false; }
    if (outputCharset) originalCharset_ = *outputCharset;
    if (progress.cancel || !persist(next,outputSize,true,error)) {
        snapshot_ = oldSnapshot; snapshotHash_ = oldHash; snapshots_.pop_back();
        encoding_ = oldEncoding; bom_ = oldBom; binary_ = oldBinary;
        originalCharset_ = oldCharset;
        rollbackChange(historyCheckpoint);
        if (error.empty()) error = "已取消重写。";
        return false;
    }
    snapshot_ = oldSnapshot; snapshotHash_ = oldHash;
    encoding_ = oldEncoding; bom_ = oldBom; binary_ = oldBinary;
    originalCharset_ = oldCharset;
    remember(undo_,historyPosition); redo_.clear();
    snapshot_ = target; snapshotHash_ = hash;
    if (!outputEncoding.empty()) {
        encoding_ = outputEncoding; bom_ = outputBom.size(); binary_ = false;
        detection_ = {}; detection_.encoding = encoding_;
    }
    if (outputCharset) originalCharset_ = *outputCharset;
    overlayBase_.reset(); overlayBytes_.reset(); originVersion_.clear(); changeSource_.clear(); snapshotChangeSource_.clear();
    pieces_ = std::move(next); size_ = outputSize; index(); historyState_ = ++nextState_; modified_ = keep_ = true;
    cleanup.path.clear(); collectSnapshots(); return true;
}

bool DiskDocument::convertEncoding(const std::string &encoding,Progress &progress,std::string &error) {
    error.clear();
    if (!TextEncoding::supported(encoding)) { error = "编码不受支持。"; return false; }
    if (encoding == encoding_ && !originalCharset_) return true;
    const auto inputEncoding = encoding_;
    return rewrite([&](const FileByteSink &sink,std::string &failure) {
        std::string bom;
        if (!TextEncoding::encode("",encoding,bom,failure) || !sink(bom.data(),bom.size())) return false;
        std::string text; text.reserve(PageBytes+4);
        auto flush = [&] {
            std::string bytes;
            if (!encodeDiskFragment(text,encoding,bytes,failure) || !sink(bytes.data(),bytes.size())) {
                if (failure.empty()) failure = "编码转换写入失败。";
                return false;
            }
            text.clear(); return true;
        };
        bool emitted = true;
        const bool scanned = TextEncoding::scan([this](uint64_t pos,size_t count,std::string &bytes,std::string &e) {
            return read(pos,count,bytes,e);
        },size_,contentStart(),inputEncoding,[&](uint32_t cp,uint64_t,uint64_t end) {
            if (cp < 0x80) text += static_cast<char>(cp);
            else if (cp < 0x800) { text += static_cast<char>(0xc0|(cp>>6)); text += static_cast<char>(0x80|(cp&63)); }
            else if (cp < 0x10000) {
                text += static_cast<char>(0xe0|(cp>>12)); text += static_cast<char>(0x80|((cp>>6)&63)); text += static_cast<char>(0x80|(cp&63));
            } else {
                text += static_cast<char>(0xf0|(cp>>18)); text += static_cast<char>(0x80|((cp>>12)&63));
                text += static_cast<char>(0x80|((cp>>6)&63)); text += static_cast<char>(0x80|(cp&63));
            }
            progress.bytes = end;
            if (text.size() >= PageBytes) emitted = flush();
            return emitted;
        },[&] { return progress.cancel.load(); },failure);
        return scanned && emitted && flush();
    },progress,error,encoding,nullptr,false);
}

bool DiskDocument::changeEncodingMode(const std::string &encoding,Progress &progress,std::string &error,bool reloadSource) {
    if (following()) { error = "请先停止日志跟随。"; return false; }
    reloadSource = reloadSource || originalCharset_;
    if (reloadSource && modified_) { error = "切换字符集模式前请先保存当前修改。"; return false; }
    const bool unicode = TextEncoding::codecName(encoding).compare(0,4,"UTF-") == 0;
    const bool wasUnicode = TextEncoding::codecName(encoding_).compare(0,4,"UTF-") == 0;
    if (!reloadSource && unicode == wasUnicode) return convertEncoding(encoding,progress,error);
    auto staged = reloadSource ?
        open(path_,std::filesystem::u8path(directory_).parent_path().u8string(),progress,error) : snapshot(error);
    if (!staged) return false;
    struct DiscardStage {
        DiskDocument &document;
        ~DiscardStage() { document.discard(); }
    } discardStage{*staged};
    // All Unicode modes use UTF-8 internally in the original Scintilla buffer.
    // Remove the output BOM/UTF-16 storage encoding before changing that interpretation.
    if (reloadSource) {
        if (!staged->contentStart() && !staged->reinterpretEncoding(unicode ? "UTF-8" : encoding,progress,error))
            return false;
        if (!staged->convertEncoding(encoding,progress,error)) return false;
    } else if (wasUnicode) {
        if (!staged->convertEncoding("UTF-8",progress,error) ||
            !staged->reinterpretEncoding(encoding,progress,error)) return false;
    } else {
        if (!staged->reinterpretEncoding("UTF-8",progress,error) ||
            !staged->convertEncoding(encoding,progress,error)) return false;
    }
    auto prepared = prepareAdoption(*staged,progress,error);
    if (!prepared || progress.cancel) {
        if (error.empty()) error = "已取消编码模式切换，原文保留。";
        return false;
    }
    return adopt(*prepared,error);
}
