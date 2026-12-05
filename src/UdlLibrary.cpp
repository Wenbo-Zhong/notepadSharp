#include "CustomLanguages.h"
#include "AtomicFile.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <map>
#include <sstream>

namespace {
namespace fs = std::filesystem;
bool regular(const fs::path &path,bool &exists,std::string &error) {
    std::error_code ec;
    const auto status = fs::symlink_status(path,ec);
    exists = fs::exists(status);
    if (ec == std::errc::no_such_file_or_directory) return true;
    if (ec || (exists && !fs::is_regular_file(status))) {
        error = path.u8string()+"：不是可读取的普通语言文件。"; return false;
    }
    return true;
}
bool sameLanguages(const std::vector<CustomLanguage> &a,const std::vector<CustomLanguage> &b,const ResourceLimits &limits) {
    std::ostringstream left,right;
    return writeCustomLanguages(left,a,limits) && writeCustomLanguages(right,b,limits) && left.str() == right.str();
}
}

bool loadUdlDirectory(const std::string &directory,std::vector<CustomLanguage> &languages,
                     std::vector<CustomLanguageSource> &sources,std::string &error,const ResourceLimits &limits) {
    error.clear();
    const auto root = fs::u8path(directory);
    std::vector<fs::path> paths{root/"userDefineLang.xml"};
    std::error_code ec;
    const auto folder = root/"userDefineLangs";
    const auto status = fs::symlink_status(folder,ec);
    if (ec && ec != std::errc::no_such_file_or_directory) { error = ec.message(); return false; }
    if (fs::exists(status)) {
        if (!fs::is_directory(status)) { error = "userDefineLangs 不是普通目录。"; return false; }
        for (fs::directory_iterator it(folder,ec),end; !ec && it != end; it.increment(ec)) {
            auto ext = it->path().extension().u8string();
            for (auto &c : ext) if (c >= 'A' && c <= 'Z') c += 'a'-'A';
            if (ext == ".xml") paths.push_back(it->path());
        }
        if (ec) { error = ec.message(); return false; }
        std::sort(paths.begin()+1,paths.end());
    }
    std::vector<CustomLanguageSource> loaded;
    std::vector<CustomLanguage> result;
    uint64_t totalBytes = 0;
    for (const auto &path : paths) {
        bool exists = false;
        if (!regular(path,exists,error)) return false;
        if (!exists) continue;
        CustomLanguageSource source; source.path = path.u8string();
        if (!readFileBounded(source.path,ResourceLimits::mib(limits.udlLibraryMiB),source.bytes,error)) return false;
        totalBytes += source.bytes.size();
        if (totalBytes > ResourceLimits::mib(limits.udlLibraryMiB)) { error = "UDL 目录合计超过语言库资源预算。"; return false; }
        if (!parseUdlXml(source.bytes,source.languages,error,limits)) { error = source.path+"："+error; return false; }
        for (auto &language : source.languages) {
            language.sourceFile = source.path;
            result.push_back(language);
        }
        loaded.push_back(std::move(source));
    }
    // Retain the legacy snapshot for checked migration and deletion of the last XML.
    const auto native = root/"languages.nsu";
    bool exists = false;
    if (!regular(native,exists,error)) return false;
    if (exists) {
        CustomLanguageSource source; source.path = native.u8string(); source.native = true;
        if (!readFileBounded(source.path,ResourceLimits::mib(limits.udlLibraryMiB),source.bytes,error)) return false;
        if (loaded.empty()) {
            std::istringstream in(source.bytes);
            if (!readCustomLanguages(in,result,limits)) { error = "旧自定义语言库损坏。"; return false; }
            in >> std::ws; if (!in.eof()) { error = "旧自定义语言库包含无效尾部。"; return false; }
        }
        loaded.push_back(std::move(source));
    }
    if (!validateCustomLanguages(result,limits)) { error = "UDL 目录含重复语言名称、无效定义或超过资源预算。"; return false; }
    languages = std::move(result); sources = std::move(loaded); return true;
}

