#include "DiskDocument.h"
#include "TextEncoding.h"
#include "EncodedPositions.h"
#include "picosha2.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif
namespace fs = std::filesystem;
namespace {
constexpr size_t MaxPieces = 32768, MaxManifest = 4*1024*1024;
constexpr uint64_t MaxEdits = 1024ull*1024*1024;
bool regular(const fs::path &path) {
    std::error_code ec;
    return fs::is_regular_file(fs::symlink_status(path,ec)) && !ec;
}
bool digest(const std::string &path,std::string &hash,DiskDocument::Progress *progress = nullptr) {
    if (!regular(fs::u8path(path))) return false;
    std::ifstream in(fs::u8path(path),std::ios::binary);
    if (!in) return false;
    picosha2::hash256_one_by_one hasher;
    std::array<char,65536> buffer{};
    while (in) {
        if (progress && progress->cancel) return false;
        in.read(buffer.data(),buffer.size());
        const auto count = static_cast<size_t>(in.gcount());
        hasher.process(buffer.begin(),buffer.begin()+count);
        if (progress) progress->bytes += count;
    }
    if (in.bad()) return false;
    hasher.finish(); hash = picosha2::get_hash_hex_string(hasher); return true;
}
bool readRange(const std::string &path,uint64_t position,size_t count,std::string &bytes) {
    std::ifstream in(fs::u8path(path),std::ios::binary);
    if (!in || position > static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max())) return false;
    in.seekg(static_cast<std::streamoff>(position));
    bytes.resize(count);
    in.read(bytes.data(),static_cast<std::streamsize>(count));
    return static_cast<size_t>(in.gcount()) == count && !in.bad();
}
bool continuation(unsigned char c) { return (c & 0xc0) == 0x80; }
uint16_t unit(const std::string &s,size_t i,bool big) {
    const auto a = static_cast<unsigned char>(s[i]), b = static_cast<unsigned char>(s[i+1]);
    return big ? static_cast<uint16_t>((a<<8)|b) : static_cast<uint16_t>(a|(b<<8));
}
}

bool needsDiskDocument(const std::string &path,uint64_t ordinaryLimit) {
    std::error_code ec;
    const auto size = fs::file_size(fs::u8path(path),ec);
    if (!ec && size > std::min(ordinaryLimit,DiskDocument::NormalLimit)) return true;
    std::ifstream in(fs::u8path(path),std::ios::binary);
    std::array<char,4096> prefix{};
    in.read(prefix.data(),prefix.size());
    const auto n = static_cast<size_t>(in.gcount());
    if (n >= 2 && ((static_cast<unsigned char>(prefix[0]) == 0xff && static_cast<unsigned char>(prefix[1]) == 0xfe) ||
                  (static_cast<unsigned char>(prefix[0]) == 0xfe && static_cast<unsigned char>(prefix[1]) == 0xff))) return false;
    return std::find(prefix.begin(),prefix.begin()+n,'\0') != prefix.begin()+n;
}

bool encodeDiskFragment(const std::string &text,const std::string &encoding,std::string &bytes,std::string &error) {
    if (!TextEncoding::encodeEditorText(text,encoding,bytes,error)) return false;
    if (encoding == "UTF-8 BOM") bytes.erase(0,3);
    if (encoding == "UTF-16 LE" || encoding == "UTF-16 BE") bytes.erase(0,2);
    if (encoding == "UTF-32 LE" || encoding == "UTF-32 BE") bytes.erase(0,4);
    return true;
}

