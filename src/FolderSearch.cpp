#include "FolderSearch.h"
#include "FolderFilters.h"
#include "SearchOptions.h"
#include "Scintilla.h"
#include "TextEncoding.h"
#include "picosha2.h"
#include <algorithm>
#include <filesystem>
#include <unordered_set>
namespace fs = std::filesystem;

void App::navigateResult(bool forward) {
    if (host_.navigateSearchResults(forward)) return;
    if (searchHits_.empty()) { host_.alert("没有有效搜索结果，请重新查找。"); return; }
    const auto index = searchHitIndex_ < 0 ? (forward ? 0 : static_cast<int>(searchHits_.size())-1) :
        (searchHitIndex_ + (forward ? 1 : -1) + static_cast<int>(searchHits_.size())) % static_cast<int>(searchHits_.size());
    selectSearchResult(index);
}
void App::selectSearchResult(size_t index) {
    if (index >= searchHits_.size()) { host_.alert("搜索结果已失效，请重新搜索。"); return; }
    const auto hit = searchHits_[index];
    if (selectSearchResult(hit)) searchHitIndex_ = static_cast<int>(index);
}
bool App::selectSearchResult(const SearchResult &hit) {
    if (hit.rawOffsets && host_.openSpecialResult(hit)) return true;
    if (!hit.diskVersion.empty()) { host_.alert("分页源窗口已关闭，请重新搜索。"); return false; }
    if (hit.doc && findDoc(hit.doc)) {
        onTabChanged(hit.doc);
    } else if (!hit.path.empty()) {
        navigatingResult_ = true;
        openPath(hit.path);
        navigatingResult_ = false;
        std::error_code ec;
        if (!active() || active()->path.empty() ||
            !fs::equivalent(fs::u8path(hit.path),fs::u8path(active()->path),ec) || ec) {
            host_.alert("无法打开搜索源文件。"); return false;
        }
    } else { host_.alert("源文档已关闭，请重新搜索。"); return false; }
    auto start = hit.start,end = hit.end;
    bool changed = false;
    if (hit.rawOffsets) {
        std::string raw,before,through,error;
        changed = !TextEncoding::encodeEditorText(documentText(active()->id),hit.encoding,raw,error) ||
            picosha2::hash256_hex_string(raw) != hit.sourceHash || start < 0 || end < start ||
            static_cast<size_t>(end) > raw.size() ||
            !TextEncoding::decodeAs(raw.substr(0,start),hit.encoding,before,error) ||
            !TextEncoding::decodeAs(raw.substr(0,end),hit.encoding,through,error);
        if (!changed) { start = before.size(); end = through.size(); }
    }
    if (changed || (hit.contentHash && std::hash<std::string>{}(documentText(active()->id)) != hit.contentHash)) {
        searchHits_.clear(); searchHitIndex_ = -1; host_.invalidateSearchResults();
        host_.alert("源内容已变化，请重新搜索。"); return false;
    }
    if (start < 0 || end < start || end > send(SCI_GETLENGTH)) {
        host_.alert("搜索结果坐标已失效，请重新搜索。"); return false;
    }
    send(SCI_SETSEL,start,end); send(SCI_SCROLLCARET);
    return true;
}
void App::findInFolder(bool replacement) {
    stopMacro();
    if (host_.showFolderSearch(find_,replacement)) return;
    beginFolderSearch(host_.promptFolderSearch(find_,replacement));
}
bool App::backgroundBusy() const { return folderTask_ != nullptr || completionPending() || incrementalPending(); }
void App::cancelBackground() {
    cancelIncrementalFind();
    if (folderTask_) folderTask_->cancel();
    if (folderMacro_) folderMacroCancelled_ = true;
    if (completionJob_) completionJob_->progress.cancel = true;
    else completionCapture_.reset();
    pendingCompletion_ = false;
}
void App::waitBackground() {
    if (folderTask_) folderTask_->wait();
    while (completionPending() || incrementalPending()) { pollBackground(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
    pollBackground();
}
void App::beginFolderSearch(const FolderRequest &request) {
    if (request.cancelled || request.query.cancelled || request.query.find.empty()) return;
    if (folderTask_) { host_.alert("已有后台任务，请先取消并等待结束。"); return; }
    PreparedSearch query; std::string error;
    if (!prepareSearch(request.query,query,error,request.replacement)) { host_.findFeedback(error); return; }
    std::vector<FolderSnapshot> snapshots;
    size_t bytes = 0;
    for (const auto &doc : docs_) if (!settings_.folderPreferDisk && !doc.transient &&
        (!doc.path.empty() || request.resultSearch)) {
        const bool untitled = request.resultSearch && doc.path.empty() &&
            std::any_of(request.resultSources.begin(),request.resultSources.end(),
                [&](const auto &source) { return source.doc == doc.id; });
        if (!untitled && (doc.path.empty() || !folderContainsPath(request,doc.path))) continue;
        const auto length = static_cast<size_t>(sendTo(doc.id,SCI_GETLENGTH));
        if (length > request.maxSnapshotBytes || bytes > request.maxSnapshotBytes-length) {
            host_.alert("打开文档快照超过当前搜索内存预算，请提高预算或减少打开文档。"); return;
        }
        auto text = documentText(doc.id);
        bytes += text.size();
        snapshots.push_back({doc.id,doc.path,std::move(text),sendTo(doc.id,SCI_GETREADONLY)!=0});
    }
    if (!settings_.folderPreferDisk && !host_.collectFolderSnapshots(request,snapshots,error)) { host_.alert(error); return; }
    if (!request.resultSearch) find_ = request.query;
    folderPreview_.reset();
    auto taskRequest = request; taskRequest.snapshotDirectory = host_.folderSnapshotDirectory();
    taskRequest.diskOnly = settings_.folderPreferDisk;
    folderTask_ = std::make_unique<FolderSearchTask>(std::move(taskRequest),std::move(snapshots));
    host_.searchProgress(request.resultSearch ? "正在搜索结果涉及的源文档" :
        request.roots.empty() ? "正在搜索 " + request.root :
        "正在搜索 " + std::to_string(request.roots.size()) + " 个项目目录",true);
}
void App::beginResultSearch(const std::vector<ResultSearchSource> &sources,const FindRequest &query,bool foundLinesOnly) {
    if (sources.empty()) { host_.findFeedback("搜索结果没有可供再次搜索的源文档。"); return; }
    FolderRequest request; request.cancelled = false; request.query = query;
    request.query.cancelled = false; request.query.action = FindAction::FindFiles;
    request.query.inSelection = false; request.query.backwards = false; request.query.wrapAround = false;
    request.resultSearch = true; request.foundLinesOnly = foundLinesOnly; request.resultSources = sources;
    request.include = "*"; request.exclude.clear(); request.hidden = true; request.recursive = false;
    const auto &limits = settings_.resources;
    request.maxResults = limits.searchResults; request.maxTimeMs = limits.searchTimeMs;
    request.maxResultBytes = request.maxSnapshotBytes = ResourceLimits::mib(limits.searchMemoryMiB);
    for (auto &source : request.resultSources) {
        std::sort(source.lines.begin(),source.lines.end());
        source.lines.erase(std::unique(source.lines.begin(),source.lines.end()),source.lines.end());
        if (!source.path.empty()) request.roots.push_back(source.path);
    }
    beginFolderSearch(request);
}
bool App::executeMacroSearch(const FindRequest &query) {
    folderMacroError_.clear();
    if (folderTask_ || folderMacro_) {
        folderMacroError_ = "已有后台搜索，宏未执行。"; return false;
    }
    if (query.action != FindAction::FindFiles && query.action != FindAction::ReplaceFiles &&
        query.action != FindAction::FindProjects && query.action != FindAction::ReplaceProjects) {
        struct DispatchGuard { bool &value; ~DispatchGuard() { value = false; } } guard{macroSearchDispatch_};
        macroSearchDispatch_ = true;
        performFind(query); return folderMacroError_.empty();
    }
    FolderRequest request; request.cancelled = false; request.query = query;
    request.root = query.directory; request.include.clear(); request.exclude.clear();
    request.recursive = query.recursive; request.hidden = query.hidden;
    applyOriginalFolderFilters(query.filters,request);
    request.replacement = query.action == FindAction::ReplaceFiles || query.action == FindAction::ReplaceProjects;
    if (query.action == FindAction::FindProjects || query.action == FindAction::ReplaceProjects) {
        request.recursive = true; request.hidden = true; // The entire project tree participates.
        const auto projects = host_.projectSearchRoots();
        for (size_t n = 0;n < 3 && n < projects.size();++n)
            if (query.projectMask & (1u << n)) request.roots.insert(request.roots.end(),projects[n].begin(),projects[n].end());
        if (request.roots.empty()) {
            folderMacroError_ = "搜索宏选择的项目没有目录。"; return false;
        }
    } else {
        std::error_code ec;
        if (request.root.empty() || !fs::is_directory(fs::u8path(request.root),ec)) {
            folderMacroError_ = "搜索宏的目录不存在。"; return false;
        }
    }
    PreparedSearch prepared;
    if (!prepareSearch(query,prepared,folderMacroError_,request.replacement)) return false;
    beginFolderSearch(request);
    if (!folderTask_) { folderMacroError_ = "无法启动搜索宏，当前文档保留。"; return false; }
    folderMacro_ = true; folderMacroCancelled_ = false; return true;
}
void App::pollBackground() {
    pollIncrementalFind();
    pollCompletion();
    if (!folderTask_) return;
    if (!folderTask_->done()) { host_.searchProgress(folderTask_->progress(),true); return; }
    auto report = folderTask_->take();
    folderTask_.reset();
    host_.searchProgress(report.summary,false);
    if (folderMacro_ && (folderMacroCancelled_ || report.cancelled || report.limited || !report.error.empty())) {
        folderMacroError_ = report.error.empty() ? "搜索宏已取消或达到搜索资源预算，替换未继续。" : report.error;
        folderMacro_ = false; return;
    }
    if (report.applying) {
        if (folderMacro_ && (report.failed || report.cancelled || backgroundSaveFailures_))
            folderMacroError_ = report.summary;
        folderMacro_ = false;
        const auto summary = backgroundBuffers_ ? "已替换 " + std::to_string(backgroundBuffers_) +
            " 个打开文档；保存失败：" + std::to_string(backgroundSaveFailures_) +
            "（已保存结果写入磁盘，编辑替换可撤销）。\n" + report.summary : report.summary;
        backgroundBuffers_ = backgroundSaveFailures_ = 0;
        host_.presentSearchResults(summary,{},false);
        host_.findFeedback(summary);
        return;
    }
    searchHits_ = report.hits; searchHitIndex_ = -1;
    const bool preview = report.preview && !report.cancelled && !report.limited && report.error.empty() &&
                         !report.replacements.empty();
    if (folderMacro_ && report.preview) {
        if (preview) {
            std::vector<size_t> all;
            for (size_t i = 0;i < report.hits.size();++i) all.push_back(i);
            folderPreview_ = std::make_unique<FolderSearchReport>(std::move(report));
            applyFolderReplacement(all);
            if (!folderTask_) {
                if (folderPreview_) folderMacroError_ = "搜索宏替换校验未通过，已停止。";
                folderMacro_ = false;
            }
        } else folderMacro_ = false;
        return;
    }
    const bool presented = report.resultSearch ? host_.presentResultSearchResults(report.summary,report.hits) :
        host_.presentSearchResults(report.summary,report.hits,preview);
    if (!presented)
        showSearchResults(report.summary,report.hits);
    folderMacro_ = false;
    if (preview) folderPreview_ = std::make_unique<FolderSearchReport>(std::move(report));
}
void App::applyFolderReplacement(const std::vector<size_t> &results) {
    if (folderTask_ || !folderPreview_) { host_.alert("没有完整有效的替换预览。"); return; }
    std::unordered_set<size_t> selected(results.begin(),results.end());
    std::vector<FolderReplacement> files;
    for (const auto &file : folderPreview_->replacements)
        if (std::any_of(file.results.begin(),file.results.end(),[&](size_t i) { return selected.count(i) != 0; }))
            files.push_back(file);
    if (files.empty()) { host_.alert("请选择要替换的文件。"); return; }
    if (savingForbidden_) { host_.alert("此实例启动时禁止保存，文件替换未执行。"); return; }
    if (folderPreview_->diskOnly) {
        // Original ignore-unsaved mode loads a separate buffer and saves it.
        // Do not adopt the preview into an editor, including editors opened
        // after the preview or independent ordinary/paged copies of this path.
        folderPreview_.reset(); searchHits_.clear(); searchHitIndex_ = -1; host_.invalidateSearchResults();
        backgroundBuffers_ = backgroundSaveFailures_ = 0;
        folderTask_ = std::make_unique<FolderSearchTask>(std::move(files));
        host_.searchProgress("正在应用磁盘替换",true);
        return;
    }
    // A file opened after preview must now participate in the editor transaction.
    for (auto &file : files) if (!file.doc) for (const auto &doc : docs_) {
        std::error_code ec;
        if (!doc.path.empty() && fs::equivalent(fs::u8path(doc.path),fs::u8path(file.path),ec) && !ec) {
            file.doc = doc.id; file.path = doc.path; break;
        }
    }
    // Validate every selected editor snapshot before changing any editor.
    for (auto &file : files) if (file.doc) {
        const auto *doc = findDoc(file.doc);
        std::string error;
        if (!file.diskVersion.empty() || !doc || doc->path != file.path || sendTo(file.doc,SCI_GETREADONLY) ||
            !materializeFolderReplacement(file,documentText(file.doc),error)) {
            host_.alert(error.empty() ? "打开文件已变化、已关闭或变成只读，请重新预览。" : error); return;
        }
    }
    size_t buffers = 0;
    std::string preflightError;
    if (!host_.applyFolderSnapshots(files,buffers,preflightError,true)) {
        if (folderMacro_) folderMacroError_ = preflightError;
        host_.alert(preflightError); return;
    }
    if (std::any_of(files.begin(),files.end(),[](const auto &file) { return !file.diskVersion.empty(); })) {
        host_.alert("分页源窗口已关闭，请重新预览。"); return;
    }
    size_t saveFailures = 0;
    for (const auto &file : files) if (file.doc) {
        sendTo(file.doc,SCI_BEGINUNDOACTION);
        sendTo(file.doc,SCI_SETTARGETRANGE,0,sendTo(file.doc,SCI_GETLENGTH));
        sendTo(file.doc,SCI_REPLACETARGET,file.after.size(),reinterpret_cast<intptr_t>(file.after.data()));
        sendTo(file.doc,SCI_ENDUNDOACTION); ++buffers;
        auto *doc = findDoc(file.doc);
        if (!doc || !save(*doc,false)) ++saveFailures;
    }
    files.erase(std::remove_if(files.begin(),files.end(),[](const auto &file) { return file.doc != 0; }),files.end());
    folderPreview_.reset(); searchHits_.clear(); searchHitIndex_ = -1; host_.invalidateSearchResults();
    const auto summary = "已替换 " + std::to_string(buffers) + " 个打开文档；保存失败：" +
        std::to_string(saveFailures) + "（已保存结果写入磁盘，编辑替换可撤销）。";
    if (folderMacro_ && saveFailures) folderMacroError_ = summary;
    host_.findFeedback(summary);
    if (!files.empty()) {
        backgroundBuffers_ = buffers;
        backgroundSaveFailures_ = saveFailures;
        folderTask_ = std::make_unique<FolderSearchTask>(std::move(files));
        host_.searchProgress("正在应用磁盘替换",true);
    } else host_.presentSearchResults(summary,{},false);
}
