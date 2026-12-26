#include "VersionHistory.h"
#include "AtomicFile.h"
#include "TextEncoding.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <limits>
#include <array>
#include <cstring>
namespace fs = std::filesystem;
namespace {
bool validId(const std::string &id) {
    return !id.empty() && id.size() < 100 && id.find_first_not_of("0123456789-") == std::string::npos;
}
int64_t now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}
bool header(std::istream &in, HistoryEntry &entry) {
    std::string magic; std::getline(in,magic);
    entry.raw = magic == "NotepadSharpVersion2";
    if ((magic != "NotepadSharpVersion1" && !entry.raw) ||
        !(in >> entry.timestamp >> entry.recovery >> entry.size >> std::quoted(entry.source)
             >> std::quoted(entry.key) >> std::quoted(entry.encoding)) ||
        entry.timestamp < 0 || entry.size > static_cast<uintmax_t>(std::numeric_limits<std::streamoff>::max())-140000 ||
        entry.source.size() > 32768 ||
        entry.key.empty() || entry.key.size() > 32768 || !TextEncoding::supported(entry.encoding))
        return false;
    return in.get() == '\n';
}
}
VersionHistory::VersionHistory(std::string directory,uint64_t memoryBudget)
    : directory_(std::move(directory)),memoryBudget_(memoryBudget) {}
