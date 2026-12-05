#include "SessionArchive.h"
#include "picosha2.h"
#include <array>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace SessionArchive {
namespace {
using Hash = picosha2::hash256_one_by_one;
std::string finish(Hash &hash) { hash.finish(); return picosha2::get_hash_hex_string(hash); }
bool digest(const std::string &path,std::string &hash,DiskDocument::Progress &progress) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(std::filesystem::u8path(path),ec)) || ec) return false;
    std::ifstream in(std::filesystem::u8path(path),std::ios::binary);
    Hash value; std::array<char,65536> block{};
    while (in) {
        if (progress.cancel) return false;
        in.read(block.data(),block.size()); const auto n = static_cast<size_t>(in.gcount());
        value.process(block.data(),block.data()+n); progress.bytes += n;
    }
    if (!in.eof() || in.bad()) return false;
    hash = finish(value); return true;
}
bool line(std::istream &in,std::string &value,size_t limit = 65536) {
    value.clear(); char c;
    while (in.get(c)) {
        if (c == '\n') return true;
        if (value.size() == limit) return false;
        value += c;
    }
    return false;
}
uint64_t archiveLimit(const ResourceLimits &limits) { return uint64_t(limits.sessionArchiveGiB)*1024*1024*1024; }
std::string documentRecord(const PagedSession &state) {
    const auto &doc = *state.archiveSource;
    std::ostringstream record;
    record << std::quoted(doc.path()) << ' ' << std::quoted(doc.encoding()) << ' ' << doc.sourceHash() << ' '
        << doc.sourceMissing() << ' ' << state.modified << ' ' << doc.binary() << ' ' << doc.size() << ' '
        << doc.contentStart() << ' ' << doc.originalCharset();
    return record.str();
}
}
Loaded::~Loaded() { for (auto &doc : documents) if (doc) doc->discard(); }
void Loaded::release() {
    for (auto &doc : documents) { doc->retainRecovery(); doc.reset(); }
    documents.clear();
}
bool write(const std::string &path,const std::string &metadata,const std::vector<PagedSession> &states,
           const ResourceLimits &limits,DiskDocument::Progress &progress,std::string &error) {
    const auto budget = ResourceLimits::mib(limits.sessionMetadataMiB);
    if (metadata.size() > budget || states.size() > (budget-metadata.size())/sizeof(PagedSession)) {
        error = "会话元数据超过资源设置的上限。"; return false;
    }
    uint64_t used = metadata.size()+states.size()*sizeof(PagedSession);
    uint64_t total = metadata.size();
    for (const auto &state : states) {
        if (!state.archiveSource || state.archiveSource->size() > archiveLimit(limits)-std::min(total,archiveLimit(limits))) {
            error = "会话完整内容超过资源设置的上限。"; return false;
        }
        const auto record = documentRecord(state);
        if (record.size() > 65536 || record.size()+66 > budget-used) {
            error = "会话记录超过资源设置的上限。"; return false;
        }
        used += record.size()+66;
        total += state.archiveSource->size();
    }
    std::error_code ec;
    const auto target = std::filesystem::u8path(path);
    if (!target.parent_path().empty()) std::filesystem::create_directories(target.parent_path(),ec);
    if (ec) { error = ec.message(); return false; }
    std::function<bool()> validator;
    const auto status = std::filesystem::symlink_status(target,ec);
    if (ec && ec != std::errc::no_such_file_or_directory) { error = ec.message(); return false; }
    if (std::filesystem::exists(status)) {
        std::string expected;
        if (!digest(path,expected,progress)) { error = "会话目标不可读或已取消。"; return false; }
        validator = [&,expected] { std::string current; return digest(path,current,progress) && current == expected; };
    }
    return writeStreamAtomic(path,[&](const FileByteSink &sink,std::string &failure) {
        Hash whole;
        auto emit = [&](const char *data,size_t n) {
            if (progress.cancel) { failure = "已取消保存会话。"; return false; }
            whole.process(data,data+n); return sink(data,n);
        };
        const auto header = std::string(Magic)+"\n"+std::to_string(metadata.size())+" "+std::to_string(states.size())+"\n";
        if (!emit(header.data(),header.size()) || !emit(metadata.data(),metadata.size())) return false;
        for (const auto &state : states) {
            const auto &doc = *state.archiveSource;
            const auto text = documentRecord(state)+"\n"; if (!emit(text.data(),text.size())) return false;
            Hash payload;
            if (!doc.exportBytes([&](const char *data,size_t n) {
                payload.process(data,data+n); return emit(data,n);
            },progress,failure)) return false;
            const auto hash = finish(payload)+"\n"; if (!emit(hash.data(),hash.size())) return false;
        }
        const auto hash = finish(whole)+"\n";
        return !progress.cancel && sink(hash.data(),hash.size());
    },validator,error);
}
bool read(const std::string &path,const std::string &cacheRoot,Loaded &loaded,
          const ResourceLimits &limits,DiskDocument::Progress &progress,std::string &error) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(std::filesystem::u8path(path),ec);
    const auto budget = ResourceLimits::mib(limits.sessionMetadataMiB);
    if (ec || size > archiveLimit(limits)+budget+256) {
        error = "会话文件不可读或超过资源设置的上限。"; return false;
    }
    std::ifstream in(std::filesystem::u8path(path),std::ios::binary);
    Hash whole;
    auto receive = [&](char *data,size_t n) {
        if (progress.cancel) { error = "已取消读取会话。"; return false; }
        in.read(data,static_cast<std::streamsize>(n));
        if (static_cast<size_t>(in.gcount()) != n || in.bad()) { error = "会话内容不完整。"; return false; }
        whole.process(data,data+n); progress.bytes += n; return true;
    };
    auto record = [&](std::string &value) {
        if (!line(in,value)) { error = "会话记录不完整或超过上限。"; return false; }
        whole.process(value.begin(),value.end()); const char newline = '\n'; whole.process(&newline,&newline+1); return true;
    };
    auto parsed = [](std::istringstream &input) { input >> std::ws; return input.eof(); };
    std::string text;
    if (!record(text) || text != Magic || !record(text)) return false;
    uint64_t metadata = 0; size_t count = 0; std::istringstream header(text);
    if (!(header >> metadata >> count) || !parsed(header) || metadata > budget || metadata > size ||
        count > (budget-metadata)/sizeof(PagedSession)) {
        error = "会话元数据无效或超过资源设置的上限。"; return false;
    }
    uint64_t used = metadata+count*sizeof(PagedSession);
    loaded.metadata.resize(static_cast<size_t>(metadata));
    if (!receive(loaded.metadata.data(),loaded.metadata.size())) return false;
    uint64_t total = metadata;
    for (size_t i = 0;i < count;++i) {
        if (!record(text)) return false;
        if (text.size()+66 > budget-used) { error = "会话记录超过资源设置的上限。"; return false; }
        used += text.size()+66;
        std::string source,encoding,baseline; bool missing = false,modified = false,binary = false,charset = false;
        uint64_t bytes = 0,bom = 0; std::istringstream item(text);
        if (!(item >> std::quoted(source) >> std::quoted(encoding) >> baseline >> missing >> modified >> binary >> bytes >> bom))
            return false;
        item >> std::ws;
        // Archive1 files written before charset persistence have no final flag.
        if ((!item.eof() && !(item >> charset)) || !parsed(item) ||
            bytes > archiveLimit(limits)-std::min(total,archiveLimit(limits)) || bytes > size) return false;
        total += bytes; Hash payload;
        auto doc = DiskDocument::importArchive(cacheRoot,source,encoding,baseline,missing,modified,binary,bytes,bom,
            [&](const FileByteSink &sink,std::string &) {
                std::array<char,65536> buffer{};
                for (uint64_t offset = 0;offset < bytes;) {
                    const auto n = static_cast<size_t>(std::min<uint64_t>(buffer.size(),bytes-offset));
                    if (!receive(buffer.data(),n)) return false;
                    payload.process(buffer.data(),buffer.data()+n);
                    if (!sink(buffer.data(),n)) return false;
                    offset += n;
                }
                return true;
            },progress,error,charset);
        if (!doc) return false;
        loaded.documents.push_back(std::move(doc));
        if (!record(text) || text != finish(payload)) { error = "会话文件内容校验失败。"; return false; }
    }
    if (!line(in,text,64) || text != finish(whole) || in.peek() != std::char_traits<char>::eof() || progress.cancel) {
        error = "会话完整校验失败、存在额外内容或已取消。"; return false;
    }
    return true;
}
}
