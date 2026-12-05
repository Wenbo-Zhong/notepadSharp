#include "DiskComparison.h"
#include "DiffLines.h"
#include "picosha2.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <limits>

namespace {
struct Record { uint64_t begin,end; std::array<unsigned char,32> hash; };
bool records(const DiskDocument &doc,std::vector<Record> &out,DiskDocument::Progress &progress,std::string &error,const ResourceLimits &limits) {
    picosha2::hash256_one_by_one hash;
    uint64_t start = doc.contentStart(),last = start; bool cr = false,limit = false;
    auto finish = [&] {
        if (out.size() >= static_cast<size_t>(limits.diffLines)) { limit = true; return false; }
        hash.finish(); Record r{start,last,{}};
        hash.get_hash_bytes(r.hash.begin(),r.hash.end()); out.push_back(r);
        hash.init(); start = last; return true;
    };
    const bool ok = TextEncoding::scan([&](uint64_t p,size_t n,std::string &b,std::string &e) { return doc.read(p,n,b,e); },
        doc.size(),start,doc.encoding(),[&](uint32_t cp,uint64_t,uint64_t end) {
            if (cr && cp != '\n' && !finish()) return false;
            // Fixed-endian scalar keys compare decoded content independently of the file encoding.
            const std::array<unsigned char,4> scalar{{static_cast<unsigned char>(cp),
                static_cast<unsigned char>(cp>>8),static_cast<unsigned char>(cp>>16),static_cast<unsigned char>(cp>>24)}};
            hash.process(scalar.begin(),scalar.end()); last = end;
            cr = cp == '\r'; progress.bytes = end;
            return cp != '\n' || finish();
        },[&] { return progress.cancel.load(); },error);
    if (!ok) return false;
    if (!limit && last > start) finish();
    if (limit) { error = "流式文本比较超过行数资源限额。"; return false; }
    return true;
}
void utf8(uint32_t cp,std::string &text) {
    if (cp < 0x80) text += static_cast<char>(cp);
    else if (cp < 0x800) {
        text += static_cast<char>(0xc0|(cp>>6)); text += static_cast<char>(0x80|(cp&63));
    } else if (cp < 0x10000) {
        text += static_cast<char>(0xe0|(cp>>12)); text += static_cast<char>(0x80|((cp>>6)&63)); text += static_cast<char>(0x80|(cp&63));
    } else {
        text += static_cast<char>(0xf0|(cp>>18)); text += static_cast<char>(0x80|((cp>>12)&63));
        text += static_cast<char>(0x80|((cp>>6)&63)); text += static_cast<char>(0x80|(cp&63));
    }
}
bool copy(const DiskDocument &doc,uint64_t begin,uint64_t end,const FileByteSink &sink,
          DiskDocument::Progress &progress,std::string &error) {
    while (begin < end) {
        if (progress.cancel) { error = "已取消合并。"; return false; }
        std::string bytes;
        if (!doc.read(begin,static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,end-begin)),bytes,error) ||
            !sink(bytes.data(),bytes.size())) return false;
        begin += bytes.size(); progress.bytes += bytes.size();
    }
    return true;
}
}
std::unique_ptr<DiskComparison> DiskComparison::open(const std::string &left,const std::string &right,
    const std::string &cacheRoot,DiskDocument::Progress &progress,std::string &error,const ResourceLimits &limits) {
    auto result = std::make_unique<DiskComparison>(); result->targets_ = {left,right};
    if (!validateResourceLimits(limits)) { error = "比较资源限额无效。"; return {}; }
    result->limits_ = limits;
    for (size_t side = 0;side < 2;++side) {
        std::error_code ec; const auto status = std::filesystem::symlink_status(std::filesystem::u8path(result->targets_[side]),ec);
        if (ec && ec != std::errc::no_such_file_or_directory) { error = ec.message(); return {}; }
if (status.type() != std::filesystem::file_type::not_found) {
            result->documents_[side] = DiskDocument::open(result->targets_[side],cacheRoot,progress,error);
        } else {
            result->documents_[side] = DiskDocument::create(result->targets_[side],cacheRoot,progress,error);
        }
        if (!result->documents_[side]) return {};
    }
    if (!result->compare(progress,error)) return {};
    return result;
}
bool DiskComparison::compare(DiskDocument::Progress &progress,std::string &error) {
    valid_ = false; hunks_.clear(); error.clear();
    std::array<std::vector<Record>,2> keys;
    std::array<std::vector<DiffLine>,2> lines;
    for (size_t side = 0;side < 2;++side) {
        const auto &doc = *documents_[side];
        if (doc.binary() && doc.encoding().compare(0,6,"UTF-16") != 0 && doc.encoding().compare(0,6,"UTF-32") != 0) {
            error = "检测为二进制文件，请使用十六进制编辑或目录内容同步。"; return false;
        }
        if (doc.size() > std::numeric_limits<size_t>::max()) { error = "比较字节偏移超过平台大小。"; return false; }
        if (!records(doc,keys[side],progress,error,limits_)) return false;
        lines[side].reserve(keys[side].size());
        for (const auto &r : keys[side]) lines[side].push_back({static_cast<size_t>(r.begin),static_cast<size_t>(r.end),
            std::string_view(reinterpret_cast<const char *>(r.hash.data()),r.hash.size())});
    }
    valid_ = compareLines(lines[0],lines[1],static_cast<size_t>(documents_[0]->size()),
        static_cast<size_t>(documents_[1]->size()),hunks_,error,[&] { return progress.cancel.load(); },limits_);
    return valid_;
}
std::unique_ptr<DiskComparison> DiskComparison::openSnapshot(const DiskDocument &source,const std::string &right,
    const std::string &cacheRoot,DiskDocument::Progress &progress,std::string &error,const ResourceLimits &limits) {
    auto result = std::make_unique<DiskComparison>();
    if (!validateResourceLimits(limits)) { error = "比较资源限额无效。"; return {}; }
    result->limits_ = limits;
    result->targets_ = {"当前文档",right};
    result->documents_[0] = source.snapshot(error);
    result->documents_[1] = DiskDocument::open(right,cacheRoot,progress,error);
    if (!result->documents_[0] || !result->documents_[1] || !result->compare(progress,error)) return {};
    return result;
}
std::unique_ptr<DiskComparison> DiskComparison::openBuffer(const std::string &text,const std::string &right,
    const std::string &cacheRoot,DiskDocument::Progress &progress,std::string &error,const ResourceLimits &limits) {
    if (text.size() > DiskDocument::NormalLimit) { error = "当前文档快照超过 16 MiB。"; return {}; }
    std::error_code ec;
    const auto root = cacheRoot.empty() ? std::filesystem::temp_directory_path(ec)/"notepadsharp-pages" : std::filesystem::u8path(cacheRoot);
    if (ec) { error = ec.message(); return {}; }
    const auto virtualTarget = (root/("buffer-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).u8string();
    auto result = std::make_unique<DiskComparison>(); result->targets_ = {virtualTarget,right};
    if (!validateResourceLimits(limits)) { error = "比较资源限额无效。"; return {}; }
    result->limits_ = limits;
    result->documents_[0] = DiskDocument::create(virtualTarget,cacheRoot,progress,error);
    if (!result->documents_[0] || !result->documents_[0]->rewrite([&](const FileByteSink &sink,std::string &) {
        for (size_t p = 0;p < text.size();p += DiskDocument::PageBytes)
            if (!sink(text.data()+p,std::min(DiskDocument::PageBytes,text.size()-p))) return false;
        return true;
    },progress,error)) return {};
    result->documents_[0]->acknowledge();
    result->documents_[1] = DiskDocument::open(right,cacheRoot,progress,error);
    if (!result->documents_[1] || !result->compare(progress,error)) return {};
    return result;
}
bool DiskComparison::merge(const std::vector<size_t> &selected,bool leftToRight,DiskDocument::Progress &progress,std::string &error) {
    error.clear();
    if (!valid_ || selected.empty()) { error = "请从有效比较中选择差异块。"; return false; }
    auto order = selected; std::sort(order.begin(),order.end()); order.erase(std::unique(order.begin(),order.end()),order.end());
    if (order.back() >= hunks_.size()) { error = "差异块选择已失效。"; return false; }
    auto &source = *documents_[leftToRight ? 0 : 1],&target = *documents_[leftToRight ? 1 : 0];
    const bool ok = target.rewrite([&](const FileByteSink &sink,std::string &failure) {
        uint64_t copied = 0;
        for (const auto i : order) {
            const auto &h = hunks_[i];
            const uint64_t a = leftToRight ? h.leftStart : h.rightStart,b = leftToRight ? h.leftEnd : h.rightEnd;
            const uint64_t c = leftToRight ? h.rightStart : h.leftStart,d = leftToRight ? h.rightEnd : h.leftEnd;
            if (!copy(target,copied,c,sink,progress,failure)) return false;
            if (TextEncoding::codecName(source.encoding()) == TextEncoding::codecName(target.encoding())) {
                if (!copy(source,a,b,sink,progress,failure)) return false;
            } else {
                std::string block; bool emitted = true;
                auto flush = [&] {
                    std::string bytes;
                    if (!encodeDiskFragment(block,target.encoding(),bytes,failure) || !sink(bytes.data(),bytes.size())) return false;
                    block.clear(); return true;
                };
                if (!TextEncoding::scan([&](uint64_t p,size_t n,std::string &bytes,std::string &e) { return source.read(p,n,bytes,e); },
                    b,a,source.encoding(),[&](uint32_t cp,uint64_t,uint64_t end) {
                        utf8(cp,block); progress.bytes = end;
                        if (block.size() >= 32768) emitted = flush();
                        return emitted;
                    },[&] { return progress.cancel.load(); },failure) || !emitted || !flush()) return false;
            }
            copied = d;
        }
        return copy(target,copied,target.size(),sink,progress,failure);
    },progress,error);
    if (ok) valid_ = false;
    return ok;
}
bool DiskComparison::save(size_t side,DiskDocument::Progress &progress,std::string &error) {
    return side < 2 && documents_[side]->save(targets_[side],progress,error);
}
bool DiskComparison::saveAs(size_t side,const std::string &target,DiskDocument::Progress &progress,std::string &error) {
    if (side >= 2) { error = "比较侧无效。"; return false; }
    if (!documents_[side]->save(target,progress,error)) return false;
    targets_[side] = target; return true;
}
bool DiskComparison::history(size_t side,bool redo,std::string &error) {
    if (side >= 2) { error = "比较侧无效。"; return false; }
    const bool ok = redo ? documents_[side]->redo(error) : documents_[side]->undo(error);
    if (ok) valid_ = false;
    return ok;
}
bool DiskComparison::reinterpret(size_t side,const std::string &encoding,DiskDocument::Progress &progress,std::string &error) {
    if (side >= 2) { error = "比较侧无效。"; return false; }
    const bool ok = documents_[side]->reinterpretEncoding(encoding,progress,error);
    if (ok) valid_ = false;
    return ok;
}