std::vector<HistoryEntry> VersionHistory::list() const {
    std::vector<HistoryEntry> result;
    if (directory_.empty()) return result;
    std::error_code ec;
    fs::directory_iterator it(fs::u8path(directory_),ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        if (it->path().extension() != ".nsv" || fs::is_symlink(it->symlink_status(ec)) || ec ||
            !it->is_regular_file(ec) || ec) continue;
        const auto size = it->file_size(ec);
        if (ec) continue;
        HistoryEntry entry; entry.id = it->path().stem().u8string();
        if (!validId(entry.id)) continue;
        std::ifstream in(it->path(),std::ios::binary);
        if (!header(in,entry)) continue;
        const auto position = in.tellg();
        if (position < 0 || static_cast<uintmax_t>(position) + entry.size != size) continue;
        result.push_back(std::move(entry));
    }
    std::sort(result.begin(),result.end(),[](const auto &a,const auto &b) {
        return a.timestamp != b.timestamp ? a.timestamp > b.timestamp : a.id > b.id;
    });
    return result;
}
bool VersionHistory::stream(const std::string &id,HistoryEntry &entry,const FileByteSink &sink,std::string &error) const {
    error.clear();
    if (directory_.empty() || !validId(id)) { error = "历史版本标识无效。"; return false; }
    const auto path = fs::u8path(directory_)/(id+".nsv");
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(path,ec)) || ec) { error = "历史版本不存在。"; return false; }
    const auto size = fs::file_size(path,ec);
    if (ec) { error = "无法读取历史版本大小。"; return false; }
    std::ifstream in(path,std::ios::binary); HistoryEntry parsed; parsed.id = id;
    if (!header(in,parsed) || in.tellg() < 0 || static_cast<uintmax_t>(in.tellg())+parsed.size != size) {
        error = "历史版本已损坏。"; return false;
    }
    entry = parsed;
    std::array<char,65536> block{};
    for (uintmax_t remaining = parsed.size;remaining;) {
        const auto n = static_cast<size_t>(std::min<uintmax_t>(remaining,block.size()));
        if (!in.read(block.data(),n) || !sink(block.data(),n)) {
            error = "历史版本读取或输出已停止。"; return false;
        }
        remaining -= n;
    }
    return true;
}
bool VersionHistory::captureStream(const std::string &source,const std::string &key,const std::string &encoding,
    uint64_t size,const FileStreamWriter &writer,bool recovery,const HistoryPolicy &policy,std::string &error) {
    error.clear();
    if (policy.versions < 1 || policy.versions > 100 || policy.days < 1 || policy.days > 3650 ||
        policy.totalMiB < 64 || policy.totalMiB > 4096 || size > static_cast<uint64_t>(policy.totalMiB)*1024*1024 ||
        directory_.empty() || source.size() > 32768 || key.empty() || key.size() > 32768 || !TextEncoding::supported(encoding)) {
        error = "历史版本超过设置中的保留预算或元数据无效。"; return false;
    }
    std::error_code ec; fs::create_directories(fs::u8path(directory_),ec);
    if (ec) { error = ec.message(); return false; }
    static std::atomic<uint64_t> serial{0};
    const auto timestamp = now();
    const auto id = std::to_string(timestamp)+"-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count())+"-"+std::to_string(++serial);
    std::ostringstream headerText;
    headerText << "NotepadSharpVersion2\n" << timestamp << ' ' << recovery << ' ' << size << ' '
        << std::quoted(source) << ' ' << std::quoted(key) << ' ' << std::quoted(encoding) << '\n';
    const auto data = headerText.str();
    const auto target = (fs::u8path(directory_)/(id+".nsv")).u8string();
    if (!writeStreamAtomic(target,[&](const FileByteSink &sink,std::string &failure) {
        if (!sink(data.data(),data.size())) return false;
        uint64_t written = 0;
        if (!writer([&](const char *bytes,size_t n) {
            if (written > size || n > size-written) { failure = "历史版本输出长度无效。"; return false; }
            written += n; return sink(bytes,n);
        },failure)) return false;
        if (written != size) { failure = "历史版本输出不完整。"; return false; }
        return true;
    },{},error)) return false;
    // Compare raw streams in bounded blocks; repeated capture of an unchanged
    // paged document must not evict meaningful older versions.
    for (const auto &entry : list()) if (entry.id != id && entry.key == key) {
        if (!entry.raw || entry.encoding != encoding || entry.size != size || entry.recovery != recovery) break;
        std::ifstream current(fs::u8path(target),std::ios::binary);
        std::ifstream old(fs::u8path(directory_)/(entry.id+".nsv"),std::ios::binary);
        HistoryEntry a,b; bool equal = header(current,a) && header(old,b);
        std::array<char,65536> before{},after{};
        for (uint64_t remaining = size;equal && remaining;) {
            const auto n = static_cast<size_t>(std::min<uint64_t>(remaining,before.size()));
            equal = current.read(after.data(),n) && old.read(before.data(),n) &&
                std::memcmp(before.data(),after.data(),n) == 0;
            remaining -= n;
        }
        if (equal) {
            // Windows denies deletion while this comparison still holds the
            // new snapshot open. Keep the older, identical version.
            current.close();
            fs::remove(fs::u8path(target),ec);
            if (ec) { error = ec.message(); return false; }
        }
        break;
    }
    return prune(policy,error);
}
bool VersionHistory::read(const std::string &id, HistoryEntry &entry, std::string &bytes, std::string &error) const {
    bytes.clear(); error.clear();
    if (directory_.empty() || !validId(id)) { error = "历史版本标识无效。"; return false; }
    const auto path = fs::u8path(directory_) / (id+".nsv");
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(path,ec)) || ec) {
        error = "历史版本不存在或不是普通文件。"; return false;
    }
    const auto size = fs::file_size(path,ec);
    if (ec) { error = "无法读取历史版本大小。"; return false; }
    std::ifstream in(path,std::ios::binary);
    HistoryEntry parsed; parsed.id = id;
    if (!header(in,parsed) || in.tellg() < 0 ||
        static_cast<uintmax_t>(in.tellg()) + parsed.size != size) {
        error = "历史版本已损坏。"; return false;
    }
    if (parsed.size > memoryBudget_) { error = "历史版本超过普通恢复内存预算；可在资源设置中调整。"; return false; }
    std::string value(static_cast<size_t>(parsed.size),'\0');
    in.read(value.data(),static_cast<std::streamsize>(value.size()));
    if (!in || in.peek() != std::char_traits<char>::eof()) { error = "历史版本读取失败。"; return false; }
    entry = std::move(parsed); bytes = std::move(value);
    return true;
}
bool VersionHistory::remove(const std::string &id, std::string &error) {
    error.clear();
    if (directory_.empty() || !validId(id)) { error = "历史版本标识无效。"; return false; }
    const auto path = fs::u8path(directory_) / (id+".nsv");
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(path,ec)) || ec || !fs::remove(path,ec) || ec) {
        error = "无法删除历史版本。"; return false;
    }
    return true;
}
bool VersionHistory::prune(const HistoryPolicy &policy, std::string &error) {
    error.clear();
    if (policy.versions < 1 || policy.versions > 100 || policy.days < 1 || policy.days > 3650 ||
        policy.totalMiB < 64 || policy.totalMiB > 4096) { error = "历史保留设置无效。"; return false; }
    std::map<std::pair<std::string,bool>,int> counts;
    uintmax_t total = 0;
    const auto cutoff = now() - static_cast<int64_t>(policy.days)*86400000;
    for (const auto &entry : list()) {
        const bool expired = entry.timestamp < cutoff || ++counts[{entry.key,entry.recovery}] > policy.versions ||
                             total + entry.size > static_cast<uintmax_t>(policy.totalMiB)*1024*1024;
        if (expired) { if (!remove(entry.id,error)) return false; }
        else total += entry.size;
    }
    return true;
}
bool VersionHistory::capture(const std::string &source, const std::string &key, const std::string &encoding,
                             const std::string &bytes, bool recovery, const HistoryPolicy &policy, std::string &error) {
    error.clear();
    if (policy.versions < 1 || policy.versions > 100 || policy.days < 1 || policy.days > 3650 ||
        policy.totalMiB < 64 || policy.totalMiB > 4096) { error = "历史保留设置无效。"; return false; }
    if (directory_.empty() || bytes.size() > memoryBudget_ ||
        bytes.size() > ResourceLimits::mib(policy.totalMiB) || source.size() > 32768 || key.empty() ||
        key.size() > 32768 || !TextEncoding::supported(encoding)) {
        error = "无法保存历史版本：配置目录、编码无效或超过恢复与历史保留预算。"; return false;
    }
    // Compare the newest version of this document; a repeated checkpoint creates no duplicate.
    for (const auto &entry : list()) if (entry.key == key && entry.recovery == recovery) {
        HistoryEntry parsed; std::string previous, readError;
        if (read(entry.id,parsed,previous,readError) && previous == bytes && entry.encoding == encoding)
            return prune(policy,error);
        break;
    }
    std::error_code ec;
    const auto directory = fs::u8path(directory_);
    fs::create_directories(directory,ec);
    if (ec) { error = "无法创建版本目录："+ec.message(); return false; }
    static std::atomic<unsigned long> serial{0};
    const auto timestamp = now();
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto id = std::to_string(timestamp)+"-"+std::to_string(static_cast<uint64_t>(nonce))+"-"+std::to_string(++serial);
    std::ostringstream out;
    out << "NotepadSharpVersion1\n" << timestamp << ' ' << recovery << ' ' << bytes.size() << ' '
        << std::quoted(source) << ' ' << std::quoted(key) << ' ' << std::quoted(encoding) << '\n';
    out.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    return writeFileAtomic((directory/(id+".nsv")).u8string(),out.str(),error) && prune(policy,error);
}