bool saveUdlDirectory(const std::string &directory,std::vector<CustomLanguage> &languages,
                     std::vector<CustomLanguageSource> &sources,std::string &error,const ResourceLimits &limits) {
    error.clear();
    if (!validateCustomLanguages(languages,limits)) { error = "自定义语言设置无效。"; return false; }
    std::vector<CustomLanguageSource> current;
    std::vector<CustomLanguage> ignored;
    if (!loadUdlDirectory(directory,ignored,current,error,limits)) return false;
    if (current.size() != sources.size() || !std::equal(current.begin(),current.end(),sources.begin(),
        [](const auto &a,const auto &b) { return a.path == b.path && a.bytes == b.bytes; })) {
        error = "语言目录已在外部修改，请重新载入后再编辑。"; return false;
    }
    const auto root = fs::u8path(directory);
    const auto defaultFile = (root/"userDefineLang.xml").u8string();
    const auto nativeFile = (root/"languages.nsu").u8string();
    std::map<std::string,CustomLanguageSource> next;
    for (const auto &source : sources) if (!source.native) next[source.path] = {source.path,{},{},false};
    auto candidate = languages;
    for (auto &language : candidate) {
        if (language.sourceFile.empty()) language.sourceFile = defaultFile;
        if (language.sourceFile != defaultFile && !next.count(language.sourceFile)) {
            error = "语言来源不属于当前已加载目录。"; return false;
        }
        auto &source = next[language.sourceFile]; source.path = language.sourceFile;
        source.languages.push_back(language);
    }
    struct Change {
        std::string path,before,after,backup;
        bool existed = false,remove = false;
    };
    std::vector<Change> changes;
    std::vector<CustomLanguageSource> saved;
    uint64_t xmlBytes = 0;
    for (auto &[path,source] : next) {
        const auto old = std::find_if(sources.begin(),sources.end(),[&](const auto &s) { return s.path == path; });
        const bool existed = old != sources.end();
        if (source.languages.empty()) {
            if (existed) changes.push_back({path,old->bytes,{},{},true,true});
            continue;
        }
        if (existed && sameLanguages(source.languages,old->languages,limits)) source.bytes = old->bytes;
        else if (!serializeUdlXml(source.languages,source.bytes,error,limits)) return false;
        xmlBytes += source.bytes.size();
        if (xmlBytes > ResourceLimits::mib(limits.udlLibraryMiB)) { error = "UDL 目录合计超过语言库资源预算。"; return false; }
        if (!existed || old->bytes != source.bytes)
            changes.push_back({path,existed ? old->bytes : std::string(),source.bytes,{},existed,false});
        saved.push_back(source);
    }
    std::ostringstream native;
    if (!writeCustomLanguages(native,candidate,limits) || native.str().size() > ResourceLimits::mib(limits.udlLibraryMiB)) {
        error = "语言库超过资源预算。"; return false;
    }
    const auto oldNative = std::find_if(sources.begin(),sources.end(),[](const auto &s) { return s.native; });
    if (oldNative == sources.end() || oldNative->bytes != native.str())
        changes.push_back({nativeFile,oldNative == sources.end() ? std::string() : oldNative->bytes,native.str(),{},oldNative != sources.end(),false});
    saved.push_back({nativeFile,native.str(),{},true});
    // Publish against the loaded snapshots. Roll back earlier files if any publication fails.
    static std::atomic<uint64_t> serial{0};
    size_t applied = 0;
    for (; applied < changes.size(); ++applied) {
        auto &change = changes[applied];
        bool ok;
        if (change.remove) {
            change.backup = change.path+".notepadsharp-udl-"+std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count())+"-"+std::to_string(++serial)+".tmp";
            ok = renameFileChecked(change.path,change.backup,change.before,error);
        } else ok = change.existed ? replaceFileChecked(change.path,change.before,change.after,error) :
            createFileExclusive(change.path,change.after,error);
        if (!ok) break;
    }
    if (applied != changes.size()) {
        while (applied > 0) {
            const auto &change = changes[--applied]; std::string rollback;
            bool ok = true;
            if (change.remove) ok = renameFileChecked(change.backup,change.path,change.before,rollback);
            else if (change.existed) ok = replaceFileChecked(change.path,change.after,change.before,rollback);
            else {
                std::string bytes;
                ok = readFileBounded(change.path,change.after.size(),bytes,rollback) && bytes == change.after;
                std::error_code ec;
                if (ok) ok = fs::remove(fs::u8path(change.path),ec) && !ec;
                if (!ok && rollback.empty()) rollback = "新建文件已变化，保留文件以免丢失外部修改";
            }
            if (!ok) error += "\n恢复 "+change.path+" 失败："+rollback;
        }
        return false;
    }
    for (const auto &change : changes) if (change.remove) {
        std::error_code ec; fs::remove(fs::u8path(change.backup),ec);
        if (ec) error += "\n已保存；临时备份未能删除："+change.backup;
    }
    // Loading order is default XML, then alphabetically sorted directory XML, then legacy mirror.
    std::stable_sort(saved.begin(),saved.end(),[&](const auto &a,const auto &b) {
        if (a.native != b.native) return !a.native;
        if (a.path == defaultFile || b.path == defaultFile) return a.path == defaultFile && b.path != defaultFile;
        return a.path < b.path;
    });
    languages = std::move(candidate); sources = std::move(saved); return true;
}
