#pragma once
#include "AtomicFile.h"
#include "TextEncoding.h"
#include "DiskChangeHistory.h"
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <map>
#include <optional>
#include <string>
#include <vector>

struct FindRequest;
struct DiskTransformRequest;
struct FollowUpdate;
// Disk snapshot + append-only edit extents. No full-file buffer or GUI access.
class DiskDocument {
public:
    static constexpr size_t PageBytes = 64*1024;
    static constexpr uint64_t NormalLimit = 16*1024*1024;
    struct Page { uint64_t begin = 0, end = 0; std::string bytes, text; };
    struct Cancellation {
        std::atomic<bool> value{false};
        const std::atomic<bool> *external = nullptr;
        bool load() const { return value.load() || (external && external->load()); }
        operator bool() const { return load(); }
        void store(bool flag) { value.store(flag); }
        Cancellation &operator=(bool flag) { store(flag); return *this; }
    };
    struct Progress { Cancellation cancel; std::atomic<uint64_t> bytes{0}; };
    struct Location { uint64_t byte = 0, line = 1, column = 1; };
    struct RegexOptions {
        bool matchCase = true, dotAll = false; uint64_t maxMatches = 1000000; int timeLimit = 2000;
        uint64_t rangeBegin = 0, rangeEnd = UINT64_MAX;
        bool firstOnly = false;
    };
    struct SearchOptions {
        bool regex = false, matchCase = false, wholeWord = false, backwards = false, wrap = true, dotAll = false;
        uint64_t skipBegin = UINT64_MAX;
        int timeLimit = 2000;
        bool unicode = true, extended = false;
        uint64_t rangeBegin = 0, rangeEnd = UINT64_MAX;
        uint64_t maxMatches = 10000000,growthLimit = 1024ULL*1024*1024;
        size_t memoryLimit = 512ULL*1024*1024;
    };
    struct Match { uint64_t begin = 0, end = 0; };
    struct SearchResult {
        Match match;
        bool found = false, wrapped = false, limited = false;
        uint64_t count = 0;
        std::vector<Match> matches;
    };
    static std::unique_ptr<DiskDocument> open(const std::string &path,const std::string &cacheRoot,
                                             Progress &progress,std::string &error);
    static std::unique_ptr<DiskDocument> create(const std::string &target,const std::string &cacheRoot,
                                               Progress &progress,std::string &error);
    static std::unique_ptr<DiskDocument> recover(const std::string &manifest,std::string &error,Progress *progress = nullptr);
    static std::unique_ptr<DiskDocument> importArchive(const std::string &cacheRoot,
        const std::string &path,const std::string &encoding,const std::string &baseline,
        bool sourceMissing,bool modified,bool binary,uint64_t size,uint64_t bom,const FileStreamWriter &writer,
        Progress &progress,std::string &error,bool originalCharset = false);
    static std::vector<std::string> recoveryFiles(const std::string &cacheRoot);
    ~DiskDocument();
    DiskDocument(const DiskDocument &) = delete;
    DiskDocument &operator=(const DiskDocument &) = delete;
    const std::string &path() const { return path_; }
    const std::string &encoding() const { return encoding_; }
    bool originalCharset() const { return originalCharset_; }
    bool setOriginalCharset(bool value,std::string &error);
    const std::string &manifest() const { return manifest_; }
    const std::string &sourceHash() const { return baseline_; }
    std::string version() const { return directory_+":"+std::to_string(revision_)+":"+encoding_; }
    // Capture fixed extents using private hard links. Future edits and closing the source are safe.
    // A snapshot may be rewritten, but cannot append to its shared edit file.
    std::unique_ptr<DiskDocument> snapshot(std::string &error) const;
    // Transient preview of an uncommitted page; never modifies the owning document.
    std::unique_ptr<DiskDocument> snapshotWithEdit(uint64_t begin,uint64_t count,const std::string &bytes,
        Progress &progress,std::string &error) const;
    struct Adoption {
        std::string path, hash, encoding;
        std::string historySource;
        std::unique_ptr<DiskChangeHistory> history;
        uint64_t size = 0, bom = 0;
        bool binary = false, originalCharset = false;
        ~Adoption();
    };
    std::unique_ptr<Adoption> prepareAdoption(const DiskDocument &output,Progress &progress,std::string &error) const;
    bool adopt(Adoption &prepared,std::string &error);
    uint64_t size() const { return size_; }
    bool binary() const { return binary_; }
    bool modified() const { return modified_; }
    bool markUnsynchronized(std::string &error);
    bool sourceMissing() const { return sourceMissing_; }
    bool exportBytes(const FileByteSink &sink,Progress &progress,std::string &error) const {
        return stream(sink,progress,error);
    }
    bool read(uint64_t begin,size_t count,std::string &bytes,std::string &error) const;
    bool readText(uint64_t begin,uint64_t end,uint64_t limit,std::string &text,
                  Progress &progress,std::string &error) const;
    bool textPage(uint64_t position,Page &page,std::string &error) const;
    bool replace(uint64_t begin,uint64_t count,const std::string &bytes,std::string &error,bool exactEdit = true,
                 Progress *progress = nullptr,const std::vector<DiskChangeHistory::Edit> *changes = nullptr);
    bool exactChangeFrom(const DiskDocument &before,Match &range) const {
        if (overlayBase_ && before.overlayBase_ &&
            overlayBase_->originVersion_ == before.overlayBase_->originVersion_ &&
            overlayRange_.begin == before.overlayRange_.begin && overlayRange_.end == before.overlayRange_.end) {
            range = {overlayRange_.begin,overlayRange_.begin+before.overlayBytes_->size()}; return true;
        }
        if (changeSource_ != (before.originVersion_.empty() ? before.version() : before.originVersion_)) return false;
        range = change_; return true;
    }
    bool snapshotChangeFrom(const DiskDocument &before,Match &range,Progress *progress = nullptr) const;
    bool undo(std::string &error);
    bool redo(std::string &error);
    void changeHistoryEnabled(bool enabled);
    std::vector<DiskChangeHistory::Span> changeSpans(uint64_t begin,uint64_t end) const;
    std::vector<DiskChangeHistory::Span> changeTextSpans(uint64_t begin,uint64_t end) const;
    bool clearChangeHistory(std::string &error);
    bool nextChange(uint64_t caret,bool backwards,Location &target,bool &found,Progress &progress,std::string &error) const;
    bool utf8Position(uint64_t raw,uint64_t &text,Progress &progress,std::string &error) const;
    bool sourcePosition(uint64_t text,uint64_t &raw,Progress &progress,std::string &error) const;
    // Group separately persisted edits/rewrite steps into one undo entry.
    void beginUndoAction() { if (!undoDepth_++) groupRemembered_ = false; }
    void endUndoAction() { if (undoDepth_ && !--undoDepth_) groupRemembered_ = false; }
    bool save(const std::string &target,Progress &progress,std::string &error,bool backup = true,
        const std::string &backupTarget = {});
    bool saveCopy(const std::string &target,Progress &progress,std::string &error) const;
    bool renameSource(const std::string &target,Progress &progress,std::string &error);
    bool deleteSource(Progress &progress,std::string &error,std::string *trashedPath = nullptr);
    bool beginFollow(Progress &progress,std::string &error);
    bool pollFollow(FollowUpdate &update,Progress &progress,std::string &error,size_t maximumBytes = PageBytes);
    void stopFollow();
    bool following() const { return follow_ != nullptr; }
    // Literal byte search (KMP); supports NUL and matches crossing pages/pieces.
    bool find(const std::string &needle,uint64_t start,uint64_t &position,
              Progress &progress,std::string &error) const;
    bool buildLineIndex(Progress &progress,std::string &error,bool editorUtf8 = true) const;
    bool linePosition(uint64_t line,uint64_t column,Location &location,Progress &progress,std::string &error) const;
    bool location(uint64_t byte,Location &location,Progress &progress,std::string &error) const;
    uint64_t lineCount() const { return lineCount_; }
    int firstLineEnding() const { return firstLineEnding_; }
    size_t lineIndexSize() const { return lines_.size(); }
    bool reinterpretEncoding(const std::string &encoding,Progress &progress,std::string &error,bool originalCharset = false);
    bool convertEncoding(const std::string &encoding,Progress &progress,std::string &error);
    bool changeEncodingMode(const std::string &encoding,Progress &progress,std::string &error,
        bool reloadSource = false);
    bool transform(const DiskTransformRequest &request,Match &outputRange,Progress &progress,std::string &error);
    // Original byte offsets; a single search respects direction/wrap/skip, enumeration is forward.
    // enumerate=true and resultLimit=0 counts without retaining result records.
    bool searchText(const std::string &pattern,const SearchOptions &options,uint64_t start,
                    SearchResult &result,Progress &progress,std::string &error,
                    bool enumerate = false,size_t resultLimit = 100000) const;
    bool replaceText(const std::string &pattern,const std::string &replacement,const SearchOptions &options,
                     uint64_t &matches,Progress &progress,std::string &error,const Match *only = nullptr);
    // Shared editor query semantics, including Boost/ICU and Boost replacement formatting.
    // Callback receives original-byte positions. Returning false stops enumeration successfully.
    bool scanSearch(const FindRequest &query,bool replacement,
                    const std::function<bool(const Match &,const std::string &)> &visit,
                    Progress &progress,std::string &error,size_t replacementLimit = 1024*1024,
                    uint64_t start = 0,bool overlapping = false,int timeLimit = 2000) const;
    const TextEncoding::Detection &detection() const { return detection_; }
    bool regexReplace(const std::string &pattern,const std::string &replacement,const RegexOptions &options,
                      uint64_t &matches,Progress &progress,std::string &error);
    // Publishes a streamed replacement as one undoable, recoverable snapshot.
    bool rewrite(const FileStreamWriter &writer,Progress &progress,std::string &error,
                 const std::string &outputEncoding = {},const std::vector<DiskChangeHistory::Edit> *changes = nullptr,
                 std::optional<bool> outputCharset = std::nullopt);
    uint64_t contentStart() const { return std::min(bom_,size_); }
    // Explicit clean close/discard; destructor retains modified recovery on abnormal shutdown.
    void discard();
    // A virtual comparison snapshot has been applied to its owning editor.
    void acknowledge();
    // Transfer a prepared import to a new window after releasing its exclusive lock.
    void retainRecovery() { keep_ = true; }
    size_t pieceCount() const { return pieces_.size(); }
    void historyMemoryBudget(size_t bytes) { historyMemoryBudget_ = bytes; spillHistory(); }
    size_t undoCount() const { return undo_.size(); }
    size_t redoCount() const { return redo_.size(); }
    void emptyUndoBuffer() { undo_.clear(); redo_.clear(); groupRemembered_ = false; collectSnapshots(); }
    // Rotate private storage without changing content, version, undo or source baseline.
    bool compactStorage(Progress &progress,std::string &error);
private:
    static bool sourceDigest(const std::string &path,std::string &hash,Progress &progress);
    DiskDocument() = default;
    struct Piece { bool edit = false; uint64_t offset = 0, length = 0; };
    struct HistoryFile {
        std::string path;
        ~HistoryFile();
    };
    struct State {
        std::vector<Piece> pieces; uint64_t size = 0; std::string snapshot, hash, encoding;
        uint64_t bom = 0; bool binary = false;
        std::shared_ptr<HistoryFile> history;
        size_t changePosition = 0;
        uint64_t identity = 0;
        bool originalCharset = false;
    };
    struct SearchText;
    std::shared_ptr<SearchText> prepareSearchText(Progress &progress,std::string &error) const;
    mutable std::shared_ptr<SearchText> searchText_;
    struct LinePoint { Location at; bool cr = false; };
    struct Block { uint64_t offset = 0, length = 0; std::string hash; };
    bool stream(const FileByteSink &sink,Progress &progress,std::string &error) const;
    bool persist(const std::vector<Piece> &pieces,uint64_t size,bool modified,std::string &error) const;
    void remember(std::vector<State> &stack,size_t changePosition = SIZE_MAX);
    bool prepareChange(uint64_t begin,uint64_t removed,const std::string &bytes,Progress &progress,std::string &error);
    bool prepareChanges(const std::vector<DiskChangeHistory::Edit> &changes,uint64_t expectedLength,std::string &error,
        const std::string &outputPath = {},const std::string &outputEncoding = {});
    bool prepareRewriteChange(const std::string &path,uint64_t size,Progress &progress,std::string &error,
        const std::string &outputEncoding = {});
    std::shared_ptr<class EncodedPositions> historyPositions(Progress &progress,std::string &error) const;
    mutable std::shared_ptr<class EncodedPositions> historyPositions_;
    void rollbackChange(size_t checkpoint);
    std::unique_ptr<DiskChangeHistory> changeHistory_;
    bool changeHistoryEnabled_ = true;
    mutable std::string changeHistoryFile_;
    void spillHistory();
    bool loadHistory(State &state,std::string &error) const;
    void collectSnapshots();
    void index();
    bool compactFollow(bool reset,const std::string &bytes,const std::string &hash,
                       const std::string &encoding,uint64_t bom,Progress &progress,std::string &error);
    struct FollowState;
    std::shared_ptr<FollowState> follow_;
    bool lock(const std::string &directory,std::string &error);
    std::string path_, directory_, snapshot_, edits_, manifest_, encoding_, baseline_, snapshotHash_;
    uint64_t size_ = 0, editSize_ = 0, bom_ = 0;
    uint64_t revision_ = 0;
    // Unlike revision_ (cache invalidation), these identities survive undo,
    // redo and storage rotation. Zero means no saved state exists in history.
    uint64_t historyState_ = 1, savedState_ = 1, nextState_ = 1;
    std::string originVersion_,changeSource_,snapshotChangeSource_;
    std::string historySourceVersion_;
    Match change_;
    std::shared_ptr<const DiskDocument> overlayBase_;
    std::shared_ptr<const std::string> overlayBytes_;
    Match overlayRange_;
    bool sharedEdits_ = false;
    bool binary_ = false, modified_ = false, keep_ = false, sourceMissing_ = false, originalCharset_ = false;
    intptr_t lock_ = -1;
    std::vector<Piece> pieces_;
    std::vector<uint64_t> ends_;
    std::vector<Block> blocks_;
    std::vector<State> undo_, redo_;
    size_t historyMemoryBudget_ = 8*1024*1024;
    unsigned undoDepth_ = 0;
    bool groupRemembered_ = false;
    std::vector<std::string> snapshots_;
    TextEncoding::Detection detection_;
    mutable std::vector<LinePoint> lines_;
    mutable bool linesReady_ = false;
    mutable bool linesAppend_ = false;
    mutable LinePoint lineEnd_;
    mutable uint64_t lineStride_ = 1024*1024;
    mutable uint64_t lineCount_ = 1;
    mutable int firstLineEnding_ = -1;
    mutable std::map<uint64_t,uint64_t> lineStarts_;
    void cacheLineStart(const Location &at) const {
        if (at.column != 1) return;
        if (lineStarts_.size() >= 512 && !lineStarts_.count(at.line)) lineStarts_.erase(lineStarts_.begin());
        lineStarts_[at.line] = at.byte;
    }
};

// Fast opening decision: size metadata + bounded binary prefix probe only.
bool needsDiskDocument(const std::string &path,uint64_t ordinaryLimit = DiskDocument::NormalLimit);
bool encodeDiskFragment(const std::string &text,const std::string &encoding,
                        std::string &bytes,std::string &error);
