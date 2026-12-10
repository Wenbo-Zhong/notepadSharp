#include "App.h"
#include "NppImport.h"
#include "NppSearchHistory.h"
#include "SearchHistoryPublication.h"
#include "CommandTrust.h"
#include "TextEncoding.h"
#include "AtomicFile.h"
#include "StreamArtifacts.h"
#include "pugixml.hpp"
#include <filesystem>
#include <algorithm>
#include <sstream>

bool App::importNppConfiguration(const std::string &path,const EditorSettings &preferences,std::string &error) {
    auto candidate = preferences;
    if (!validateSettings(candidate) || !validateCustomLanguages(customLanguages_,candidate.resources)) {
        error = "导入设置无效或已有自定义语言超过新资源预算。"; return false;
    }
    // Validate the macro library before changing either shortcuts or existing macros.
    std::vector<NamedMacro> macros;
    std::string bytes; pugi::xml_document xml;
    if (!readFileBounded(path,ResourceLimits::mib(candidate.resources.sessionMetadataMiB),bytes,error) ||
        !xml.load_buffer(bytes.data(),bytes.size())) { if (error.empty()) error = "配置 XML 无效。"; return false; }
    const auto history = xml.child("NotepadPlus").child("History");
    std::vector<std::string> recent;
    if (history && !readNppHistory(history,std::filesystem::absolute(std::filesystem::u8path(path)).parent_path().u8string(),
        candidate,recent,error)) return false;
    const bool hasMacros = bool(xml.child("NotepadPlus").child("Macros").child("Macro"));
    const auto findHistory = xml.child("NotepadPlus").child("FindHistory");
    SearchHistory nextSearch; size_t translated = 0;
    if (findHistory && !readNppSearchHistory(findHistory,nextSearch,translated,error)) return false;
    if (hasMacros && !readMacroFile(path,macros,error,candidate.resources)) return false;
    auto library = macroLibrary_;
    for (const auto &macro : macros) {
        auto found = std::find_if(library.begin(),library.end(),[&](const auto &m) { return m.name == macro.name; });
        if (found == library.end()) library.push_back(macro); else *found = macro;
    }
    if (stateLock_ == -1 && (hasMacros || findHistory)) {
        error = "当前实例没有宏库或搜索历史的写入权限。"; return false;
    }
    ConfigurationPublication settingsPublication,macroPublication;
    SearchHistoryPublication searchPublication;
    const auto rollback = [&] {
        for (auto *publication : {static_cast<ConfigurationPublication *>(&searchPublication),
                                  &macroPublication,&settingsPublication}) {
            std::string failure;
            const bool published = publication->published;
            if (!publication->rollback(failure)) error += "\n配置回滚失败："+failure;
            else if (published && publication == &macroPublication && publication->existed && !publication->path.empty() &&
                !CommandTrust::approve(publication->path,publication->previous,failure))
                error += "\n原宏库确认记录恢复失败："+failure;
        }
    };
    if (stateLock_ != -1) {
        const auto directory = std::filesystem::u8path(host_.stateDirectory());
        const auto budget = ResourceLimits::mib(std::max(candidate.resources.sessionMetadataMiB,
            settings_.resources.sessionMetadataMiB)+std::max(candidate.resources.themeMiB,settings_.resources.themeMiB))*2+2*1024*1024;
        std::string serialized;
        if (!serializeSettings(candidate,serialized) ||
            !settingsPublication.prepare((directory/"settings.nsp").u8string(),serialized,budget,error)) return false;
        if (hasMacros) {
            if (!macroLibrary_.empty() && !verifyMacroLibrary()) { error = "现有宏库已改变，请先重新加载。"; return false; }
            if (!serializeMacroLibrary(library,candidate.resources,serialized) ||
                !macroPublication.prepare((directory/"macros.nsl").u8string(),serialized,
                    ResourceLimits::mib(std::max(candidate.resources.macroLibraryMiB,settings_.resources.macroLibraryMiB)),error)) {
                if (error.empty()) error = "导入宏库超过资源预算。";
                return false;
            }
        }
        if (findHistory && !searchPublication.prepare((directory/"search.nsh").u8string(),nextSearch,error)) return false;
        if (!settingsPublication.publish(error) || (hasMacros && !macroPublication.publish(error)) ||
            (findHistory && !searchPublication.publish(error)) ||
            (hasMacros && !CommandTrust::approve(macroPublication.path,macroPublication.replacement,error))) {
            rollback(); return false;
        }
    }
    const bool savedSettings = suppressSettingsSave_;
    suppressSettingsSave_ = true;
    const bool applied = setSettings(candidate);
    suppressSettingsSave_ = savedSettings;
    if (!applied) { error = "导入设置未应用。"; rollback(); return false; }
    macroLibrary_ = std::move(library);
    if (hasMacros) macroLibrarySignature_ = CommandTrust::signature(macroPublication.replacement);
    host_.macroLibraryChanged();
    if (history) { recentFiles_ = std::move(recent); checkpoint(); }
    if (findHistory) { adoptSearchHistory(nextSearch); host_.searchHistoryChanged(nextSearch); }
    return true;
}

