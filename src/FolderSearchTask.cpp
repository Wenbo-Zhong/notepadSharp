#include "FolderSearch.h"
#include "SearchOptions.h"
#include "TextEncoding.h"
#include "AtomicFile.h"
#include "picosha2.h"
#include "SearchSnippet.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
namespace fs = std::filesystem;
namespace {
bool glob(const std::string &text, const std::string &pattern) {
    size_t i = 0, j = 0, star = std::string::npos, resume = 0;
    while (i < text.size()) {
        if (j < pattern.size() && (pattern[j] == '?' || pattern[j] == text[i])) { ++i; ++j; }
        else if (j < pattern.size() && pattern[j] == '*') { star = j++; resume = i; }
        else if (star != std::string::npos) { j = star + 1; i = ++resume; }
        else return false;
    }
    while (j < pattern.size() && pattern[j] == '*') ++j;
    return j == pattern.size();
}
std::string snapshotPath(const fs::path &path) {
    std::error_code ec;
    auto result = fs::weakly_canonical(path,ec);
    return (ec ? fs::absolute(path,ec) : result).generic_u8string();
}
std::string fileKey(const fs::path &path,const std::string &absolute) {
#ifdef _WIN32
    const auto handle = CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,0,nullptr);
    if (handle != INVALID_HANDLE_VALUE) {
        BY_HANDLE_FILE_INFORMATION info{};
        const bool available = GetFileInformationByHandle(handle,&info) != 0;
        CloseHandle(handle);
        if (available) return std::to_string(info.dwVolumeSerialNumber)+":"+std::to_string(info.nFileIndexHigh)+":"+std::to_string(info.nFileIndexLow);
    }
#else
    (void)path;
#endif
    return absolute;
}
std::vector<size_t> lineStarts(const std::string &text) {
    std::vector<size_t> lines{0};
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            if (i + 1 < text.size() && text[i+1] == '\n') ++i;
            lines.push_back(i+1);
        } else if (text[i] == '\n') lines.push_back(i+1);
    }
    return lines;
}
void summarize(FolderSearchReport &report, const FolderRequest &request) {
    std::ostringstream text;
    if (request.resultSearch) {
        text << "在搜索结果的源文档中查找："
             << (request.foundLinesOnly ? "只搜索原结果行" : "搜索涉及文档的全部内容");
    } else {
        text << "文件夹：";
        if (request.roots.empty()) text << request.root;
        else for (const auto &root : request.roots) text << "\n  " << root;
    }
    text << "\n搜索：" << request.query.find << "\n";
    if (!request.resultSearch)
        text << "过滤：" << request.include << "；排除：" << request.exclude << "\n";
    for (const auto &hit : report.hits)
        text << hit.path << ":" << hit.line << ":" << hit.column << "  " << hit.snippet << "\n";
    text << "\n检查文件：" << report.files << "；跳过：" << report.skipped
         << "；结果数：" << report.hits.size() << "。\n";
    if (report.cancelled) text << "已取消，结果不完整。\n";
    if (report.limited) text << "达到搜索预算：" << report.limitReason << "；结果不完整。\n";
    if (!report.error.empty()) text << report.error << "\n";
    if (request.replacement)
        text << "可替换文件：" << report.replacements.size()
             << (request.diskOnly ? "；按磁盘原文替换并写入文件，打开文档的未保存内容保留。\n" :
                 "；打开文件在编辑器中替换、保存并支持撤销；关闭文件保留编码后写入。\n");
    report.summary = text.str();
}
bool limit(FolderSearchReport &report,const std::string &reason) {
    report.limited = true; report.limitReason = reason; return false;
}
bool addHit(FolderSearchReport &report,const FolderRequest &request,SearchResult hit,size_t &resultBytes) {
    if (report.hits.size() >= request.maxResults) return limit(report,"结果条数 "+std::to_string(request.maxResults));
    const auto bytes = hit.path.size()+hit.label.size()+hit.snippet.size()+hit.replacement.size()+
        hit.sourceHash.size()+hit.encoding.size()+hit.diskVersion.size()+sizeof(SearchResult);
    if (bytes > request.maxResultBytes || resultBytes > request.maxResultBytes-bytes)
        return limit(report,"结果内存 "+std::to_string(request.maxResultBytes/1024/1024)+" MiB");
    resultBytes += bytes; report.hits.push_back(std::move(hit)); return true;
}
bool resultLineAllowed(const FolderRequest &request,const std::vector<size_t> *lines,size_t line) {
    return !request.resultSearch || !request.foundLinesOnly ||
        (lines && std::binary_search(lines->begin(),lines->end(),line));
}
bool searchSnapshot(const FolderRequest &request,const FolderSnapshot &snapshot,const std::string &relative,
    FolderSearchReport &report,size_t &resultBytes,size_t &editorBytes,uint64_t &outputBytes,const std::atomic<bool> &cancel,
    const std::vector<size_t> *foundLines = nullptr) {
    std::vector<TextMatch> matches;
    std::string error;
    bool limited = false;
    const auto &text = snapshot.text;
    const auto lines = lineStarts(text);
    TextSearchBudget budget; budget.memoryBytes = request.maxSnapshotBytes; budget.limited = &limited;
    budget.timeMs = request.maxTimeMs;
    if (request.resultSearch && request.foundLinesOnly)
        budget.acceptMatch = [&](size_t begin,size_t) {
            const auto line = std::upper_bound(lines.begin(),lines.end(),begin)-lines.begin();
            return resultLineAllowed(request,foundLines,line);
        };
    if (!scanSearchText(request.query,snapshot.text,matches,error,request.maxResults-report.hits.size(),
                        [&] { return cancel.load(); },budget) && !limited) {
        if (!cancel) report.error = snapshot.path+"\n"+error;
        return false;
    }
    FolderReplacement replacement;
    replacement.doc = snapshot.doc; replacement.path = snapshot.path;
    const auto contentHash = std::hash<std::string>{}(text);
    size_t copied = 0;
    for (const auto &match : matches) {
        const auto line = static_cast<size_t>(std::upper_bound(lines.begin(),lines.end(),match.start)-lines.begin()-1);
        size_t column = 1;
        for (size_t i = lines[line];i < match.start;++i)
            if (text[i] == '\t') column += 4-(column-1)%4;
            else if ((static_cast<unsigned char>(text[i])&0xc0) != 0x80) ++column;
        const auto index = report.hits.size();
        SearchResult hit{snapshot.doc,static_cast<intptr_t>(match.start),static_cast<intptr_t>(match.end),
            snapshot.path,contentHash,line+1,column,relative,{},
            request.replacement ? match.replacement : std::string{}};
        searchSnippet(hit,text,lines[line],match.start,match.end);
        if (!addHit(report,request,std::move(hit),resultBytes)) return false;
        replacement.results.push_back(index);
        if (request.replacement && !snapshot.readOnly) {
            const uint64_t growth = match.start-copied+match.replacement.size();
            if (growth > request.maxSnapshotBytes || replacement.after.size() > request.maxSnapshotBytes-growth)
                return limit(report,"打开文档替换内存");
            replacement.after.append(text,copied,match.start-copied);
            replacement.after += match.replacement; copied = match.end;
        }
    }
    if (limited) return limit(report,"结果条数 "+std::to_string(request.maxResults));
    if (request.replacement && !matches.empty()) {
        if (snapshot.readOnly) ++report.skipped;
        else {
            if (text.size()-copied > request.maxSnapshotBytes-replacement.after.size())
                return limit(report,"打开文档替换内存");
            replacement.after.append(text,copied,std::string::npos);
            if (replacement.after != text) {
                if (replacement.after.size() > request.maxSnapshotBytes-editorBytes) return limit(report,"打开文档替换内存总量");
                editorBytes += replacement.after.size();
                if (replacement.after.size() > request.maxPreviewBytes-outputBytes) return limit(report,"替换预览总量");
                replacement.before = text; outputBytes += replacement.after.size();
                for (const auto index : replacement.results) report.hits[index].replaceable = true;
                report.replacements.push_back(std::move(replacement));
            }
        }
    }
    return true;
}
bool searchDisk(const FolderRequest &request,const std::string &path,const std::string &relative,
    FolderSearchReport &report,size_t &resultBytes,uint64_t &outputBytes,const std::atomic<bool> &cancel,
    const FolderSnapshot *snapshot = nullptr,const std::vector<size_t> *foundLines = nullptr) {
    DiskDocument::Progress progress; progress.cancel.external = &cancel;
    std::string error;
    auto preview = std::make_shared<FolderReplacement::Preview>();
    preview->document = snapshot ? snapshot->disk->snapshot(error) :
        DiskDocument::open(path,request.snapshotDirectory,progress,error);
    if (!preview->document) {
        if (!cancel) { report.error = path+"\n"+error; return false; }
        return false;
    }
    auto &document = *preview->document;
    if (!snapshot && !request.encoding.empty() && !document.reinterpretEncoding(request.encoding,progress,error)) {
        report.error = path+"\n"+error; return false;
    }
    if (document.binary() && request.encoding.empty()) { ++report.skipped; return true; }
    struct Edit { DiskDocument::Match range; std::string bytes; };
    std::vector<Edit> edits;
    FolderReplacement replacement; replacement.path = path; replacement.memoryLimit = request.maxSnapshotBytes;
    if (snapshot) replacement.diskVersion = snapshot->diskVersion;
    uint64_t finalSize = document.size();
    uint64_t scannedTo = document.contentStart(),line = 1,column = 1,lineStart = scannedTo;
    bool cr = false;
    const bool scanned = document.scanSearch(request.query,request.replacement,[&](const auto &range,const auto &text) {
        if (!TextEncoding::scan([&](uint64_t p,size_t n,std::string &b,std::string &e) { return document.read(p,n,b,e); },
            range.begin,scannedTo,document.encoding(),[&](uint32_t cp,uint64_t,uint64_t end) {
                if (cp == '\r' || (cp == '\n' && !cr)) { ++line; column = 1; lineStart = end; }
                else if (cp == '\n') lineStart = end;
                else if (cp == '\t') column += 4-(column-1)%4;
                else ++column;
                cr = cp == '\r'; return true;
            },[&] { return cancel.load(); },error)) return false;
        scannedTo = range.begin;
        if (!resultLineAllowed(request,foundLines,static_cast<size_t>(line))) return !cancel;
        SearchResult hit{0,static_cast<intptr_t>(range.begin),static_cast<intptr_t>(range.end),path,0,
            static_cast<size_t>(line),static_cast<size_t>(column),relative,{},text};
        hit.rawOffsets = true; hit.sourceHash = document.sourceHash(); hit.encoding = document.encoding();
        if (snapshot) hit.diskVersion = snapshot->diskVersion;
        if (!searchSnippet(hit,document,lineStart,error)) return false;
        const auto index = report.hits.size();
        if (!addHit(report,request,std::move(hit),resultBytes)) return false;
        replacement.results.push_back(index);
        if (request.replacement && (!snapshot || !snapshot->readOnly)) {
            std::string bytes;
            if (!encodeDiskFragment(text,document.encoding(),bytes,error)) return false;
            bool same = bytes.size() == range.end-range.begin;
            for (size_t offset = 0;same && offset < bytes.size();) {
                std::string original;
                const auto count = std::min<size_t>(65536,bytes.size()-offset);
                if (!document.read(range.begin+offset,count,original,error)) return false;
                same = bytes.compare(offset,count,original) == 0; offset += count;
            }
            if (same) return !cancel;
            finalSize -= range.end-range.begin;
            if (bytes.size() > UINT64_MAX-finalSize) { error = "替换输出大小溢出。"; return false; }
            finalSize += bytes.size();
            if (finalSize > request.maxPreviewBytes-outputBytes) return limit(report,"磁盘替换预览总量");
            edits.push_back({range,std::move(bytes)});
        }
        return !cancel;
    },progress,error,request.maxResultBytes,0,false,request.resultSearch ? request.maxTimeMs : 2000);
    if (!scanned || !error.empty()) { if (!cancel) report.error = path+"\n"+error; return false; }
    if (cancel || report.limited) return false;
    if (snapshot && snapshot->readOnly && !replacement.results.empty() && request.replacement) ++report.skipped;
    if (!edits.empty()) {
        const bool rewritten = document.rewrite([&](const FileByteSink &sink,std::string &failure) {
            uint64_t copied = 0;
            auto copyTo = [&](uint64_t end) {
                while (copied < end) {
                    if (cancel) { failure = "已取消替换预览。"; return false; }
                    std::string bytes;
                    if (!document.read(copied,static_cast<size_t>(std::min<uint64_t>(65536,end-copied)),bytes,failure) ||
                        !sink(bytes.data(),bytes.size())) return false;
                    copied += bytes.size();
                }
                return true;
            };
            for (const auto &edit : edits) {
                if (!copyTo(edit.range.begin) || !sink(edit.bytes.data(),edit.bytes.size())) return false;
                copied = edit.range.end;
            }
            return copyTo(document.size());
        },progress,error);
        if (!rewritten) { if (!cancel) report.error = path+"\n"+error; return false; }
        outputBytes += document.size();
        replacement.spool = std::move(preview);
        for (const auto index : replacement.results) report.hits[index].replaceable = true;
        report.replacements.push_back(std::move(replacement));
    }
    return true;
}
}
bool folderPathMatches(const std::string &path, const std::string &patterns) {
    size_t from = 0;
    while (from <= patterns.size()) {
        auto to = patterns.find(';',from);
        if (to == std::string::npos) to = patterns.size();
        auto pattern = patterns.substr(from,to-from);
        const auto first = pattern.find_first_not_of(" \t");
        if (first != std::string::npos) {
            pattern = pattern.substr(first,pattern.find_last_not_of(" \t")-first+1);
            auto candidate = pattern.find('/') == std::string::npos ? fs::u8path(path).filename().u8string() : path;
            if (glob(candidate,pattern)) return true;
        }
        if (to == patterns.size()) break;
        from = to + 1;
    }
    return false;
}
bool folderContainsPath(const FolderRequest &request,const std::string &path) {
    if (request.resultSearch) {
        for (const auto &source : request.resultSources)
            if (!source.path.empty() && snapshotPath(fs::u8path(source.path)) == snapshotPath(fs::u8path(path))) return true;
        return false;
    }
    const auto target = fs::u8path(snapshotPath(fs::u8path(path)));
    const auto roots = request.roots.empty() ? std::vector<std::string>{request.root} : request.roots;
    for (const auto &root : roots) {
        if (target == fs::u8path(snapshotPath(fs::u8path(root)))) {
            const auto name=target.filename().u8string();
            if ((request.hidden || name.empty() || name.front()!='.') &&
                !folderPathMatches(name,request.exclude) && folderPathMatches(name,request.include)) return true;
            continue;
        }
        auto parent = target.parent_path();
        std::vector<std::string> components{target.filename().u8string()};
        bool under = false;
        while (!parent.empty()) {
            std::error_code ec;
            if (fs::equivalent(parent,fs::u8path(root),ec) && !ec) { under = true; break; }
            if (parent == parent.parent_path()) break;
            components.push_back(parent.filename().u8string()); parent = parent.parent_path();
        }
        if (!under || (!request.recursive && components.size() > 1) || components.size()-1 > request.maxDepth) continue;
        std::string relative; bool excluded = false;
        for (auto i = components.rbegin();i != components.rend();++i) {
            if (!relative.empty()) relative += '/';
            relative += *i;
            const bool directory = i+1 != components.rend();
            if ((!request.hidden && !i->empty() && i->front() == '.') || folderPathMatches(relative,request.exclude) ||
                (directory && folderPathMatches(relative+"/",request.exclude))) { excluded = true; break; }
        }
        if (!excluded && folderPathMatches(relative,request.include)) return true;
    }
    return false;
}
FolderSearchReport searchFolder(const FolderRequest &request, const std::vector<FolderSnapshot> &snapshots,
                               const std::atomic<bool> &cancel,
                               const std::function<void(const std::string &)> &progress) {
    FolderSearchReport report;
    report.preview = request.replacement;
    report.diskOnly = request.diskOnly;
    report.resultSearch = request.resultSearch;
    PreparedSearch validation;
    if (!prepareSearch(request.query,validation,report.error,request.replacement)) {
        summarize(report,request); return report;
    }
    std::error_code ec;
    if (!request.maxResults || !request.maxDepth || request.maxTimeMs < 1 ||
        !request.maxSnapshotBytes || !request.maxResultBytes || !request.maxPreviewBytes) {
        report.error = "搜索预算无效。"; summarize(report,request); return report;
    }
    if (request.resultSearch) {
        size_t resultBytes = 0,editorBytes = 0;
        uint64_t outputBytes = 0;
        std::map<std::pair<std::string,int>,ResultSearchSource> sources;
        for (const auto &source : request.resultSources) {
            const auto path = source.path.empty() ? std::string{} : snapshotPath(fs::u8path(source.path));
            const auto key = std::make_pair(path,path.empty() ? source.doc : 0);
            auto [entry,added] = sources.emplace(key,source);
            if (!added) entry->second.lines.insert(entry->second.lines.end(),source.lines.begin(),source.lines.end());
        }
        for (auto &[key,source] : sources) {
            if (cancel) break;
            const auto &path = key.first;
            std::sort(source.lines.begin(),source.lines.end());
            source.lines.erase(std::unique(source.lines.begin(),source.lines.end()),source.lines.end());
            const FolderSnapshot *snapshot = nullptr;
            if (!request.diskOnly) for (const auto &candidate : snapshots) {
                if ((!path.empty() && snapshotPath(fs::u8path(candidate.path)) == path) ||
                    (path.empty() && source.doc && source.doc == candidate.doc)) { snapshot = &candidate; break; }
            }
            uint64_t inputBytes = 0;
            if (snapshot) inputBytes = snapshot->disk ? snapshot->disk->size() : snapshot->text.size();
            else if (path.empty() || !fs::is_regular_file(fs::u8path(path),ec) || ec) {
                ++report.skipped; continue;
            } else {
                inputBytes = fs::file_size(fs::u8path(path),ec);
                if (ec) { report.error = "无法读取搜索结果的源文件："+source.path; break; }
            }
            if ((request.maxFiles && report.files >= request.maxFiles) ||
                (request.maxFileBytes && inputBytes > request.maxFileBytes) ||
                (request.maxInputBytes && inputBytes > request.maxInputBytes-report.bytes)) {
                limit(report,"结果源文件输入预算"); break;
            }
            ++report.files; report.bytes += inputBytes;
            const auto label = source.label.empty() ? source.path : source.label;
            if (progress) progress("搜索结果源 "+std::to_string(report.files)+"："+label);
            const bool ok = snapshot && !snapshot->disk ?
                searchSnapshot(request,*snapshot,label,report,resultBytes,editorBytes,outputBytes,cancel,&source.lines) :
                searchDisk(request,path,label,report,resultBytes,outputBytes,cancel,snapshot,&source.lines);
            if (!ok || report.limited || !report.error.empty()) break;
        }
        report.cancelled = cancel;
        summarize(report,request); return report;
    }
    auto roots = request.roots.empty() ? std::vector<std::string>{request.root} : request.roots;
    for (auto &root : roots) {
        ec.clear();
        if ((!fs::is_directory(fs::u8path(root),ec) && !fs::is_regular_file(fs::u8path(root),ec)) || ec) {
            report.error = "无法读取搜索目录或文件：" + root; summarize(report,request); return report;
        }
        root = snapshotPath(fs::u8path(root));
    }
    std::unordered_map<std::string,const FolderSnapshot *> open;
    if (!request.diskOnly)
        for (const auto &snapshot : snapshots) open[snapshotPath(fs::u8path(snapshot.path))] = &snapshot;
    uint64_t outputBytes = 0;
    size_t resultBytes = 0,editorBytes = 0;
    if (!request.maxResults || !request.maxDepth ||
        !request.maxSnapshotBytes || !request.maxResultBytes || !request.maxPreviewBytes) {
        report.error = "搜索预算无效：结果条数、内存、预览和目录深度预算需大于 0。";
        summarize(report,request); return report;
    }
    std::unordered_set<std::string> visited;
    const auto visitFile=[&](const fs::directory_entry &entry,const std::string &relative) {
        const auto path=entry.path();
        const auto absolute=snapshotPath(path);
        if (!visited.insert(fileKey(path,absolute)).second) return true;
        if (request.maxFiles && report.files>=request.maxFiles) { limit(report,"文件数量 "+std::to_string(request.maxFiles)); return false; }
        ++report.files;
        if (progress) progress("检查 "+std::to_string(report.files)+" 个文件；"+relative);
        std::error_code itemError;
        const auto size=entry.file_size(itemError);
        const auto foundOpen=open.find(absolute);
        const auto *snapshot=foundOpen==open.end() ? nullptr : foundOpen->second;
#ifdef _WIN32
        if (!snapshot && !request.diskOnly) for (const auto &candidate:snapshots) {
            std::error_code compareError;
            if (fs::equivalent(path,fs::u8path(candidate.path),compareError) && !compareError) { snapshot=&candidate; break; }
        }
#endif
        const auto inputSize=std::max<uintmax_t>(size,snapshot ? (snapshot->disk ? snapshot->disk->size() : snapshot->text.size()) : 0);
        if (itemError) { ++report.skipped; return true; }
        if (request.maxFileBytes && inputSize>request.maxFileBytes) { limit(report,"单文件大小"); ++report.skipped; return false; }
        if (request.maxInputBytes && inputSize>request.maxInputBytes-report.bytes) { limit(report,"输入总量"); return false; }
        report.bytes+=static_cast<size_t>(inputSize);
        return snapshot && !snapshot->disk ? searchSnapshot(request,*snapshot,relative,report,resultBytes,editorBytes,outputBytes,cancel) :
            searchDisk(request,absolute,relative,report,resultBytes,outputBytes,cancel,snapshot);
    };
    for (const auto &rootString : roots) {
    const auto root = fs::u8path(rootString);
    if (fs::is_regular_file(root,ec)) {
        const auto name=root.filename().u8string();
        if (!cancel.load() && (request.hidden || name.empty() || name.front()!='.') &&
            !folderPathMatches(name,request.exclude) && folderPathMatches(name,request.include) &&
            !visitFile(fs::directory_entry(root,ec),name)) break;
        if (cancel.load() || report.limited || !report.error.empty()) break;
        continue;
    }
    fs::recursive_directory_iterator iterator(root,fs::directory_options::skip_permission_denied,ec), end;
    while (iterator != end && !ec && !cancel.load()) {
        const auto entry = *iterator;
        const auto path = entry.path();
        auto relative = path.lexically_relative(root).generic_u8string();
        std::error_code itemError;
        const bool symlink = entry.is_symlink(itemError);
        const bool directory = entry.is_directory(itemError);
        const auto name = path.filename().u8string();
        const bool hidden = !name.empty() && name.front() == '.';
        const bool excluded = (!request.hidden && hidden) ||
            folderPathMatches(relative,request.exclude) ||
            (directory && folderPathMatches(relative+"/",request.exclude));
        if (directory && (symlink || excluded || !request.recursive || static_cast<size_t>(iterator.depth()) >= request.maxDepth)) {
            if (static_cast<size_t>(iterator.depth()) >= request.maxDepth) limit(report,"目录深度 "+std::to_string(request.maxDepth));
            iterator.disable_recursion_pending();
        }
        if (!directory && !symlink && !excluded && entry.is_regular_file(itemError) &&
            folderPathMatches(relative,request.include)) {
            if (!visitFile(entry,relative)) break;
        }
        if (report.limited) break;
        iterator.increment(ec);
    }
    if (ec) report.error = "部分目录读取失败：" + ec.message();
    if (cancel.load() || report.limited || !report.error.empty()) break;
    }
    report.cancelled = cancel.load();
    if (report.cancelled || report.limited || !report.error.empty()) {
        report.replacements.clear();
        for (auto &hit : report.hits) hit.replaceable = false;
    }
    summarize(report,request);
    return report;
}
FolderSearchReport replaceFolderFiles(const std::vector<FolderReplacement> &files, const std::atomic<bool> &cancel,
                                     const std::function<void(const std::string &)> &progress) {
    FolderSearchReport report; report.applying = true;
    std::ostringstream summary;
    for (const auto &file : files) {
        if (cancel.load()) break;
        if (progress) progress("写入 " + file.path);
        std::string error;
        DiskDocument::Progress diskProgress; diskProgress.cancel.external = &cancel;
        const bool written = !file.doc && file.diskVersion.empty() && file.spool &&
            file.spool->document->save(file.path,diskProgress,error,false);
        if (!written && error.empty()) error = "替换预览缺少完整磁盘快照。";
        if (!written) {
            ++report.failed; summary << file.path << "：" << error << "\n";
        } else ++report.applied;
    }
    report.cancelled = cancel.load();
    summary << "磁盘替换完成：" << report.applied << " 文件；失败：" << report.failed
            << "；未处理：" << files.size()-report.applied-report.failed << "。\n";
    if (report.cancelled) summary << "已取消；已完成的文件保留替换结果。\n";
    report.summary = summary.str();
    return report;
}
bool materializeFolderReplacement(FolderReplacement &file,const std::string &current,std::string &error) {
    if (!file.spool) return current == file.before;
    auto &document = *file.spool->document;
    if (current.size() > file.memoryLimit || document.size() > file.memoryLimit) {
        error = "预览输出超过打开文档内存预算，请关闭该文档后应用，或提高预算重新预览。"; return false;
    }
    std::string bytes;
    if (!TextEncoding::encodeEditorText(current,document.encoding(),bytes,error) ||
        picosha2::hash256_hex_string(bytes) != document.sourceHash()) {
        error = "预览后打开的文档内容已变化，请重新预览。"; return false;
    }
    file.before = current;
    std::string text;
    bool exceeded = false;
    if (!TextEncoding::scan([&](uint64_t p,size_t n,std::string &b,std::string &e) { return document.read(p,n,b,e); },
        document.size(),document.contentStart(),document.encoding(),[&](uint32_t cp,uint64_t,uint64_t) {
            if (cp < 0x80) text += static_cast<char>(cp);
            else if (cp < 0x800) { text += static_cast<char>(0xc0|(cp>>6)); text += static_cast<char>(0x80|(cp&63)); }
            else if (cp < 0x10000) {
                text += static_cast<char>(0xe0|(cp>>12)); text += static_cast<char>(0x80|((cp>>6)&63)); text += static_cast<char>(0x80|(cp&63));
            } else {
                text += static_cast<char>(0xf0|(cp>>18)); text += static_cast<char>(0x80|((cp>>12)&63));
                text += static_cast<char>(0x80|((cp>>6)&63)); text += static_cast<char>(0x80|(cp&63));
            }
            exceeded = text.size() > file.memoryLimit;
            return !exceeded;
        },{},error)) return false;
    if (exceeded) { error = "解码后的替换输出超过打开文档内存预算。"; return false; }
    file.after = std::move(text); return true;
}
FolderSearchTask::FolderSearchTask(FolderRequest request, std::vector<FolderSnapshot> snapshots) {
    worker_ = std::thread([this,request=std::move(request),snapshots=std::move(snapshots)] {
        try { report_ = searchFolder(request,snapshots,cancelled_,[this](const std::string &v) { progress(v); }); }
        catch (const std::exception &e) { report_.error = e.what(); report_.summary = report_.error; }
        done_.store(true);
    });
}
FolderSearchTask::FolderSearchTask(std::vector<FolderReplacement> files) {
    worker_ = std::thread([this,files=std::move(files)] {
        try { report_ = replaceFolderFiles(files,cancelled_,[this](const std::string &v) { progress(v); }); }
        catch (const std::exception &e) { report_.applying = true; report_.error = e.what(); report_.summary = report_.error; }
        done_.store(true);
    });
}
FolderSearchTask::~FolderSearchTask() { cancel(); wait(); }
void FolderSearchTask::wait() { if (worker_.joinable()) worker_.join(); }
std::string FolderSearchTask::progress() const { std::lock_guard<std::mutex> lock(mutex_); return progress_; }
void FolderSearchTask::progress(const std::string &value) { std::lock_guard<std::mutex> lock(mutex_); progress_ = value; }
FolderSearchReport FolderSearchTask::take() { wait(); return std::move(report_); }
