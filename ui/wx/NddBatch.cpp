// SPDX-License-Identifier: GPL-3.0-only
// Notepad-- batch tools (cxasm and contributors, 13aa4d74) adapted
// for shared ordinary/paged documents by NotepadSharp contributors, 2026-12-23.
#include "MainFrame.h"
#include "DiskEditor.h"
#include "MarkCommands.h"
#include "SearchSnippet.h"
#include "WxStrings.h"

namespace notepadsharp::wxui {
NddBatch::Blocked MainFrame::BatchBlockedFiles() const {
    std::set<std::string> paths;
    auto add = [&](const std::string &path) {
        if (path.empty()) return;
        std::error_code ec;
        const auto canonical = std::filesystem::weakly_canonical(std::filesystem::u8path(path),ec);
        if (!ec) paths.insert(canonical.u8string());
    };
    for (const auto &doc : app_.documents()) add(doc.path);
    for (const auto &[id,doc] : diskDocs_) add(doc->path());
    // Modal progress blocks document changes. Worker reads only this immutable set.
    return [paths = std::move(paths)](const std::string &path) {
        std::error_code ec; const auto canonical = std::filesystem::weakly_canonical(std::filesystem::u8path(path),ec);
        return !ec && paths.count(canonical.u8string());
    };
}
bool MainFrame::RunBatchRules(const std::vector<NddBatch::Rule> &rules,NddRulesDialog::Action action,
    uint64_t &count,std::string &error) {
    const int id = SelectedId(); count = 0;
    if (!id) { error = "请先打开需要处理的文档。"; return false; }
    const bool replace = action == NddRulesDialog::Action::Replace,mark = action == NddRulesDialog::Action::Mark;
    auto *disk = diskDocs_.count(id) ? diskDocs_.at(id) : nullptr;
    if (action == NddRulesDialog::Action::Clear) {
        if (disk) {
            FolderSnapshot source;
            return disk->captureFolderSnapshot(source,error) && disk->setBatchMarks(source.diskVersion,{},error);
        }
        send(id,SCI_SETINDICATORCURRENT,markIndicator(5),0);
        send(id,SCI_INDICATORCLEARRANGE,0,app_.documentLength(id)); return true;
    }
    if (!NddBatch::validateRules(rules,error)) return false;
    if (replace && !disk && send(id,SCI_GETREADONLY,0,0)) { error = "当前文档为只读。"; return false; }
    FolderSnapshot source; std::string before,after;
    struct Cleanup {
        FolderSnapshot &source;
        ~Cleanup() { if (source.disk) source.disk->discard(); }
    } cleanup{source};
    if (disk) {
        if (!disk->captureFolderSnapshot(source,error)) return false;
        if (replace && source.readOnly) { error = "当前文档为只读。"; return false; }
    } else if (!SnapshotDocument(id,before,error,8*1024*1024)) return false;
    std::vector<NddBatch::Match> matches; std::vector<SearchResult> results;
    const auto limits = app_.settings().resources;
    const auto label = disk ? source.path : app_.documentBufferName(id);
    const auto contentHash = disk ? 0 : std::hash<std::string>{}(before);
    const bool completed = sessionIO("多规则查找与替换",[&](DiskDocument::Progress &progress,std::string &failure) {
        if (disk) {
            if (!NddBatch::processDisk(rules,*source.disk,replace,matches,count,progress,failure,limits)) return false;
        } else if (!NddBatch::processText(rules,before,replace,after,matches,count,failure,[&] {
            return progress.cancel.load();
        },8*1024*1024,replace ? limits.searchReplacements : limits.searchResults)) return false;
        if (!replace && !mark) {
            size_t position = 0,line = 1,lineStart = 0;
            std::sort(matches.begin(),matches.end(),[](const auto &a,const auto &b) { return a.begin < b.begin; });
            for (const auto &match : matches) {
                if (progress.cancel) return false;
                SearchResult result; result.doc = id; result.start = match.begin; result.end = match.end;
                if (disk) {
                    DiskDocument::Location location;
                    if (!source.disk->location(match.begin,location,progress,failure)) return false;
                    result.line = location.line; result.column = location.column;
                    result.path = source.path; result.label = source.path; result.rawOffsets = true;
                    result.encoding = source.disk->encoding(); result.diskVersion = source.diskVersion;
                    if (!searchSnippet(result,*source.disk,match.begin,failure)) return false;
                } else {
                    while (position < match.begin) {
                        const auto c = before[position++];
                        if (c == '\n' || (c == '\r' && (position == before.size() || before[position] != '\n'))) {
                            ++line; lineStart = position;
                        }
                    }
                    result.line = line; result.column = match.begin-lineStart+1;
                    result.label = label;
                    searchSnippet(result,before,lineStart,match.begin,match.end);
                }
                if (!disk) result.contentHash = contentHash;
                results.push_back(std::move(result));
            }
        }
        return true;
    },error);
    if (!completed) { if (error.empty()) error = "批量操作已取消，文档未修改。"; return false; }
    if (disk) {
        const auto current = diskDocs_.find(id);
        if (current == diskDocs_.end() || current->second != disk || disk->busy() ||
            !disk->document() || disk->document()->version() != source.diskVersion) {
            error = "源文档已变化，请重新操作。"; return false;
        }
        if (replace) {
            const auto ok = disk->replaceSnapshot(source.diskVersion,*source.disk,error);
            return ok;
        }
        if (mark) {
            std::vector<DiskDocument::Match> marks;
            for (const auto &match : matches) marks.push_back({match.begin,match.end});
            return disk->setBatchMarks(source.diskVersion,std::move(marks),error);
        }
    } else {
        if (app_.textSnapshot(id) != before) { error = "源文档已变化，请重新操作。"; return false; }
        if (replace) return app_.replaceSnapshot(id,before,after,error);
        if (mark) {
            send(id,SCI_SETINDICATORCURRENT,markIndicator(5),0);
            send(id,SCI_INDICATORCLEARRANGE,0,before.size());
            for (const auto &match : matches) send(id,SCI_INDICATORFILLRANGE,match.begin,match.end-match.begin);
            return true;
        }
    }
    app_.publishSearchResults("多规则查找："+std::to_string(count)+" 处匹配",std::move(results)); return true;
}
}