bool App::importNppSession(const std::string &path,bool confirm,std::string &error) {
    namespace fs = std::filesystem;
    std::vector<NppSessionFile> files;
    if (!readNppSession(path,files,settings_.resources,error)) return false;
    struct Prepared {
        NppSessionFile file;
        std::shared_ptr<DiskDocument> document;
        std::shared_ptr<StreamArtifacts::PrintSnapshot> text;
        std::string ordinary;
        int language = -1;
        PagedSession paged;
        bool disk = false, backup = false, absent = false;
    };
    std::vector<Prepared> prepared;
    uint64_t memory = 0;
    const auto budget = ResourceLimits::mib(settings_.resources.sessionMetadataMiB);
    if (!host_.sessionIO("校验原版会话文件、备份与视图",[&](DiskDocument::Progress &progress,std::string &failure) {
        for (auto &file : files) {
            Prepared p; p.file = file;
            const auto identity = file.path.empty() ? file.bufferName : file.path;
            std::error_code ec;
            // Original session restoration starts with L_TEXT when lang is absent.
            if (file.language.empty()) p.language = 1;
            for (int n = 1;!file.language.empty() && n < languageChoiceCount;++n) {
                const auto &choice = languageChoices[n]; const std::string label = choice.label,lexer = choice.lexer;
                if (file.language == label || file.language == lexer ||
                    (file.language == "C++" && n == 2) || (file.language == "Normal Text" && n == 1) ||
                    ((file.language == "JavaScript" || file.language == "TypeScript") && n == 4)) { p.language = n; break; }
            }
            std::string custom;
            if (!file.language.empty() && p.language < 0) {
                if (customLanguageFor(customLanguages_,identity,file.language)) custom = file.language;
                else { failure = "会话语言尚未导入："+file.language; return false; }
            }
            const bool backup = !file.backup.empty() && fs::is_regular_file(fs::u8path(file.backup),ec) && !ec;
            p.backup = backup;
            const auto source = backup ? file.backup : file.path;
            if (!fs::is_regular_file(fs::u8path(source),ec)) {
                p.absent = true; p.file.views = absentSessionViews(p.file.views);
                prepared.push_back(std::move(p));
                if (progress.cancel) { failure = "已取消会话导入。"; return false; }
                continue;
            }
            const auto cache = host_.folderSnapshotDirectory();
            auto input = DiskDocument::open(source,cache,progress,failure);
            if (!input) return false;
            if (!file.encoding.empty() && (!backup || file.legacyPositions) &&
                !input->reinterpretEncoding(file.encoding,progress,failure,file.legacyPositions)) return false;
            if (backup) {
                std::string baseline(64,'0');
                const bool exists = !file.path.empty() && fs::is_regular_file(fs::u8path(file.path),ec);
                if (exists) {
                    auto original = DiskDocument::open(file.path,cache,progress,failure);
                    if (!original) return false;
                    baseline = original->sourceHash();
                }
                p.document = DiskDocument::importArchive(cache,file.path,input->encoding(),baseline,!exists,true,
                    input->binary(),input->size(),input->contentStart(),
                    [&](const FileByteSink &sink,std::string &e) { return input->exportBytes(sink,progress,e); },progress,failure,input->originalCharset());
            } else p.document = std::move(input);
            if (!p.document || p.document->binary()) { if (failure.empty()) failure = "会话含非文本文件："+source; return false; }
            p.text = StreamArtifacts::PrintSnapshot::create(*p.document,false,progress,failure);
            if (!p.text) return false;
            // Unicode buffers in Notepad++ use UTF-8; legacy codepage buffers use original bytes.
            for (auto &view : p.file.views.views) {
                for (auto &range : view.selections) {
                    if (file.legacyPositions) {
                        uint64_t anchor,caret;
                        if (uint64_t(range.anchor) > p.document->size()-p.document->contentStart() ||
                            uint64_t(range.caret) > p.document->size()-p.document->contentStart() ||
                            !p.text->utf8Position(range.anchor+p.document->contentStart(),anchor,progress,failure) ||
                            !p.text->utf8Position(range.caret+p.document->contentStart(),caret,progress,failure)) return false;
                        range.anchor = anchor; range.caret = caret;
                    }
                    if (uint64_t(range.anchor) > p.text->size() || uint64_t(range.caret) > p.text->size()) {
                        failure = "会话选区超出文件长度："+source; return false;
                    }
                }
                view.rectangle = view.selections[0];
            }
            // Retain small documents as ordinary controls; stage large contents entirely on disk.
            p.disk = p.text->size() > budget/2 || p.text->size() > budget-memory;
            if (!p.disk) {
                if (!p.text->read(0,static_cast<size_t>(p.text->size()),p.ordinary,failure)) return false;
                memory += p.ordinary.size();
                intptr_t lines = 1;
                for (size_t n = 0;n < p.ordinary.size();++n)
                    if (p.ordinary[n] == '\r') { ++lines; if (n+1 < p.ordinary.size() && p.ordinary[n+1] == '\n') ++n; }
                    else if (p.ordinary[n] == '\n') ++lines;
                std::ostringstream serialized; writeSessionViews(serialized,p.file.views);
                std::istringstream reader(serialized.str()); SessionViews checked;
                if (!readSessionViews(reader,checked,settings_.resources,p.ordinary.size(),lines)) {
                    failure = "会话书签、折叠或选区超出文件范围："+source; return false;
                }
                if (!p.file.views.views[0].folded.empty() || !p.file.views.views[1].folded.empty()) {
                    const auto &l = settings_.resources;
                    auto syntax = DiskSyntax::create(p.text,syntaxForPath(identity,p.language,custom),
                        {ResourceLimits::mib(l.syntaxDiskMiB),uint64_t(l.syntaxLines),size_t(ResourceLimits::kib(l.syntaxTokenKiB)),
                         {size_t(l.udlNesting),size_t(l.udlStates)}},progress,failure);
                    if (!syntax) return false;
                    for (const auto &view : p.file.views.views) for (auto line : view.folded) {
                        uint64_t begin,end;
                        if (!syntax->foldRange(line,begin,end,failure,&progress)) {
                            failure = "会话折叠行不是有效的折叠标题："+source; return false;
                        }
                    }
                }
            } else {
                auto &state = p.paged;
                if (!p.document->buildLineIndex(progress,failure)) return false;
                for (auto line : file.views.bookmarks) if (uint64_t(line) >= p.document->lineCount()) {
                    failure = "会话书签超出文件范围："+source; return false;
                }
                state.path = file.path; state.recovery = p.document->manifest(); state.encoding = p.document->encoding();
                state.bufferName = file.bufferName; state.tabRenamed = file.tabRenamed;
                state.originalCharset = p.document->originalCharset();
                state.archiveSource = p.document; state.modified = backup;
                state.dual = p.file.views.dual; state.secondary = p.file.views.secondary; state.tabs = p.file.views.tabs;
                state.selected = file.selected; state.tabIndex = static_cast<int>(prepared.size());
                state.readOnly = file.readOnly; state.pinned = file.pinned; state.tabColor = file.tabColor;
                state.autoComplete = autoComplete_;
                state.syntax = syntaxForPath(identity,p.language,custom); state.hasSyntax = state.syntax.lexer != "null";
                if (state.hasSyntax) {
                    const auto &l = settings_.resources;
                    state.preparedSyntax = DiskSyntax::create(p.text,state.syntax,
                        {ResourceLimits::mib(l.syntaxDiskMiB),uint64_t(l.syntaxLines),size_t(ResourceLimits::kib(l.syntaxTokenKiB)),
                         {size_t(l.udlNesting),size_t(l.udlStates)}},progress,failure);
                    if (!state.preparedSyntax) return false;
                }
                state.bookmarks.setRangeLimit(settings_.resources.bookmarkRanges);
                for (auto line : file.views.bookmarks) if (!state.bookmarks.add(uint64_t(line)+1,uint64_t(line)+1)) {
                    failure = "会话书签超过全文书签区间资源预算："+source; return false;
                }
                for (size_t n = 0;n < 2;++n) {
                    auto &view = state.views[n]; const auto &saved = p.file.views.views[n];
                    view.details = true; view.wrap = wrap_ ? SC_WRAP_WORD : SC_WRAP_NONE; view.zoom = zoom_;
                    if (!p.text->sourcePosition(saved.selections[0].anchor,view.anchor,progress,failure) ||
                        !p.text->sourcePosition(saved.selections[0].caret,view.caret,progress,failure)) return false;
                    view.begin = std::min(view.anchor,view.caret); view.xOffset = saved.xOffset;
                    view.selections.ranges.push_back({view.anchor,view.caret});
                    view.selections.mode = saved.mode; view.selections.rectangle = view.selections.ranges[0];
                    for (auto line : saved.folded) {
                        uint64_t begin,end;
                        if (!state.preparedSyntax || !state.preparedSyntax->foldRange(line,begin,end,failure,&progress)) {
                            failure = "会话折叠位置无效："+source; return false;
                        }
                        view.folds.push_back({uint64_t(line),begin,end});
                    }
                    if (state.preparedSyntax) {
                        uint64_t begin,end; int level;
                        if (!state.preparedSyntax->line(saved.firstLine,begin,end,level,failure) ||
                            !p.text->sourcePosition(begin,view.begin,progress,failure)) return false;
                    } else {
                        DiskDocument::Location location;
                        if (!p.document->linePosition(saved.firstLine+1,1,location,progress,failure)) return false;
                        view.begin = location.byte;
                    }
                }
            }
            prepared.push_back(std::move(p));
            if (progress.cancel) { failure = "已取消会话导入。"; return false; }
        }
        return true;
    },error)) return false;
    const bool keepAbsent = settings_.keepSessionAbsentFileEntries &&
        std::any_of(prepared.begin(),prepared.end(),[](const auto &p) { return p.absent; }) &&
        host_.askKeepAbsentSessionFiles(path,confirm);
    std::vector<PagedSession> paged;
    for (const auto &p : prepared) if (p.disk) paged.push_back(p.paged);
    if (confirm) {
        if (!host_.prepareSessionReplacement()) return true;
        if (!onCloseRequested()) { host_.cancelSessionReplacement(); return true; }
        host_.finishSessionReplacement(paged);
    }
    restoring_ = true;
    auto old = std::move(docs_); docs_.clear(); active_ = -1;
    for (const auto &doc : old) host_.destroyEditor(doc.id);
    int selected = 0;
    for (const auto &p : prepared) {
        if (p.disk || (p.absent && !keepAbsent)) continue;
        onCommand(CmdNew); auto *doc = active();
        send(SCI_SETREADONLY,0);
        doc->path = p.file.path;
        doc->bufferName = p.file.bufferName; doc->tabRenamed = p.file.tabRenamed;
        doc->encoding = doc->savedEncoding = p.absent ?
            (p.file.encoding.empty() ? "UTF-8" : p.file.encoding) : p.document->encoding();
        doc->absentPlaceholder = p.absent;
        doc->originalCharset = p.absent ? p.file.legacyPositions : p.document->originalCharset();
        doc->language = p.language;
        if (p.language < 0) doc->customLanguage = p.file.language;
        send(SCI_ADDTEXT,p.ordinary.size(),reinterpret_cast<intptr_t>(p.ordinary.data())); send(SCI_EMPTYUNDOBUFFER);
        if (p.ordinary.find("\r\n") != std::string::npos) send(SCI_SETEOLMODE,SC_EOL_CRLF);
        else if (p.ordinary.find('\r') != std::string::npos && p.ordinary.find('\n') == std::string::npos) send(SCI_SETEOLMODE,SC_EOL_CR);
        else send(SCI_SETEOLMODE,SC_EOL_LF);
        send(SCI_SETSAVEPOINT); doc->modified = p.backup;
        doc->pinned = p.file.pinned; doc->tabColor = p.file.tabColor;
        observeDisk(*doc); applyLexer(*doc); applyView(doc->id);
        if (p.backup && !doc->path.empty() && !doc->diskKnown) doc->diskChanged = true;
        setUserReadOnly(doc->id,p.file.readOnly || globalReadOnly_); host_.restoreSessionViews(doc->id,p.file.views);
        if (p.file.selected) selected = doc->id;
    }
    if (docs_.empty() && paged.empty()) onCommand(CmdNew);
    if (selected) onTabChanged(selected);
    for (auto &p : prepared) if (p.disk) {
        p.document->retainRecovery(); p.paged.archiveSource.reset(); p.text.reset(); p.document.reset();
    }
    for (auto &state : paged) state.archiveSource.reset();
    host_.restorePagedSessions(paged);
    restoring_ = false; touchTitles(); updateStatus(); checkpoint(); return true;
}
