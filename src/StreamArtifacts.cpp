#include "StreamArtifacts.h"
#include "picosha2.h"
#include "md5.h"
#include "sha1.h"
#include "sha3.h"
#include "crc32.h"
#include "Sha512.h"
#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>
#include <random>
#include <stdexcept>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
namespace fs = std::filesystem;
namespace {
constexpr size_t Block = 65536;
class CheckedInput {
    fs::path path_;
#ifdef _WIN32
    HANDLE file_ = INVALID_HANDLE_VALUE;
    BY_HANDLE_FILE_INFORMATION before_{};
    static bool same(const BY_HANDLE_FILE_INFORMATION &a,const BY_HANDLE_FILE_INFORMATION &b) {
        return a.dwVolumeSerialNumber == b.dwVolumeSerialNumber && a.nFileIndexHigh == b.nFileIndexHigh &&
            a.nFileIndexLow == b.nFileIndexLow && a.nFileSizeHigh == b.nFileSizeHigh &&
            a.nFileSizeLow == b.nFileSizeLow && a.ftLastWriteTime.dwHighDateTime == b.ftLastWriteTime.dwHighDateTime &&
            a.ftLastWriteTime.dwLowDateTime == b.ftLastWriteTime.dwLowDateTime;
    }
    static HANDLE open(const fs::path &path) {
        return CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
            nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    }
#else
    int file_ = -1;
    struct stat before_{};
    static bool same(const struct stat &a,const struct stat &b) {
#ifdef __APPLE__
        const auto am = a.st_mtimespec,bm = b.st_mtimespec,ac = a.st_ctimespec,bc = b.st_ctimespec;
#else
        const auto am = a.st_mtim,bm = b.st_mtim,ac = a.st_ctim,bc = b.st_ctim;
#endif
        return a.st_dev == b.st_dev && a.st_ino == b.st_ino && a.st_size == b.st_size &&
            am.tv_sec == bm.tv_sec && am.tv_nsec == bm.tv_nsec && ac.tv_sec == bc.tv_sec && ac.tv_nsec == bc.tv_nsec;
    }
#endif
public:
    uint64_t size = 0;
    explicit CheckedInput(const std::string &path) : path_(fs::u8path(path)) {
#ifdef _WIN32
        file_ = open(path_);
        if (file_ == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(file_,&before_) ||
            GetFileType(file_) != FILE_TYPE_DISK || (before_.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)) {
            if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
            file_ = INVALID_HANDLE_VALUE; throw std::runtime_error("无法打开普通文件。");
        }
        size = (static_cast<uint64_t>(before_.nFileSizeHigh)<<32)|before_.nFileSizeLow;
#else
        file_ = ::open(path_.c_str(),O_RDONLY|O_NONBLOCK|O_CLOEXEC);
        if (file_ < 0 || fstat(file_,&before_) != 0 || !S_ISREG(before_.st_mode) || before_.st_size < 0) {
            if (file_ >= 0) close(file_);
            file_ = -1; throw std::runtime_error("无法打开普通文件。");
        }
        size = static_cast<uint64_t>(before_.st_size);
#endif
    }
    ~CheckedInput() {
#ifdef _WIN32
        if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
#else
        if (file_ >= 0) close(file_);
#endif
    }
    bool unchanged() const {
#ifdef _WIN32
        BY_HANDLE_FILE_INFORMATION current{},named{};
        const auto other = open(path_);
        const bool ok = other != INVALID_HANDLE_VALUE && GetFileInformationByHandle(file_,&current) &&
            GetFileInformationByHandle(other,&named) && same(before_,current) && same(before_,named);
        if (other != INVALID_HANDLE_VALUE) CloseHandle(other);
        return ok;
#else
        struct stat current{},named{};
        return fstat(file_,&current) == 0 && stat(path_.c_str(),&named) == 0 &&
            same(before_,current) && same(before_,named);
#endif
    }
    bool read(uint64_t offset,size_t count,std::string &bytes,std::string &error) {
        if (offset > size || count > size-offset || offset > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
            error = "文件读取范围无效。"; return false;
        }
        bytes.resize(count);
        size_t done = 0;
#ifdef _WIN32
        LARGE_INTEGER position{}; position.QuadPart = static_cast<LONGLONG>(offset);
        if (!SetFilePointerEx(file_,position,nullptr,FILE_BEGIN)) { error = "文件定位失败。"; return false; }
#endif
        while (done < count) {
#ifdef _WIN32
            DWORD received = 0;
            const bool ok = ReadFile(file_,bytes.data()+done,static_cast<DWORD>(std::min<size_t>(count-done,Block)),&received,nullptr) != 0;
#else
            const auto received = pread(file_,bytes.data()+done,std::min<size_t>(count-done,Block),static_cast<off_t>(offset+done));
            if (received < 0 && errno == EINTR) continue;
            const bool ok = received > 0;
#endif
            if (!ok || !received) { error = "读取失败，文件可能已被修改。"; return false; }
            done += static_cast<size_t>(received);
        }
        return true;
    }
};
void utf8(uint32_t cp,std::string &out) {
    if (cp < 0x80) out += static_cast<char>(cp);
    else if (cp < 0x800) { out += static_cast<char>(0xc0|(cp>>6)); out += static_cast<char>(0x80|(cp&63)); }
    else if (cp < 0x10000) {
        out += static_cast<char>(0xe0|(cp>>12)); out += static_cast<char>(0x80|((cp>>6)&63)); out += static_cast<char>(0x80|(cp&63));
    } else {
        out += static_cast<char>(0xf0|(cp>>18)); out += static_cast<char>(0x80|((cp>>12)&63));
        out += static_cast<char>(0x80|((cp>>6)&63)); out += static_cast<char>(0x80|(cp&63));
    }
}
}
namespace StreamArtifacts {
const char *hashName(Hash algorithm) {
    switch (algorithm) {
    case Hash::Md5: return "MD5"; case Hash::Sha1: return "SHA-1"; case Hash::Sha256: return "SHA-256";
    case Hash::Sha3: return "SHA3-256"; case Hash::Crc32: return "CRC32";
    case Hash::Sha512: return "SHA-512";
    }
    return "";
}
bool hash(const TextEncoding::ByteReader &read,uint64_t size,Hash algorithm,
          DiskDocument::Progress &progress,std::string &result,std::string &error) {
    error.clear(); progress.bytes = 0;
    try {
        MD5 md5; SHA1 sha1; SHA3 sha3(SHA3::Bits256); CRC32 crc;
        picosha2::hash256_one_by_one sha256;
        Sha512 sha512;
        if (!*hashName(algorithm)) throw std::runtime_error("未知哈希算法。");
        for (uint64_t offset = 0;offset < size;) {
            if (progress.cancel) throw std::runtime_error("已取消哈希计算。");
            const auto count = static_cast<size_t>(std::min<uint64_t>(Block,size-offset));
            std::string bytes;
            if (!read(offset,count,bytes,error)) return false;
            if (bytes.size() != count) throw std::runtime_error("哈希输入读取不完整。");
            switch (algorithm) {
            case Hash::Md5: md5.add(bytes.data(),bytes.size()); break;
            case Hash::Sha1: sha1.add(bytes.data(),bytes.size()); break;
            case Hash::Sha256: sha256.process(bytes.begin(),bytes.end()); break;
            case Hash::Sha3: sha3.add(bytes.data(),bytes.size()); break;
            case Hash::Crc32: crc.add(bytes.data(),bytes.size()); break;
            case Hash::Sha512: sha512.add(bytes.data(),bytes.size()); break;
            }
            offset += count; progress.bytes = offset;
        }
        if (progress.cancel) throw std::runtime_error("已取消哈希计算。");
        std::string value;
        switch (algorithm) {
        case Hash::Md5: value = md5.getHash(); break;
        case Hash::Sha1: value = sha1.getHash(); break;
        case Hash::Sha256: sha256.finish(); value = picosha2::get_hash_hex_string(sha256); break;
        case Hash::Sha3: value = sha3.getHash(); break;
        case Hash::Crc32: value = crc.getHash(); break;
        case Hash::Sha512: value = sha512.hex(); break;
        }
        result = std::move(value); return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}
bool hashFile(const std::string &path,Hash algorithm,DiskDocument::Progress &progress,
              std::string &result,std::string &error) {
    error.clear();
    try {
        CheckedInput source(path);
        std::string value;
        if (!hash([&](uint64_t offset,size_t count,std::string &bytes,std::string &e) {
            return source.read(offset,count,bytes,e);
        },source.size,algorithm,progress,value,error)) return false;
        if (!source.unchanged()) { error = "计算期间文件被修改或替换，请重新计算。"; return false; }
        result = std::move(value); return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}
std::shared_ptr<PrintSnapshot> PrintSnapshot::create(const DiskDocument &document,bool hex,
    DiskDocument::Progress &progress,std::string &error,const std::shared_ptr<const PrintSnapshot> &previous) {
    error.clear(); progress.bytes = 0;
    auto snapshot = std::shared_ptr<PrintSnapshot>(new PrintSnapshot);
    try {
        std::random_device random;
        fs::path directory;
        bool made = false;
        for (int attempt = 0;attempt < 16 && !made;++attempt) {
            directory = fs::temp_directory_path()/("notepadsharp-print-"+std::to_string(random())+"-"+std::to_string(random()));
            std::error_code ec; made = fs::create_directory(directory,ec);
        }
        if (!made) throw std::runtime_error("无法创建打印临时目录。");
        snapshot->directory_ = directory.u8string();
#ifndef _WIN32
        fs::permissions(directory,fs::perms::owner_all,fs::perm_options::replace);
#endif
        snapshot->path_ = (directory/"snapshot.utf8").u8string();
        if (!hex) {
            snapshot->original_ = document.snapshot(error);
            if (!snapshot->original_) return {};
            snapshot->positions_.push_back({document.contentStart(),0});
            DiskDocument::Match change;
            // Periodically materialize the composed text so inherited text/style
            // caches can be released, without limiting edits or undo history.
            if (previous && previous->layerDepth_ < 64 && previous->original_ &&
                previous->original_->encoding() == document.encoding() &&
                document.snapshotChangeFrom(*previous->original_,change,&progress) && change.begin >= document.contentStart()) {
                snapshot->rawBegin_ = change.begin; snapshot->rawOldEnd_ = change.end;
                snapshot->rawNewEnd_ = document.size()-(previous->original_->size()-change.end);
                if (!previous->utf8Position(change.begin,snapshot->begin_,progress,error) ||
                    !previous->utf8Position(change.end,snapshot->oldEnd_,progress,error)) return {};
                uint64_t rawBegin = 0,rawEnd = 0;
                if (!previous->sourcePosition(snapshot->begin_,rawBegin,progress,error) ||
                    !previous->sourcePosition(snapshot->oldEnd_,rawEnd,progress,error)) return {};
                if (rawBegin == change.begin && rawEnd == change.end) {
                    snapshot->previous_ = previous;
                    snapshot->layerDepth_ = previous->layerDepth_+1;
                    snapshot->size_ = snapshot->begin_;
                    snapshot->positions_ = {{change.begin,snapshot->begin_}};
                }
            }
        }
        const bool written = writeStreamAtomic(snapshot->path_,[&](const FileByteSink &sink,std::string &e) {
            std::string buffer; buffer.reserve(Block+80);
            bool failed = false;
            auto flush = [&] {
                if (buffer.empty()) return true;
                if (!sink(buffer.data(),buffer.size())) { failed = true; return false; }
                snapshot->size_ += buffer.size(); buffer.clear(); return true;
            };
            if (hex) {
                const char *digits = "0123456789ABCDEF";
                for (uint64_t offset = 0;offset < document.size();) {
                    if (progress.cancel) { e = "已取消打印快照。"; return false; }
                    std::string bytes;
                    if (!document.read(offset,static_cast<size_t>(std::min<uint64_t>(Block,document.size()-offset)),bytes,e)) return false;
                    for (unsigned char byte : bytes) {
                        if (offset%16 == 0) {
                            for (int shift = 60;shift >= 0;shift -= 4) buffer += digits[(offset>>shift)&15];
                            buffer += "  ";
                        }
                        buffer += digits[byte>>4]; buffer += digits[byte&15]; ++offset;
                        buffer += offset%16 ? ' ' : '\n';
                        if (buffer.size() >= Block && !flush()) return false;
                    }
                    progress.bytes = offset;
                }
            } else if (TextEncoding::codecName(document.encoding()) == "UTF-8") {
                // A Scintilla UTF-8 document may contain arbitrary bytes after
                // binary paste. Its text and source coordinates are identical.
                const auto end = snapshot->previous_ ? snapshot->rawNewEnd_ : document.size();
                for (auto at = snapshot->previous_ ? snapshot->rawBegin_ : document.contentStart();at < end;) {
                    if (progress.cancel) { e = "已取消打印快照。"; return false; }
                    if (!document.read(at,static_cast<size_t>(std::min<uint64_t>(Block,end-at)),buffer,e)) return false;
                    if (buffer.empty()) { e = "打印快照输入提前结束。"; return false; }
                    at += buffer.size(); progress.bytes = at;
                    if (!flush()) return false;
                }
            } else {
                if (!TextEncoding::scan([&](uint64_t pos,size_t count,std::string &bytes,std::string &e) {
                    return document.read(pos,count,bytes,e);
                },snapshot->previous_ ? snapshot->rawNewEnd_ : document.size(),
                snapshot->previous_ ? snapshot->rawBegin_ : document.contentStart(),document.encoding(),[&](uint32_t cp,uint64_t begin,uint64_t end) {
                    const auto offset = snapshot->size_+buffer.size();
                    const auto &last = snapshot->positions_.back();
                    if (begin-last.source >= Block || offset-last.utf8 >= Block)
                        snapshot->positions_.push_back({begin,offset});
                    utf8(cp,buffer); progress.bytes = end;
                    return buffer.size() < Block || flush();
                },[&] { return progress.cancel.load(); },e) || failed) return false;
            }
            if (progress.cancel) { e = "已取消打印快照。"; return false; }
            progress.bytes = document.size();
            return flush();
        },{},error);
        if (!written) return {};
        if (!hex) {
            snapshot->positions_.push_back({snapshot->previous_ ? snapshot->rawNewEnd_ : document.size(),snapshot->size_});
            if (snapshot->previous_) {
                snapshot->newEnd_ = snapshot->size_;
                snapshot->size_ += previous->size_-snapshot->oldEnd_;
            }
        }
        return snapshot;
    } catch (const std::exception &e) { error = e.what(); return {}; }
}
PrintSnapshot::~PrintSnapshot() {
    if (!directory_.empty()) { std::error_code ec; fs::remove_all(fs::u8path(directory_),ec); }
}
bool PrintSnapshot::read(uint64_t begin,size_t count,std::string &text,std::string &error) const {
    error.clear();
    text.clear();
    if (begin > size_ || count > size_-begin) { error = "打印读取范围无效。"; return false; }
    try {
        if (previous_) {
            while (count) {
                const auto boundary = begin < begin_ ? begin_ : begin < newEnd_ ? newEnd_ : size_;
                const auto n = static_cast<size_t>(std::min<uint64_t>(count,boundary-begin));
                std::string part;
                if (begin >= begin_ && begin < newEnd_) {
                    CheckedInput file(path_);
                    if (!file.read(begin-begin_,n,part,error) || !file.unchanged()) return false;
                } else if (!previous_->read(begin < begin_ ? begin : begin-newEnd_+oldEnd_,n,part,error)) return false;
                text += part; begin += n; count -= n;
            }
            return true;
        }
        CheckedInput file(path_);
        if (file.size != size_) { error = "打印快照大小发生变化。"; return false; }
        if (!file.read(begin,count,text,error)) return false;
        if (!file.unchanged()) { error = "打印快照发生变化。"; return false; }
        return true;
    } catch (const std::exception &e) { error = e.what(); return false; }
}
bool PrintSnapshot::window(uint64_t begin,size_t count,std::string &text,std::string &error) const {
    if (begin > size_ || count < 4) { error = "打印读取范围无效。"; return false; }
    const auto length = static_cast<size_t>(std::min<uint64_t>(count,size_-begin));
    if (!read(begin,length,text,error)) return false;
    if (begin+length < size_ && !text.empty()) {
        // Drop a trailing partial scalar; retain a complete one.
        size_t lead = text.size()-1;
        while (lead && text.size()-lead < 4 && (static_cast<unsigned char>(text[lead])&0xc0) == 0x80) --lead;
        const auto first = static_cast<unsigned char>(text[lead]);
        const size_t scalar = first >= 0xc2 && first <= 0xdf ? 2 : first >= 0xe0 && first <= 0xef ? 3 :
            first >= 0xf0 && first <= 0xf4 ? 4 : 1;
        if (lead+scalar > text.size() && begin+lead+scalar <= size_) {
            std::string bytes,decoded,ignored; size_t consumed = 0;
            if (!read(begin+lead,scalar,bytes,error)) return false;
            if (TextEncoding::decodeAvailable(bytes,"UTF-8",decoded,consumed,ignored) && consumed == scalar)
                text.resize(lead);
        }
        if (!text.empty() && text.back() == '\r') text.pop_back();
    }
    return true;
}
bool PrintSnapshot::mapPosition(uint64_t input,bool fromSource,uint64_t &output,
    DiskDocument::Progress &progress,std::string &error) const {
    error.clear();
    if (!original_ || input > (fromSource ? original_->size() : size_)) {
        error = "快照坐标无效或为十六进制快照。"; return false;
    }
    if (progress.cancel) { error = "快照定位已取消。"; return false; }
    if (TextEncoding::codecName(original_->encoding()) == "UTF-8") {
        const auto start = original_->contentStart();
        output = fromSource ? std::max(input,start)-start : input+start;
        return true;
    }
    if (previous_) {
        const auto first = fromSource ? rawBegin_ : begin_,last = fromSource ? rawNewEnd_ : newEnd_;
        if (input < first) return previous_->mapPosition(input,fromSource,output,progress,error);
        if (input >= last) {
            const auto oldLast = fromSource ? rawOldEnd_ : oldEnd_;
            if (!previous_->mapPosition(input-last+oldLast,fromSource,output,progress,error)) return false;
            output = output-(fromSource ? oldEnd_ : rawOldEnd_)+(fromSource ? newEnd_ : rawNewEnd_);
            return true;
        }
    }
    const auto it = std::upper_bound(positions_.begin(),positions_.end(),input,
        [fromSource](uint64_t p,const Checkpoint &point) { return p < (fromSource ? point.source : point.utf8); });
    const auto point = it == positions_.begin() ? positions_.front() : *(it-1);
    uint64_t raw = point.source,position = point.utf8;
    if (input > (fromSource ? raw : position)) {
        if (!TextEncoding::scan([&](uint64_t p,size_t n,std::string &bytes,std::string &failure) {
                return original_->read(p,n,bytes,failure);
            },original_->size(),raw,original_->encoding(),[&](uint32_t cp,uint64_t,uint64_t end) {
                raw = end; position += cp <= 0x7f ? 1 : cp <= 0x7ff ? 2 : cp <= 0xffff ? 3 : 4;
                return input > (fromSource ? raw : position);
            },[&] { return progress.cancel.load(); },error)) return false;
    }
    if (progress.cancel) { error = "快照定位已取消。"; return false; }
    output = fromSource ? position : raw; return true;
}
}