std::unique_ptr<DiskDocument> DiskDocument::create(const std::string &target,const std::string &cacheRoot,
                                                Progress &progress,std::string &error) {
    std::error_code ec;
    const auto absolute = fs::absolute(fs::u8path(target),ec).lexically_normal();
    if (ec) { error = ec.message(); return {}; }
    if (fs::symlink_status(absolute,ec).type() != fs::file_type::not_found ||
        (ec && ec != std::errc::no_such_file_or_directory)) {
        error = "新文件目标已存在或不可访问。"; return {};
    }
    const auto root = cacheRoot.empty() ? fs::temp_directory_path(ec)/"notepadsharp-pages" : fs::u8path(cacheRoot);
    fs::create_directories(root,ec);
    if (ec) { error = ec.message(); return {}; }
    const auto scratch = (root/("empty-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).u8string();
    if (!createFileExclusive(scratch,{},error)) return {};
    auto doc = open(scratch,root.u8string(),progress,error);
    fs::remove(fs::u8path(scratch),ec);
    if (doc) { doc->path_ = absolute.u8string(); doc->sourceMissing_ = true; }
    return doc;
}

std::unique_ptr<DiskDocument> DiskDocument::open(const std::string &path,const std::string &cacheRoot,
                                               Progress &progress,std::string &error) {
    error.clear();
    if (!regular(fs::u8path(path))) { error = "分页打开只接受普通文件，不跟随符号链接。"; return {}; }
    auto doc = std::unique_ptr<DiskDocument>(new DiskDocument);
    std::error_code ec;
    doc->path_ = fs::absolute(fs::u8path(path),ec).lexically_normal().u8string();
    if (ec) { error = ec.message(); return {}; }
    const auto root = cacheRoot.empty() ? fs::temp_directory_path(ec)/"notepadsharp-pages" : fs::u8path(cacheRoot);
    fs::create_directories(root,ec);
    if (ec) { error = "无法创建磁盘交换目录："+ec.message(); return {}; }
    static std::atomic<unsigned long> serial{0};
    const auto name = "doc-"+std::to_string(std::chrono::high_resolution_clock::now().time_since_epoch().count())+"-"+std::to_string(++serial);
    const auto directory = root/name;
    if (!fs::create_directory(directory,ec) || ec) { error = "无法创建独立交换目录。"; return {}; }
    doc->directory_ = directory.u8string();
    fs::permissions(directory,fs::perms::owner_all,fs::perm_options::replace,ec);
    if (ec) { error = "无法设置交换目录权限。"; return {}; }
    doc->snapshot_ = (directory/"snapshot").u8string();
    doc->snapshots_.push_back(doc->snapshot_);
    doc->edits_ = (directory/"edits").u8string();
    doc->manifest_ = (directory/"recovery.nspaged").u8string();
    if (!doc->lock(doc->directory_,error)) return {};
    picosha2::hash256_one_by_one hasher;
    std::string prefix, pending;
    bool validUtf8 = true, nul = false;
    auto writer = [&](const FileByteSink &sink,std::string &failure) {
        std::ifstream in(fs::u8path(doc->path_),std::ios::binary);
        if (!in) { failure = "无法读取源文件。"; return false; }
        std::array<char,65536> buffer{};
        while (in) {
            if (progress.cancel) { failure = "已取消打开。"; return false; }
            in.read(buffer.data(),buffer.size());
            const auto n = static_cast<size_t>(in.gcount());
            if (!n) break;
            if (prefix.empty()) prefix.assign(buffer.data(),std::min<size_t>(n,4));
            hasher.process(buffer.begin(),buffer.begin()+n);
            nul = nul || std::find(buffer.begin(),buffer.begin()+n,'\0') != buffer.begin()+n;
            if (validUtf8) {
                pending.append(buffer.data(),n);
                std::string decoded,ignored; size_t consumed = 0;
                validUtf8 = TextEncoding::decodeAvailable(pending,"UTF-8",decoded,consumed,ignored);
                if (validUtf8) pending.erase(0,consumed);
            }
            if (doc->size_ > static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max())-n) {
                failure = "文件超过平台可寻址大小。"; return false;
            }
            doc->size_ += n; progress.bytes += n;
            if (!sink(buffer.data(),n)) return false;
        }
        if (in.bad()) { failure = "读取源文件失败。"; return false; }
        hasher.finish(); doc->baseline_ = picosha2::get_hash_hex_string(hasher);
        return true;
    };
    if (!writeStreamAtomic(doc->snapshot_,writer,{},error)) return {};
    std::string verification;
    if (!digest(doc->path_,verification,&progress) || verification != doc->baseline_) {
        error = progress.cancel ? "已取消打开。" : "复制期间源文件已变化，请重新打开。"; return {};
    }
    doc->snapshotHash_ = doc->baseline_;
    doc->encoding_ = validUtf8 && pending.empty() ? "UTF-8" : "Latin-1";
    if (prefix.size() >= 3 && prefix.compare(0,3,"\xef\xbb\xbf") == 0) { doc->encoding_ = "UTF-8 BOM"; doc->bom_ = 3; }
    if (prefix.size() >= 2 && prefix.compare(0,2,"\xff\xfe") == 0) { doc->encoding_ = "UTF-16 LE"; doc->bom_ = 2; nul = false; }
    if (prefix.size() >= 2 && prefix.compare(0,2,"\xfe\xff") == 0) { doc->encoding_ = "UTF-16 BE"; doc->bom_ = 2; nul = false; }
    if (prefix.size() >= 4 && prefix.compare(0,4,"\xff\xfe\0\0",4) == 0) { doc->encoding_ = "UTF-32 LE"; doc->bom_ = 4; nul = false; }
    if (prefix.size() >= 4 && prefix.compare(0,4,"\0\0\xfe\xff",4) == 0) { doc->encoding_ = "UTF-32 BE"; doc->bom_ = 4; nul = false; }
    doc->binary_ = nul;
    if (!createFileExclusive(doc->edits_,{},error)) return {};
    if (doc->size_) doc->pieces_.push_back({false,0,doc->size_});
    doc->index();
    // The bounded detector chooses candidates; stream validation checks the entire snapshot.
    std::string sample;
    if (!readRange(doc->snapshot_,0,static_cast<size_t>(std::min<uint64_t>(doc->size_,256*1024)),sample)) {
        error = "无法读取编码检测样本。"; return {};
    }
    doc->detection_ = TextEncoding::detect(sample);
    if (doc->bom_ || (validUtf8 && pending.empty() && !nul)) {
        doc->detection_ = {}; doc->detection_.encoding = doc->encoding_;
    }
    if (!doc->bom_ && !(validUtf8 && pending.empty() && !nul)) {
        std::vector<std::string> candidates;
        if (doc->detection_.confidence >= 50) candidates.push_back(doc->detection_.encoding);
        for (const auto &c : doc->detection_.candidates) if (c.confidence >= 50 && c.encoding != doc->detection_.encoding) candidates.push_back(c.encoding);
        candidates.push_back("Latin-1");
        for (const auto &codec : candidates) {
            doc->encoding_ = codec; doc->linesReady_ = false;
            if (doc->buildLineIndex(progress,error)) break;
            if (progress.cancel) return {};
        }
        doc->detection_.encoding = doc->encoding_;
        if (doc->encoding_.compare(0,6,"UTF-16") == 0 || doc->encoding_.compare(0,6,"UTF-32") == 0) doc->binary_ = false;
        doc->originalCharset_ = TextEncoding::codecName(doc->encoding_).compare(0,4,"UTF-") != 0;
    }
    if (!doc->persist(doc->pieces_,doc->size_,false,error)) return {};
    error.clear();
    return doc;
}

std::unique_ptr<DiskDocument> DiskDocument::importArchive(const std::string &cacheRoot,
    const std::string &path,const std::string &encoding,const std::string &baseline,
    bool sourceMissing,bool modified,bool binary,uint64_t size,uint64_t bom,const FileStreamWriter &writer,
    Progress &progress,std::string &error,bool originalCharset) {
    if ((path.empty() && (!sourceMissing || !modified)) || path.size() > 32768 || path.find('\0') != std::string::npos ||
        baseline.size() != 64 || baseline.find_first_not_of("0123456789abcdef") != std::string::npos ||
        !TextEncoding::supported(encoding) || bom > 4 || bom > size) {
        error = "会话源文件信息无效。"; return {};
    }
    std::error_code ec;
    const auto root = cacheRoot.empty() ? fs::temp_directory_path(ec)/"notepadsharp-pages" : fs::u8path(cacheRoot);
    static std::atomic<uint64_t> serial{0};
    const auto detached = root/("import-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+
        "-"+std::to_string(++serial));
    auto doc = create(detached.u8string(),root.u8string(),progress,error);
    if (!doc) return {};
    // Never read or create the original path while importing a portable archive.
    doc->changeHistoryEnabled_ = false;
    if (!doc->rewrite(writer,progress,error,encoding)) { doc->discard(); return {}; }
    doc->changeHistoryEnabled_ = true;
    if (doc->size_ != size || progress.cancel) {
        error = "会话内容长度不一致或已取消。"; doc->discard(); return {};
    }
    doc->path_ = path; doc->baseline_ = baseline; doc->sourceMissing_ = sourceMissing;
    doc->binary_ = binary; doc->bom_ = bom; doc->modified_ = modified; doc->originalCharset_ = originalCharset;
    doc->savedState_ = modified ? 0 : doc->historyState_;
    doc->undo_.clear(); doc->redo_.clear(); doc->keep_ = false;
    if (!doc->persist(doc->pieces_,doc->size_,modified,error)) return {};
    return doc;
}

DiskDocument::~DiskDocument() {
    searchText_.reset();
    undo_.clear(); redo_.clear();
    std::error_code ec;
    if (!directory_.empty() && !keep_) {
        // Only our known files: malformed recovery must never delete unrelated directory contents.
        for (const auto &file : {manifest_,snapshot_,edits_,changeHistoryFile_}) fs::remove(fs::u8path(file),ec);
        for (const auto &file : snapshots_) fs::remove(fs::u8path(file),ec);
        fs::remove(fs::u8path(directory_)/"regex-utf16",ec);
    }
    if (lock_ != -1) {
#ifdef _WIN32
        CloseHandle(reinterpret_cast<HANDLE>(lock_));
#else
        ::close(static_cast<int>(lock_));
#endif
    }
    if (!directory_.empty() && !keep_) {
        fs::remove(fs::u8path(directory_)/"active.lock",ec);
        fs::remove(fs::u8path(directory_),ec);
    }
}
bool DiskDocument::lock(const std::string &directory,std::string &error) {
    const auto path = fs::u8path(directory)/"active.lock";
#ifdef _WIN32
    HANDLE file = CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if (file == INVALID_HANDLE_VALUE) { error = "交换文件正在被另一窗口或实例使用。"; return false; }
    lock_ = reinterpret_cast<intptr_t>(file);
#else
    const int file = ::open(path.c_str(),O_CREAT|O_RDWR|O_NOFOLLOW,0600);
    if (file < 0 || ::flock(file,LOCK_EX|LOCK_NB) != 0) {
        if (file >= 0) ::close(file);
        error = "交换文件正在被另一窗口或实例使用。"; return false;
    }
    lock_ = file;
#endif
    return true;
}
void DiskDocument::discard() { keep_ = false; modified_ = false; }
bool DiskDocument::markUnsynchronized(std::string &error) {
    // The editor bytes now need saving even if undo returns to their original
    // content. No undo identity can represent the changed disk version.
    savedState_ = 0; modified_ = keep_ = true;
    return persist(pieces_,size_,true,error);
}
void DiskDocument::index() {
    ++revision_;
    historyPositions_.reset();
    searchText_.reset();
    linesReady_ = false;
    linesAppend_ = false;
    lineStarts_.clear();
    ends_.clear(); ends_.reserve(pieces_.size());
    uint64_t total = 0;
    for (const auto &p : pieces_) { total += p.length; ends_.push_back(total); }
}

bool DiskDocument::read(uint64_t begin,size_t count,std::string &bytes,std::string &error) const {
    error.clear(); bytes.clear();
    if (begin > size_ || count > PageBytes+16 || count > size_-begin) { error = "分页读取范围无效。"; return false; }
    if (overlayBase_) {
        while (count) {
            const auto end = overlayRange_.begin+overlayBytes_->size();
            const auto boundary = begin < overlayRange_.begin ? overlayRange_.begin : begin < end ? end : size_;
            const auto n = static_cast<size_t>(std::min<uint64_t>(count,boundary-begin));
            std::string part;
            if (begin >= overlayRange_.begin && begin < end)
                part.assign(*overlayBytes_,static_cast<size_t>(begin-overlayRange_.begin),n);
            else if (!overlayBase_->read(begin < overlayRange_.begin ? begin : begin-end+overlayRange_.end,n,part,error))
                return false;
            bytes += part; begin += n; count -= n;
        }
        return true;
    }
    bytes.reserve(count);
    auto i = static_cast<size_t>(std::upper_bound(ends_.begin(),ends_.end(),begin)-ends_.begin());
    uint64_t cursor = i ? ends_[i-1] : 0;
    for (;i < pieces_.size();++i) {
        const auto &piece = pieces_[i];
        if (begin < cursor+piece.length && count) {
            const auto relative = begin > cursor ? begin-cursor : 0;
            const auto n = static_cast<size_t>(std::min<uint64_t>(count,piece.length-relative));
            std::string part;
            if (!readRange(piece.edit ? edits_ : snapshot_,piece.offset+relative,n,part)) {
                error = "磁盘交换数据读取失败。"; bytes.clear(); return false;
            }
            bytes += part; count -= n; begin += n;
        }
        cursor += piece.length;
        if (!count) break;
    }
    if (count) { error = "交换数据不完整。"; return false; }
    return true;
}

bool DiskDocument::textPage(uint64_t position,Page &page,std::string &error) const {
    page = {};
    if (position > size_) { error = "位置超出文档。"; return false; }
    const bool utf8 = encoding_.compare(0,5,"UTF-8") == 0;
    const bool utf16 = encoding_.compare(0,6,"UTF-16") == 0;
    const bool utf32 = encoding_.compare(0,6,"UTF-32") == 0;
    uint64_t begin = std::max(position,std::min(bom_,size_));
    if (utf16) begin -= (begin-bom_)%2;
    if (utf32) begin -= (begin-bom_)%4;
    if (utf8 && begin > bom_ && begin < size_) {
        const auto probeBegin = begin > 3 ? std::max(bom_,begin-3) : bom_;
        std::string probe;
        if (!read(probeBegin,static_cast<size_t>(std::min<uint64_t>(size_-probeBegin,8)),probe,error)) return false;
        size_t i = static_cast<size_t>(begin-probeBegin);
        while (i && continuation(static_cast<unsigned char>(probe[i]))) --i;
        const auto lead = static_cast<unsigned char>(probe[i]);
        const size_t width = lead >= 0xc2 && lead <= 0xdf ? 2 : lead >= 0xe0 && lead <= 0xef ? 3 :
            lead >= 0xf0 && lead <= 0xf4 ? 4 : 1;
        std::string scalar,ignored; size_t consumed = 0;
        if (i+width <= probe.size() && probeBegin+i+width > begin &&
            TextEncoding::decodeAvailable(probe.substr(i,width),"UTF-8",scalar,consumed,ignored) && consumed == width)
            begin = probeBegin+i;
    }
    if (utf16 && begin > bom_ && begin < size_) {
        std::string probe;
        if (!read(begin,static_cast<size_t>(std::min<uint64_t>(2,size_-begin)),probe,error)) return false;
        if (probe.size() == 2 && unit(probe,0,encoding_.compare(0,9,"UTF-16 BE") == 0) >= 0xdc00 &&
            unit(probe,0,encoding_.compare(0,9,"UTF-16 BE") == 0) <= 0xdfff) begin -= 2;
    }
    if (!utf8 && !utf16 && !utf32 && encoding_ != "Latin-1") {
        Progress progress; Location at;
        if (!location(begin,at,progress,error)) return false;
        begin = at.byte;
    }
    page.begin = begin;
    if (!read(begin,static_cast<size_t>(std::min<uint64_t>(PageBytes,size_-begin)),page.bytes,error)) return false;
    size_t consumed = 0;
    // Incremental decoder preserves U+FEFF occurring after the leading BOM.
    const auto codec = encoding_ == "UTF-8 BOM" ? "UTF-8" : encoding_;
    if (utf8) {
        // Scintilla accepts arbitrary bytes in its UTF-8 document. Preserve them
        // after binary paste while keeping complete valid scalars on one page.
        if (!TextEncoding::scan([this](uint64_t p,size_t n,std::string &b,std::string &e) { return read(p,n,b,e); },
            size_,begin,codec,[&](uint32_t,uint64_t,uint64_t end) {
                if (end > begin+page.bytes.size()) return false;
                consumed = static_cast<size_t>(end-begin);
                return consumed < page.bytes.size();
            },{},error,true)) return false;
        page.text.assign(page.bytes.data(),consumed);
    } else if (!TextEncoding::decodeAvailable(page.bytes,codec,page.text,consumed,error)) return false;
    if (!consumed && !page.bytes.empty()) { error = "当前页包含不完整或无效的编码，请使用十六进制模式。"; return false; }
    if (begin+page.bytes.size() == size_ && consumed != page.bytes.size()) {
        error = "文件末尾字符不完整，请使用十六进制模式。"; return false;
    }
    // Keep CRLF together even when the raw page limit falls between its two scalars.
    if (begin+consumed < size_ && !page.text.empty() && page.text.back() == '\r') {
        std::string cr;
        if (!encodeDiskFragment("\r",encoding_,cr,error)) return false;
        consumed -= cr.size(); page.text.pop_back();
    }
    page.bytes.resize(consumed); page.end = begin+consumed;
    return true;
}

bool DiskDocument::persist(const std::vector<Piece> &pieces,uint64_t size,bool modified,std::string &error) const {
    std::ostringstream out;
    out << "NSPAGED 6\n" << std::quoted(path_) << '\n' << std::quoted(encoding_) << '\n'
        << baseline_ << '\n' << snapshotHash_ << '\n' << size << ' ' << bom_ << ' ' << binary_ << ' ' << modified << '\n'
        << pieces.size() << '\n' << std::quoted(fs::u8path(edits_).filename().u8string()) << '\n';
    for (const auto &p : pieces) out << p.edit << ' ' << p.offset << ' ' << p.length << '\n';
    out << blocks_.size() << '\n';
    for (const auto &b : blocks_) out << b.offset << ' ' << b.length << ' ' << b.hash << '\n';
    // Recovery needs the current snapshot only. Live undo snapshots are owned
    // separately and must not grow the publication manifest with history depth.
    out << std::quoted(fs::u8path(snapshot_).filename().u8string()) << "\n1\n"
        << std::quoted(fs::u8path(snapshot_).filename().u8string()) << '\n';
    out << sourceMissing_ << '\n';
    std::string historyFile,historyHash;
    if (changeHistory_) {
        historyFile = (fs::u8path(directory_)/("changes-"+
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).u8string();
        picosha2::hash256_one_by_one hash;
        if (!writeStreamAtomic(historyFile,[&](const FileByteSink &sink,std::string &) {
            return changeHistory_->write([&](const char *bytes,size_t n) { hash.process(bytes,bytes+n); return sink(bytes,n); });
        },{},error)) return false;
        hash.finish(); historyHash = picosha2::get_hash_hex_string(hash);
    }
    out << changeHistoryEnabled_ << ' ' << std::quoted(fs::u8path(historyFile).filename().u8string()) << ' ' <<
        std::quoted(historyHash) << '\n';
    out << originalCharset_ << '\n';
    const auto data = out.str();
    if (data.size() > MaxManifest) {
        if (!historyFile.empty()) { std::error_code ec; fs::remove(fs::u8path(historyFile),ec); }
        error = "交换恢复索引超过上限。"; return false;
    }
    if (!writeFileAtomic(manifest_,data,error)) {
        if (!historyFile.empty()) { std::error_code ec; fs::remove(fs::u8path(historyFile),ec); }
        return false;
    }
    if (!changeHistoryFile_.empty()) { std::error_code ec; fs::remove(fs::u8path(changeHistoryFile_),ec); }
    changeHistoryFile_ = std::move(historyFile);
    return true;
}

void DiskDocument::remember(std::vector<State> &stack,size_t changePosition) {
    if (&stack == &undo_ && undoDepth_) {
        if (groupRemembered_) return;
        groupRemembered_ = true;
    }
    stack.push_back({pieces_,size_,snapshot_,snapshotHash_,encoding_,bom_,binary_,{},
        changePosition == SIZE_MAX ? (changeHistory_ ? changeHistory_->position() : 0) : changePosition,historyState_,originalCharset_});
    spillHistory();
}
bool DiskDocument::replace(uint64_t begin,uint64_t count,const std::string &bytes,std::string &error,bool exactEdit,
                           Progress *progress,const std::vector<DiskChangeHistory::Edit> *changes) {
    error.clear();
    if (progress && progress->cancel) { error = "已取消编辑。"; return false; }
    if (following()) { error = "日志跟随期间文档只读。"; return false; }
    if (sharedEdits_) { error = "不可变搜索快照不能追加编辑，请使用全文重写。"; return false; }
    if (begin > size_ || count > size_-begin ||
        size_-count > static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max())-bytes.size()) {
        error = "编辑范围无效或超过平台文件大小。"; return false;
    }
    if (!count && bytes.empty()) return true;
    // Large inserts use the existing streamed, atomic rewrite path rather than
    // overflowing the bounded append index or its recovery validation budget.
    if (bytes.size() > MaxEdits/2) {
        Progress local;
        auto &task = progress ? *progress : local;
        auto copy = [&](uint64_t first,uint64_t end,const FileByteSink &sink,std::string &failure) {
            std::string buffer;
            while (first < end) {
                if (task.cancel) { failure = "已取消编辑。"; return false; }
                const auto n = static_cast<size_t>(std::min<uint64_t>(PageBytes,end-first));
                if (!read(first,n,buffer,failure) || !sink(buffer.data(),buffer.size())) return false;
                first += n;
            }
            return true;
        };
        const auto before = version();
        if (!rewrite([&](const FileByteSink &sink,std::string &failure) {
            return copy(0,begin,sink,failure) && sink(bytes.data(),bytes.size()) &&
                copy(begin+count,size_,sink,failure);
        },task,error,{},changes)) return false;
        snapshotChangeSource_ = before;
        changeSource_ = exactEdit ? before : std::string(); change_ = {begin,begin+count};
        return true;
    }
    if (editSize_ >= 64ull*1024*1024 || pieces_.size() >= 4096 || blocks_.size() >= 1024) {
        Progress localProgress;
        if (!compactStorage(progress ? *progress : localProgress,error)) return false;
    }
    std::vector<Piece> next;
    auto append = [&](Piece p) {
        if (!p.length) return;
        if (!next.empty() && next.back().edit == p.edit && next.back().offset+next.back().length == p.offset) next.back().length += p.length;
        else next.push_back(p);
    };
    uint64_t cursor = 0;
    bool inserted = false;
    for (const auto &p : pieces_) {
        const auto end = cursor+p.length;
        if (cursor < begin) append({p.edit,p.offset,std::min(p.length,begin-cursor)});
        if (!inserted && end >= begin) { append({true,editSize_,bytes.size()}); inserted = true; }
        if (end > begin+count) {
            const auto skip = begin+count > cursor ? begin+count-cursor : 0;
            append({p.edit,p.offset+skip,p.length-skip});
        }
        cursor = end;
    }
    if (!inserted) append({true,editSize_,bytes.size()});
    if (next.size() > MaxPieces || blocks_.size() >= MaxPieces) { error = "编辑碎片或增量块超过 32768，上次内容保持不变。"; return false; }
    // Flush private append-only bytes before atomically publishing their index.
    for (size_t offset = 0;offset < bytes.size();) {
        if (progress && progress->cancel) { error = "已取消编辑，追加数据未发布。"; return false; }
        const auto n = std::min(PageBytes*4,bytes.size()-offset);
        const auto block = bytes.substr(offset,n);
        if (!appendFileDurable(edits_,editSize_,block,error)) return false;
        blocks_.push_back({editSize_,n,picosha2::hash256_hex_string(block)});
        editSize_ += n; offset += n;
    }
    const auto length = size_-count+bytes.size();
    if (progress && progress->cancel) { error = "已取消编辑，追加数据未发布。"; return false; }
    const auto historyPosition = changeHistory_ ? changeHistory_->position() : 0;
    const auto historyCheckpoint = changeHistory_ ? changeHistory_->checkpoint() : 0;
    if (changes) {
        if (!prepareChanges(*changes,length,error)) return false;
    } else {
        Progress local;
        if (!prepareChange(begin,count,bytes,progress ? *progress : local,error)) return false;
    }
    if (!persist(next,length,true,error)) { rollbackChange(historyCheckpoint); return false; }
    snapshotChangeSource_ = version();
    changeSource_ = exactEdit ? version() : std::string(); change_ = {begin,begin+count};
    remember(undo_,historyPosition); redo_.clear(); pieces_ = std::move(next); size_ = length;
    index(); historyState_ = ++nextState_; modified_ = true; keep_ = true;
    collectSnapshots();
    return true;
}
bool DiskDocument::undo(std::string &error) {
    error.clear();
    if (following()) { error = "请先停止日志跟随。"; return false; }
    if (undo_.empty()) return true;
    auto state = undo_.back();
    if (!loadHistory(state,error)) return false;
    const auto oldSnapshot = snapshot_, oldHash = snapshotHash_;
    const auto nextSnapshot = state.snapshot, nextHash = state.hash;
    const auto oldEncoding = encoding_,nextEncoding = state.encoding;
    const auto oldBom = bom_,nextBom = state.bom;
    const bool oldBinary = binary_,nextBinary = state.binary,oldCharset = originalCharset_;
    snapshot_ = nextSnapshot; snapshotHash_ = nextHash;
    encoding_ = nextEncoding; bom_ = nextBom; binary_ = nextBinary;
    originalCharset_ = state.originalCharset;
    const auto historyPosition = changeHistory_ ? changeHistory_->position() : 0;
    const auto historyCheckpoint = changeHistory_ ? changeHistory_->checkpoint() : 0;
    if (changeHistory_) changeHistory_->move(state.changePosition);
    const bool modified = sourceMissing_ || state.identity != savedState_;
    const bool persisted = persist(state.pieces,state.size,modified,error);
    snapshot_ = oldSnapshot; snapshotHash_ = oldHash;
    encoding_ = oldEncoding; bom_ = oldBom; binary_ = oldBinary;
    originalCharset_ = oldCharset;
    if (!persisted) { rollbackChange(historyCheckpoint); return false; }
    remember(redo_,historyPosition); pieces_ = std::move(state.pieces); size_ = state.size; undo_.pop_back();
    snapshot_ = nextSnapshot; snapshotHash_ = nextHash;
    encoding_ = nextEncoding; bom_ = nextBom; binary_ = nextBinary;
    originalCharset_ = state.originalCharset;
    detection_ = {}; detection_.encoding = encoding_;
    index(); changeSource_.clear(); snapshotChangeSource_.clear();
    historyState_ = state.identity; modified_ = keep_ = modified; return true;
}
bool DiskDocument::redo(std::string &error) {
    error.clear();
    if (following()) { error = "请先停止日志跟随。"; return false; }
    if (redo_.empty()) return true;
    auto state = redo_.back();
    if (!loadHistory(state,error)) return false;
    const auto oldSnapshot = snapshot_, oldHash = snapshotHash_;
    const auto nextSnapshot = state.snapshot, nextHash = state.hash;
    const auto oldEncoding = encoding_,nextEncoding = state.encoding;
    const auto oldBom = bom_,nextBom = state.bom;
    const bool oldBinary = binary_,nextBinary = state.binary,oldCharset = originalCharset_;
    snapshot_ = nextSnapshot; snapshotHash_ = nextHash;
    encoding_ = nextEncoding; bom_ = nextBom; binary_ = nextBinary;
    originalCharset_ = state.originalCharset;
    const auto historyPosition = changeHistory_ ? changeHistory_->position() : 0;
    const auto historyCheckpoint = changeHistory_ ? changeHistory_->checkpoint() : 0;
    if (changeHistory_) changeHistory_->move(state.changePosition);
    const bool modified = sourceMissing_ || state.identity != savedState_;
    const bool persisted = persist(state.pieces,state.size,modified,error);
    snapshot_ = oldSnapshot; snapshotHash_ = oldHash;
    encoding_ = oldEncoding; bom_ = oldBom; binary_ = oldBinary;
    originalCharset_ = oldCharset;
    if (!persisted) { rollbackChange(historyCheckpoint); return false; }
    remember(undo_,historyPosition); pieces_ = std::move(state.pieces); size_ = state.size; redo_.pop_back();
    snapshot_ = nextSnapshot; snapshotHash_ = nextHash;
    encoding_ = nextEncoding; bom_ = nextBom; binary_ = nextBinary;
    originalCharset_ = state.originalCharset;
    detection_ = {}; detection_.encoding = encoding_;
    index(); changeSource_.clear(); snapshotChangeSource_.clear();
    historyState_ = state.identity; modified_ = keep_ = modified; return true;
}

bool DiskDocument::stream(const FileByteSink &sink,Progress &progress,std::string &error) const {
    if (overlayBase_) {
        for (uint64_t p = 0;p < size_;) {
            if (progress.cancel) { error = "已取消快照输出。"; return false; }
            std::string bytes;
            const auto n = static_cast<size_t>(std::min<uint64_t>(PageBytes,size_-p));
            if (!read(p,n,bytes,error) || !sink(bytes.data(),bytes.size())) return false;
            p += n; progress.bytes += n;
        }
        return true;
    }
    std::ifstream base(fs::u8path(snapshot_),std::ios::binary), edits(fs::u8path(edits_),std::ios::binary);
    if (!base || !edits) { error = "磁盘交换文件缺失。"; return false; }
    std::array<char,65536> buffer{};
    for (const auto &p : pieces_) {
        auto &in = p.edit ? edits : base;
        in.clear(); in.seekg(static_cast<std::streamoff>(p.offset));
        uint64_t remaining = p.length;
        while (remaining) {
            if (progress.cancel) { error = "已取消，原文件保持不变。"; return false; }
            const auto n = static_cast<size_t>(std::min<uint64_t>(remaining,buffer.size()));
            in.read(buffer.data(),n);
            if (static_cast<size_t>(in.gcount()) != n || !sink(buffer.data(),n)) { error = "交换读取或输出写入失败。"; return false; }
            remaining -= n; progress.bytes += n;
        }
    }
    return true;
}
bool DiskDocument::sourceDigest(const std::string &path,std::string &hash,Progress &progress) {
    return digest(path,hash,&progress);
}
bool DiskDocument::save(const std::string &target,Progress &progress,std::string &error,bool backup,
    const std::string &backupTarget) {
    if (target.empty()) { error = "请先为未保存文档选择保存路径。"; return false; }
    if (following()) { error = "请先停止日志跟随再保存。"; return false; }
    std::error_code ec;
    const auto absolute = fs::absolute(fs::u8path(target),ec).lexically_normal().u8string();
    if (ec) { error = "目标路径无效。"; return false; }
    const bool same = absolute == path_ || fs::equivalent(fs::u8path(absolute),fs::u8path(path_),ec);
    std::function<bool()> validator;
    if (same && !sourceMissing_) validator = [&] { std::string hash; return digest(absolute,hash,&progress) && hash == baseline_; };
    if (same && !sourceMissing_ && backup && modified_) {
        const auto backupPath = backupTarget.empty() ? absolute+".bak" : backupTarget;
        fs::create_directories(fs::u8path(backupPath).parent_path(),ec);
        if (ec) { error = "无法创建备份目录："+ec.message(); return false; }
        std::function<bool()> backupValidator;
        const auto status = fs::symlink_status(fs::u8path(backupPath),ec);
        if (ec && ec != std::errc::no_such_file_or_directory) { error = "无法检查保存前备份。"; return false; }
        if (fs::exists(status)) {
            std::string expected;
            if (!digest(backupPath,expected,&progress)) { error = "备份目标不是可读的普通文件。"; return false; }
            backupValidator = [&,expected] { std::string hash; return digest(backupPath,hash,&progress) && hash == expected; };
        }
        auto backupWriter = [&](const FileByteSink &sink,std::string &failure) {
            if (!validator()) { failure = "源文件已变化，未保存。"; return false; }
            std::ifstream in(fs::u8path(absolute),std::ios::binary);
            std::array<char,65536> buffer{};
            while (in) {
                if (progress.cancel) { failure = "已取消保存前备份。"; return false; }
                in.read(buffer.data(),buffer.size()); const auto n = static_cast<size_t>(in.gcount());
                if (!sink(buffer.data(),n)) return false;
                progress.bytes += n;
            }
            if (in.bad() || !in.eof() || !validator()) { failure = "备份读取失败或源文件已变化。"; return false; }
            return true;
        };
        if (!writeStreamAtomic(backupPath,backupWriter,backupValidator,error)) return false;
    }
    picosha2::hash256_one_by_one hasher;
    auto writer = [&](const FileByteSink &sink,std::string &failure) {
        return stream([&](const char *data,size_t n) { hasher.process(data,data+n); return sink(data,n); },progress,failure);
    };
    if (!writeStreamAtomic(absolute,writer,validator,error)) return false;
    hasher.finish();
    path_ = absolute; baseline_ = picosha2::get_hash_hex_string(hasher); sourceMissing_ = false;
    // Saved bytes stay in the immutable extents; future saves use the new disk baseline.
    savedState_ = historyState_; modified_ = false; keep_ = false;
    if (changeHistory_) changeHistory_->save();
    fs::remove(fs::u8path(manifest_),ec);
    return true;
}
void DiskDocument::acknowledge() {
    savedState_ = historyState_; modified_ = keep_ = false;
    std::error_code ec; fs::remove(fs::u8path(manifest_),ec);
}
bool DiskDocument::find(const std::string &needle,uint64_t start,uint64_t &position,
                        Progress &progress,std::string &error) const {
    error.clear(); position = std::numeric_limits<uint64_t>::max();
    if (needle.empty() || needle.size() > PageBytes || start > size_) { error = "查找需 1–65536 字节，起点不能超出文件。"; return false; }
    std::vector<size_t> prefix(needle.size());
    for (size_t i = 1,j = 0;i < needle.size();++i) {
        while (j && needle[i] != needle[j]) j = prefix[j-1];
        if (needle[i] == needle[j]) ++j;
        prefix[i] = j;
    }
    size_t matched = 0;
    for (uint64_t cursor = start;cursor < size_;) {
        if (progress.cancel) { error = "已取消查找。"; return false; }
        std::string bytes;
        if (!read(cursor,static_cast<size_t>(std::min<uint64_t>(PageBytes,size_-cursor)),bytes,error)) return false;
        for (size_t i = 0;i < bytes.size();++i) {
            while (matched && bytes[i] != needle[matched]) matched = prefix[matched-1];
            if (bytes[i] == needle[matched]) ++matched;
            if (matched == needle.size()) { position = cursor+i+1-matched; return true; }
        }
        cursor += bytes.size(); progress.bytes += bytes.size();
    }
    return true;
}

std::vector<std::string> DiskDocument::recoveryFiles(const std::string &cacheRoot) {
    std::vector<std::string> files;
    std::error_code ec;
    for (fs::directory_iterator it(fs::u8path(cacheRoot),ec),end;!ec && it != end;it.increment(ec)) {
        if (!fs::is_directory(it->symlink_status(ec)) || ec) continue;
        const auto path = it->path()/"recovery.nspaged";
        if (regular(path)) files.push_back(path.u8string());
    }
    return files;
}
std::unique_ptr<DiskDocument> DiskDocument::recover(const std::string &manifest,std::string &error,Progress *progress) {
    error.clear();
    std::error_code ec;
    const auto size = fs::file_size(fs::u8path(manifest),ec);
    if (ec || size > MaxManifest || !regular(fs::u8path(manifest))) { error = "交换恢复索引不可读或超过上限。"; return {}; }
    auto doc = std::unique_ptr<DiskDocument>(new DiskDocument);
    const auto directory = fs::u8path(manifest).parent_path();
    if (fs::u8path(manifest).filename() != "recovery.nspaged" ||
        !fs::is_directory(fs::symlink_status(directory,ec)) || ec ||
        !doc->lock(directory.u8string(),error)) { if (error.empty()) error = "恢复目录无效。"; return {}; }
    std::ifstream in(fs::u8path(manifest),std::ios::binary);
    std::string magic; int version = 0; size_t count = 0;
    if (!(in >> magic >> version >> std::quoted(doc->path_) >> std::quoted(doc->encoding_) >> doc->baseline_ >> doc->snapshotHash_
          >> doc->size_ >> doc->bom_ >> doc->binary_ >> doc->modified_ >> count) ||
        magic != "NSPAGED" || (version < 1 || version > 6) || count > MaxPieces || doc->baseline_.size() != 64 || doc->snapshotHash_.size() != 64 ||
        !TextEncoding::supported(doc->encoding_) || doc->bom_ > 4 || doc->size_ > static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max())) {
        error = "交换恢复索引损坏。"; return {};
    }
    doc->manifest_ = manifest;
    doc->snapshot_ = (directory/"snapshot").u8string(); doc->edits_ = (directory/"edits").u8string();
    if (version >= 4) {
        std::string name;
        if (!(in >> std::quoted(name)) || (name != "edits" && (name.compare(0,6,"edits-") != 0 ||
            name.size() <= 6 || name.size() > 32 || name.find_first_not_of("0123456789",6) != std::string::npos))) {
            error = "恢复增量名称无效。"; return {};
        }
        doc->edits_ = (directory/fs::u8path(name)).u8string();
    }
    // Version 2 records the active snapshot after transactional whole-file rewrites.
    // Parse extents before checking their active snapshot ranges below.
    uint64_t baseSize = 0;
    if (!regular(fs::u8path(doc->edits_))) { error = "恢复交换数据缺失。"; return {}; }
    doc->editSize_ = fs::file_size(fs::u8path(doc->edits_),ec);
    if (ec || doc->editSize_ > MaxEdits) { error = "恢复增量大小无效。"; return {}; }
    uint64_t total = 0;
    for (size_t i = 0;i < count;++i) {
        Piece p;
        if (!(in >> p.edit >> p.offset >> p.length) || !p.length ||
            (p.edit && (p.offset > doc->editSize_ || p.length > doc->editSize_-p.offset)) ||
            total > doc->size_ || p.length > doc->size_-total) {
            error = "恢复交换片段损坏。"; return {};
        }
        total += p.length; doc->pieces_.push_back(p);
    }
    size_t blockCount = 0;
    if (!(in >> blockCount) || blockCount > MaxPieces) { error = "恢复增量索引损坏。"; return {}; }
    uint64_t blockEnd = 0;
    for (size_t i = 0;i < blockCount;++i) {
        if (progress && progress->cancel) { error = "已取消恢复。"; return {}; }
        Block b; std::string bytes;
        if (!(in >> b.offset >> b.length >> b.hash) || b.hash.size() != 64 || !b.length || b.length > PageBytes*4 ||
            b.offset != blockEnd || b.offset > doc->editSize_ || b.length > doc->editSize_-b.offset ||
            !readRange(doc->edits_,b.offset,static_cast<size_t>(b.length),bytes) ||
            picosha2::hash256_hex_string(bytes) != b.hash) { error = "恢复交换增量校验失败。"; return {}; }
        blockEnd += b.length; doc->blocks_.push_back(b);
    }
    for (const auto &p : doc->pieces_) if (p.edit && (p.offset > blockEnd || p.length > blockEnd-p.offset)) {
        error = "恢复片段指向未经校验的增量。"; return {};
    }
    if (version >= 2) {
        std::string active; size_t snapshots = 0;
        if (!(in >> std::quoted(active) >> snapshots) || !snapshots || snapshots > 128) { error = "恢复快照目录损坏。"; return {}; }
        for (size_t i = 0;i < snapshots;++i) {
            std::string name;
            if (!(in >> std::quoted(name)) || (name != "snapshot" && (name.compare(0,8,"rewrite-") != 0 ||
                name.size() > 32 || name.find_first_not_of("0123456789",8) != std::string::npos))) {
                error = "恢复快照名称无效。"; return {};
            }
            const auto file = (directory/fs::u8path(name)).u8string();
            if (std::find(doc->snapshots_.begin(),doc->snapshots_.end(),file) != doc->snapshots_.end()) { error = "恢复快照重复。"; return {}; }
            doc->snapshots_.push_back(file);
        }
        doc->snapshot_ = (directory/fs::u8path(active)).u8string();
        if (std::find(doc->snapshots_.begin(),doc->snapshots_.end(),doc->snapshot_) == doc->snapshots_.end()) { error = "恢复活动快照无效。"; return {}; }
    } else doc->snapshots_.push_back(doc->snapshot_);
    if (version >= 3 && !(in >> doc->sourceMissing_)) { error = "恢复源文件状态损坏。"; return {}; }
    if (version >= 5) {
        std::string name,expectedHash;
        if (!(in >> doc->changeHistoryEnabled_ >> std::quoted(name) >> std::quoted(expectedHash)) ||
            (name.empty() ? !expectedHash.empty() : expectedHash.size() != 64) ||
            (!name.empty() && (name.compare(0,8,"changes-") != 0 || name.size() <= 8 ||
                name.size() > 40 || name.find_first_not_of("0123456789",8) != std::string::npos))) {
            error = "修改轨迹索引损坏。"; return {};
        }
        if (!name.empty()) {
            doc->changeHistoryFile_ = (directory/fs::u8path(name)).u8string();
            if (!regular(fs::u8path(doc->changeHistoryFile_))) { error = "修改轨迹文件缺失。"; return {}; }
            std::string hash;
            if (!digest(doc->changeHistoryFile_,hash,progress) || hash != expectedHash) {
                error = "修改轨迹文件校验失败或已取消。"; return {};
            }
            doc->changeHistory_ = DiskChangeHistory::read(doc->changeHistoryFile_,UINT64_MAX,
                [&] { return progress && progress->cancel; },error);
            if (!doc->changeHistory_) return {};
        }
    }
    if (version >= 6 && !(in >> doc->originalCharset_)) { error = "恢复字符集模式损坏。"; return {}; }
    baseSize = fs::file_size(fs::u8path(doc->snapshot_),ec);
    if (ec || !regular(fs::u8path(doc->snapshot_))) { error = "恢复快照缺失。"; return {}; }
    for (const auto &p : doc->pieces_) if (!p.edit && (p.offset > baseSize || p.length > baseSize-p.offset)) {
        error = "恢复快照片段损坏。"; return {};
    }
    in >> std::ws;
    if (!in.eof() || total != doc->size_) { error = "恢复索引长度不一致。"; return {}; }
    std::string verification;
    if (!digest(doc->snapshot_,verification,progress) || verification != doc->snapshotHash_) { error = "恢复快照校验失败或已取消。"; return {}; }
    doc->directory_ = directory.u8string(); doc->keep_ = doc->modified_; doc->index();
    // Recovery restores content, not undo stacks. A loaded dirty snapshot has
    // no reachable savepoint until a successful save establishes one.
    doc->savedState_ = doc->modified_ ? 0 : doc->historyState_;
    if (doc->changeHistory_) {
        Progress local;
        const auto positions = doc->historyPositions(progress ? *progress : local,error);
        if (!positions || doc->changeHistory_->length() !=
            (doc->changeHistory_->sourceBytes() ? doc->size_ : positions->size())) {
            if (error.empty()) error = "修改轨迹与文档字符长度不一致。";
            return {};
        }
        if (doc->changeHistory_->sourceBytes()) {
            // Recovery has no text undo stack. Migrate the surviving editions,
            // including reverted/deleted markers, before any encoding change.
            auto canonical = std::make_unique<DiskChangeHistory>(positions->size());
            const TextEncoding::ByteReader reader = [docPtr = doc.get()](uint64_t p,size_t n,std::string &b,std::string &e) {
                return docPtr->read(p,n,b,e);
            };
            auto spans = doc->changeHistory_->spans(doc->contentStart(),doc->size_);
            for (auto &span : spans) {
                if (!positions->map(reader,span.begin,true,span.begin,{},error) ||
                    !positions->map(reader,span.end,true,span.end,{},error)) return {};
            }
            try { canonical->seed(spans); }
            catch (const std::exception &e) { error = e.what(); return {}; }
            doc->changeHistory_ = std::move(canonical);
        }
    }
    return doc;
}
