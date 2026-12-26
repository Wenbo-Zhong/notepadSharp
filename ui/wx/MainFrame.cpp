#include "MainFrame.h"
#include "TrayIcon.h"
#ifdef _WIN32
#include "FileAssociationDialog.h"
#endif
#include "RenameTabDialog.h"
#include "NativeDirectoryDialog.h"
#include "WxStrings.h"
#include "FileWorkflow.h"
#include <wx/notebook.h>
#include <wx/aui/auibook.h>
#include <wx/aui/auibar.h>
#include <wx/aui/dockart.h>
#include "DockArt.h"
#include <wx/stc/stc.h>
#include <wx/filename.h>
#include <wx/dir.h>
#include <wx/numdlg.h>
#include <wx/stdpaths.h>
#include <wx/progdlg.h>
#include <wx/dirdlg.h>
#include <wx/clipbrd.h>
#include <wx/statline.h>
#include <wx/artprov.h>
#include <wx/fileconf.h>
#include <wx/sstream.h>
#include <wx/splitter.h>
#include <wx/confbase.h>
#include <wx/colordlg.h>
#include <wx/dcmemory.h>
#include <wx/choicdlg.h>
#include <wx/textdlg.h>
#include "NppImport.h"
#include "ILexer.h"
#include "EditorBridge.h"
#include "BinaryClipboard.h"
#include "NativeDroppedFiles.h"
#include "TextEncoding.h"
#include "SearchDialog.h"
#include "NotebookOrder.h"
#include "VerticalTabs.h"
#include "TabPreview.h"
#include "EditorViews.h"
#include "WorkspacePanel.h"
#include "ProjectTreePanel.h"
#include "SettingsDialog.h"
#include "RecentFilesMenu.h"
#include "SearchResultsPanel.h"
#include "SearchSnippet.h"
#include "FolderSearchDialog.h"
#include "ColumnDialog.h"
#include "GoToDialog.h"
#include "MacroRunnerDialog.h"
#include "FindInResultsDialog.h"
#include "NativeMessageDialog.h"
#include "EncodingChoiceDialog.h"
#include "HistoryDialog.h"
#include "ToolsDialog.h"
#include "RunDialog.h"
#include "MarkdownPreview.h"
#include "Printing.h"
#include "LanguagePrintPreview.h"
#include "UpdateDialog.h"
#include "UpdateSchedule.h"
#include "PrintSettingsDialog.h"
#include "HashDialog.h"
#include "CharacterRangeDialog.h"
#include "ExtensionsDialog.h"
#include "ComparisonDialog.h"
#include "DiskEditor.h"
#include "IncrementalFindBar.h"
#include "SearchHistoryPublication.h"
#include "SearchFilters.h"
#include "UtilityPanels.h"
#include "ToolbarImages.h"
#include "ToolbarArt.h"
#include "OriginalMenus.h"
#include "WorkflowFiles.h"
#include "FolderSearch.h"
#include "InformationDialog.h"
#include "CommandReviewDialog.h"
#include "CommandTrust.h"
#include "WindowManagerDialog.h"
#include "PlatformLaunch.h"
#include "FileOperations.h"
#include <algorithm>
#include <cstdlib>

namespace notepadsharp::wxui {
bool MainFrame::showMacroRunner(const std::vector<std::string> &names,bool current,
        const std::function<std::string(const MacroRunRequest &)> &execute)  {
        if (!macroRunner_) macroRunner_ = new MacroRunnerDialog(this,execute);
        macroRunner_->Configure(names,current,app_.settings());
        macroRunner_->Show(); macroRunner_->Raise(); return true;
    }

bool MainFrame::readBinaryClipboard(std::string &bytes,uint64_t budget,std::string &error)  {
        return BinaryClipboard::read(bytes,budget,error);
    }

bool MainFrame::writeBinaryClipboard(const std::string &bytes,std::string &error)  {
        return BinaryClipboard::write(bytes,error);
    }

CharacterRangeRequest MainFrame::promptCharacterRange(const CharacterRangeRequest &initial)  {
        CharacterRangeDialog dialog(this,initial,app_.settings());
        return dialog.ShowModal() == wxID_OK ? dialog.request() : CharacterRangeRequest{};
    }

bool MainFrame::clipboardFormat(const std::string &format,std::string &bytes)  {
        std::string error;
        const bool obtained = NativePaste::rawFormat(format == "html",bytes,
            ResourceLimits::mib(app_.settings().resources.selectionTextMiB),error);
        if (!error.empty()) alert(error);
        return obtained;
    }

void MainFrame::copyAllDocumentNames(bool fullPaths) {
        CopyDocumentNames(TabOrder(),fullPaths);
    }

void MainFrame::CopyDocumentNames(const std::vector<int> &ids,bool fullPaths) {
        const auto documents = app_.documents();
        std::string text;
        const auto budget = ResourceLimits::mib(app_.settings().resources.selectionTextMiB);
        for (const int id : ids) {
            std::string name;
            if (diskDocs_.count(id)) {
                const auto *disk = diskDocs_.at(id);
                name = fullPaths && !disk->path().empty() ? disk->path() : disk->bufferName();
            } else {
                const auto doc = std::find_if(documents.begin(),documents.end(),[id](const auto &d) { return d.id == id; });
                if (doc == documents.end()) continue;
                name = fullPaths && !doc->path.empty() ? doc->path : app_.documentBufferName(id);
            }
            if (name.size()+2 > budget-text.size()) { alert("文件列表超过剪贴板资源限额，剪贴板保留。"); return; }
            text += name+"\r\n";
        }
        if (!text.empty()) WriteClipboardText(text);
    }

void MainFrame::WriteClipboardText(const std::string &text) {
        if (text.size() > ResourceLimits::mib(app_.settings().resources.selectionTextMiB)) {
            alert("复制内容超过剪贴板资源限额，剪贴板保留。"); return;
        }
        if (wxTheClipboard->Open()) {
            auto *data = new wxDataObjectComposite;
            data->Add(new wxTextDataObject(W(text)),true);
            NativePaste::addBinaryFormat(*data,text);
            wxTheClipboard->SetData(data); wxTheClipboard->Close();
        }
    }

bool MainFrame::macroProgress(size_t actions,bool finished)  {
        if (finished) { macroProgress_.reset(); return true; }
        if (!macroProgress_) macroProgress_ = std::make_unique<wxProgressDialog>(
            "宏回放","正在执行，可取消…",100,this,wxPD_CAN_ABORT|wxPD_APP_MODAL|wxPD_ELAPSED_TIME);
        return macroProgress_->Pulse(wxString::Format("已执行 %zu 个动作",actions));
    }

int MainFrame::specialMacroTarget(uint64_t &position,uint64_t &length) const  {
        const auto *disk = ActiveDisk();
        if (!disk || !disk->document()) return 0;
        position = disk->selectionCaret(); length = disk->document()->size();
        return SelectedId();
    }

bool MainFrame::specialMacroLines(uint64_t &line,uint64_t &count,std::string &error)  {
        auto *disk = ActiveDisk();
        if (!disk || !disk->document() || disk->busy()) return false;
        bool complete = false;
        disk->readMacroLines([&](uint64_t current,uint64_t total,const std::string &failure) {
            line = current; count = total; error = failure; complete = true;
        });
        const auto deadline = std::chrono::steady_clock::now()+
            std::chrono::milliseconds(app_.settings().resources.macroTimeMs);
        if (!waitMacroReady([&] { return std::chrono::steady_clock::now() < deadline &&
            macroProgress(0,false); },error)) return false;
        if (!complete && error.empty()) error = "宏的全文行位置未完成读取。";
        return complete && error.empty();
    }

void MainFrame::macroRecordingChanged(bool enabled)  {
        for (const auto &[id,disk] : diskDocs_) disk->setSharedMacroRecording(enabled);
    }

void MainFrame::macroLibraryChanged() {
        RefreshMacroMenu(); InstallShortcuts();
    }

void MainFrame::beginSpecialMacro(int id)  {
        if (const auto found = diskDocs_.find(id); found != diskDocs_.end()) found->second->requestMacroGroup();
    }

void MainFrame::endSpecialMacros()  {
        for (const auto &[id,disk] : diskDocs_) disk->finishMacroGroup();
        macroPendingDisk_ = 0;
    }

bool MainFrame::executeSpecialMacroStep(const MacroStep &step,std::string &error)  {
        auto *disk = ActiveDisk();
        if (!disk) { error = "宏的分页目标已经关闭。"; return false; }
        macroPendingDisk_ = SelectedId();
        if (disk->playMacroStep(step)) return true;
        error = disk->macroError();
        if (error.empty()) error = "分页文档尚未准备好，宏已停止。";
        return false;
    }

bool MainFrame::dispatchMacroCommand(Command command)  {
        const bool previous = macroHostDispatch_; macroHostDispatch_ = true;
        wxCommandEvent event(wxEVT_MENU,command); OnMenu(event);
        macroHostDispatch_ = previous; return true;
    }

bool MainFrame::waitMacroReady(const std::function<bool()> &keepRunning,std::string &error)  {
        bool cancelled = false;
        for (;;) {
            bool busy = tabGroupBusy_;
            for (const auto &[id,disk] : diskDocs_) if (disk->busy()) { busy = true; break; }
            if (!busy) break;
            if (!cancelled && !keepRunning()) {
                cancelled = true;
                for (const auto &[id,disk] : diskDocs_) disk->cancelMacroWork();
            }
            // Close/save continuations can remove a page. Re-read the map on
            // every pass and never retain a raw page pointer across event dispatch.
            wxYieldIfNeeded();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        if (macroPendingDisk_) {
            const auto found = diskDocs_.find(macroPendingDisk_);
            if (found != diskDocs_.end()) error = found->second->macroError();
            macroPendingDisk_ = 0;
        }
        if (cancelled && error.empty()) error = "宏已取消或达到时间预算；已执行的修改可按文档撤销。";
        return !cancelled && error.empty();
    }

std::vector<WindowDocument> MainFrame::WindowDocuments(wxAuiNotebook *book,bool sizes ) {
        const auto ordinary = app_.documents();
        std::vector<WindowDocument> rows;
        for (int id : GroupOrder(book)) {
            WindowDocument row; row.id = id;
            std::string sourcePath;
            if (const auto found = diskDocs_.find(id);found != diskDocs_.end()) {
                auto *disk = found->second;
                row.path = W(disk->path());
                sourcePath = U(row.path);
                row.name = W(disk->bufferName());
                if (sizes) {
                    std::string error;
                    if (disk->busy()) {
                        wxProgressDialog wait("读取窗口大小","等待分页文档完成当前操作…",100,this,wxPD_APP_MODAL|wxPD_CAN_ABORT);
                        while (disk->busy()) {
                            if (!wait.Pulse()) return {};
                            wxYieldIfNeeded(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
                        }
                    }
                    if (disk->syntaxCurrent()) row.size = disk->syntax()->source()->size();
                    else {
                        FolderSnapshot snapshot;
                        if (!disk->captureFolderSnapshot(snapshot,error) ||
                            !sessionIO("统计完整文档大小",[&](DiskDocument::Progress &progress,std::string &failure) {
                                return TextEncoding::scan([&](uint64_t p,size_t n,std::string &bytes,std::string &e) {
                                    return snapshot.disk->read(p,n,bytes,e);
                                },snapshot.disk->size(),snapshot.disk->contentStart(),snapshot.disk->encoding(),
                                [&](uint32_t c,uint64_t,uint64_t end) {
                                    row.size += c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
                                    progress.bytes = end; return true;
                                },[&] { return progress.cancel.load(); },failure);
                            },error)) { if (!error.empty()) alert(error); return {}; }
                    }
                }
                row.language = W(disk->windowLanguage());
            } else {
                const auto doc = std::find_if(ordinary.begin(),ordinary.end(),[id](const auto &d) { return d.id == id; });
                if (doc == ordinary.end()) continue;
                sourcePath = doc->path;
                row.name = W(app_.documentBufferName(id));
                row.path = doc->path.empty() ? row.name : W(doc->path);
                const auto syntax = app_.syntaxForDocument(id);
                row.language = W(syntax.custom ? std::string() :
                    windowLanguageIdentity(syntaxThemeLanguage(syntax.properties,syntax.lexer)));
                if (sizes) row.size = static_cast<uint64_t>(app_.documentLength(id));
            }
            // The displayed path of an untitled buffer is a label. Never stat
            // it as a file (wx would queue an error dialog on the next modal UI).
            if (!sourcePath.empty()) {
                std::error_code ec;
                const auto modified = std::filesystem::last_write_time(std::filesystem::u8path(sourcePath),ec);
                if (!ec) {
                    const auto utc = std::chrono::system_clock::now()+
                        std::chrono::duration_cast<std::chrono::system_clock::duration>(
                            modified-std::filesystem::file_time_type::clock::now());
                    row.modified = std::chrono::system_clock::to_time_t(utc);
                }
            }
            rows.push_back(std::move(row));
        }
        return rows;
    }

bool MainFrame::ApplyTabOrder(wxAuiNotebook *book,const std::vector<int> &ids) {
        const auto current = GroupOrder(book);
        auto requested = ids,existing = current;
        std::sort(requested.begin(),requested.end()); std::sort(existing.begin(),existing.end());
        if (requested != existing || !book->GetActiveTabCtrl()) return false;
        const auto selected = book->GetCurrentPage();
        auto *control = book->GetActiveTabCtrl();
        for (size_t n = 0;n < ids.size();++n)
            if (!control->MovePage(PageInGroup(ids[n],book),n)) return false;
        if (selected) book->SetSelection(book->FindPage(selected));
        control->Refresh(); book->Refresh(); SyncTabOrder(); app_.checkpoint();
        return true;
    }

void MainFrame::RememberActiveTab() {
        const int id = SelectedId(),group = tabs_ == tabGroups_[0] ? 0 : 1;
        if (!id) return;
        const auto value = std::make_pair(id,group);
        documentMru_.erase(std::remove(documentMru_.begin(),documentMru_.end(),value),documentMru_.end());
        documentMru_.insert(documentMru_.begin(),value);
        documentMru_.erase(std::remove_if(documentMru_.begin(),documentMru_.end(),[this](const auto &entry) {
            return !PageInGroup(entry.first,tabGroups_[entry.second]);
        }),documentMru_.end());
    }

void MainFrame::ShowDocumentSwitcher(bool backwards) {
        if (switcher_ && !switcher_->finished()) { switcher_->cycle(backwards); return; }
        std::vector<SwitcherDocument> rows;
        for (int group = 0;group < 2;++group) for (const auto &row : WindowDocuments(tabGroups_[group]))
            rows.push_back({row.id,group,wxString::Format("[%d] ",group+1)+row.path});
        if (rows.empty()) return;
        if (app_.settings().switcherMru) std::stable_sort(rows.begin(),rows.end(),[this](const auto &a,const auto &b) {
            const auto index = [this](const auto &r) {
                return std::find(documentMru_.begin(),documentMru_.end(),std::make_pair(r.id,r.group))-documentMru_.begin();
            };
            return index(a) < index(b);
        });
        size_t current = 0;
        for (size_t n = 0;n < rows.size();++n)
            if (rows[n].id == SelectedId() && rows[n].group == (tabs_ == tabGroups_[0] ? 0 : 1)) current = n;
        if (!app_.settings().documentSwitcher) {
            const auto row = rows[(current+rows.size()+(backwards ? -1 : 1))%rows.size()];
            tabs_ = tabGroups_[row.group]; SelectDocument(row.id); return;
        }
        switcher_ = new DocumentSwitcherDialog(this,std::move(rows),current,backwards,[this](int id,int group) {
            if (PageInGroup(id,tabGroups_[group])) { tabs_ = tabGroups_[group]; SelectDocument(id); }
        });
        if (app_.macroPlaying()) {
            // Original task-list commands are modal during macro playback too:
            // the next edit must wait for the chosen document.
            auto *dialog = switcher_.get();
            dialog->ShowModal(); dialog->Destroy();
        } else { switcher_->Show(); switcher_->focusList(); }
    }

bool MainFrame::windowCommand(Command command)  {
        if (command >= CmdFocusProjectPanel1 && command <= CmdFocusProjectPanel3) {
            activeProjectPanel_ = command-CmdFocusProjectPanel1;
            auto *panel = projectPanels_[activeProjectPanel_];
            FocusUtilityPane(panel,panel->tree()); return true;
        }
        if (command == CmdFocusSidebar) { FocusUtilityPane(workspace_,workspace_->tree()); return true; }
        if (command == CmdFocusFunctionList) {
            navigationDirty_ = true;
            FocusUtilityPane(workspace_->functionPanel(),workspace_->symbolList()); return true;
        }
        if (command == CmdFocusDocumentList) {
            FocusUtilityPane(workspace_->documentPanel(),workspace_->documentList()); return true;
        }
        const auto ids = GroupOrder(tabs_);
        if (command == CmdNextTab || command == CmdPrevTab) {
            const auto it = std::find(ids.begin(),ids.end(),SelectedId());
            if (!ids.empty() && it != ids.end())
                SelectDocument(ids[(it-ids.begin()+ids.size()+(command == CmdNextTab ? 1 : -1))%ids.size()]);
            return true;
        }
        if (command >= CmdOriginalWindowTabBase && command <= CmdOriginalWindowTabLast) {
            const size_t index = command-CmdOriginalWindowTabBase;
            if (index < ids.size()) SelectDocument(ids[index]);
            return true;
        }
        if (command == CmdTabDropdown) {
            wxMenu menu;
            for (const auto &row : WindowDocuments(tabs_)) {
                const int id = wxWindow::NewControlId();
                menu.Append(id,row.path);
                menu.Bind(wxEVT_MENU,[this,document = row.id](wxCommandEvent &) { SelectDocument(document); },id);
            }
            if (!ids.empty()) PopupMenu(&menu);
            return true;
        }
        if (command == CmdDocumentSwitcher || command == CmdPreviousDocumentSwitcher) {
            ShowDocumentSwitcher(command == CmdPreviousDocumentSwitcher); return true;
        }
        if (command >= CmdTab1 && command <= CmdLastTab) {
            if (ids.empty()) return true;
            const size_t index = command == CmdFirstTab ? 0 : command == CmdLastTab ? ids.size()-1 : command-CmdTab1;
            SelectDocument(ids[std::min(index,ids.size()-1)]); return true;
        }
        if (command == CmdTabMoveFirst || command == CmdTabMoveLast) {
            auto order = ids; const auto it = std::find(order.begin(),order.end(),SelectedId());
            if (it != order.end()) {
                const int id = *it; auto target = it;
                if (command == CmdTabMoveFirst) while (target != order.begin() && TabPinned(*(target-1)) == TabPinned(id)) --target;
                else while (target+1 != order.end() && TabPinned(*(target+1)) == TabPinned(id)) ++target;
                const auto index = target-order.begin(); order.erase(it);
                order.insert(order.begin()+index,id); ApplyTabOrder(tabs_,order);
                RefreshVerticalTabs();
            }
            return true;
        }
        if (command == CmdTabForward || command == CmdTabBackward) {
            auto order = ids; const auto it = std::find(order.begin(),order.end(),SelectedId());
            if (it != order.end() && ((command == CmdTabForward && it+1 != order.end()) ||
                (command == CmdTabBackward && it != order.begin()))) {
                const auto target = it+(command == CmdTabForward ? 1 : -1);
                if (TabPinned(*it) == TabPinned(*target)) { std::iter_swap(it,target); ApplyTabOrder(tabs_,order); }
            }
            return true;
        }
        if (command >= CmdWindowNameAsc && command <= CmdWindowDateDesc) {
            const int offset = command-CmdWindowNameAsc;
            auto rows = WindowDocuments(tabs_,offset/2 == 3);
            if (rows.empty()) return true;
            sortWindowDocuments(rows,offset/2,offset%2);
            std::vector<int> order; for (const auto &row : rows) order.push_back(row.id);
            ApplyTabOrder(tabs_,order); return true;
        }
        if (command == CmdWindowManager) {
            auto *book = tabs_; const int current = SelectedId();
            auto rows = WindowDocuments(book,true);
            if (rows.empty()) return true;
            WindowManagerDialog dialog(this,std::move(rows),current,
                [this,book](int id) { tabs_ = book; SelectDocument(id); },
                [this,book,current](const auto &save) {
                    std::vector<int> ids;
                    for (int id : save) if (PageInGroup(id,book)) ids.push_back(id);
                    tabs_ = book; SaveSelectedTabs(std::move(ids),0,current);
                },
                [this,book](const auto &close) { CloseTabs(close,0,book); },
                [this,book](const auto &order) { ApplyTabOrder(book,order); },
                [this](const auto &text) { WriteClipboardText(text); },app_.settings());
            dialog.ShowModal(); return true;
        }
        return false;
    }

std::string MainFrame::CurrentFilePath() const {
        if (auto *disk = ActiveDisk()) return disk->path();
        for (const auto &doc : app_.documents()) if (doc.id == app_.activeDocument()) return doc.path;
        return {};
    }

bool MainFrame::LaunchArguments(const std::vector<std::string> &arguments,std::string &error,const std::string &directory ) {
        if (processLauncher_) return processLauncher_(arguments,error,directory);
        return launchApplicationArguments(arguments,error,directory);
    }

bool MainFrame::FileLaunch(bool reveal,const std::string &path,std::string &error) {
        if (fileLauncher_) return fileLauncher_(reveal,path,error);
        return reveal ? revealFilePath(path,error) : launchDefaultViewer(path,error);
    }

bool MainFrame::AddWorkspaceFolder(const std::string &folder) {
        const auto &projects = workspace_->workspace().projects();
        const auto roots = workspace_->workspace().searchRoots();
        const bool present = std::any_of(roots.begin(),roots.end(),[&](const auto &root) {
            std::error_code ec;
            return root == folder || (std::filesystem::equivalent(std::filesystem::u8path(root),std::filesystem::u8path(folder),ec) && !ec);
        });
        if (!present) {
            if (projects.empty()) workspace_->setFolder(folder);
            else if (!workspace_->addRoot(0,folder)) return false;
        }
        ShowWorkspace(true); ApplyViews(); Layout(); return true;
    }

bool MainFrame::fileCommand(Command command)  {
        if (BrowserCommand(command)) return true;
        const auto path = CurrentFilePath();
        if (command == CmdOpenSelectedFile || command == CmdRevealSelectedPath) {
            std::string error,word;
            if (auto *disk = ActiveDisk()) {
                if (!disk->selectedPathWord(word,error)) { alert(error); return true; }
            } else {
                const auto context = app_.toolContext();
                if (context.selectionUnsupported) { setStatus("打开路径需要一个普通选区或一个光标。"); return true; }
                if (context.selectionTooLarge) { alert("路径输入超过工具输入资源预算。"); return true; }
                if (context.selection.find_first_of("\\/") != std::string::npos || !context.lineTooLarge)
                    word = filenameAtCaret(context.lineText,context.lineCaretBytes,context.selection);
                else {
                    const auto id = SelectedId();
                    if (!filenameAtCaret([&](uint64_t p,size_t n,std::string &text,std::string &) {
                        text.resize(n+1); Sci_TextRangeFull range{{static_cast<Sci_Position>(p),static_cast<Sci_Position>(p+n)},text.data()};
                        send(id,SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range)); text.resize(n); return true;
                    },app_.documentLength(id),send(id,SCI_GETCURRENTPOS,0,0),
                        ResourceLimits::mib(app_.settings().resources.toolInputMiB),word,error)) { alert(error); return true; }
                }
            }
            std::string target;
            if (!resolveSelectedPath(word,path,command == CmdOpenSelectedFile,target,error)) { alert(error); return true; }
            if (command == CmdOpenSelectedFile) OpenInput(target);
            else if (!FileLaunch(true,target,error)) alert(error);
            return true;
        }
        if (command == CmdMoveNewInstance || command == CmdLoadNewInstance) {
            const auto docs = app_.documents(); const auto current = SelectedId();
            const auto doc = std::find_if(docs.begin(),docs.end(),[current](const auto &d) { return d.id == current; });
            const bool modified = ActiveDisk() ? ActiveDisk()->hasUnsavedChanges() : doc != docs.end() && doc->modified;
            if (path.empty() || modified || (ActiveDisk() && ActiveDisk()->busy())) {
                setStatus("请先保存当前文档，再移到或载入新实例。"); return true;
            }
            std::string error;
            const auto context = ActiveDisk() ? ActiveDisk()->toolContext({},error) : app_.toolContext();
            if (!error.empty()) { alert(error); return true; }
            const auto language = ActiveDisk() ? ActiveDisk()->symbolLanguage() : doc != docs.end() ? doc->language : std::string();
            std::vector<std::string> arguments = {U(wxStandardPaths::Get().GetExecutablePath()),"-multiInst","-nosession",
                "-n"+std::to_string(context.line),"-c"+std::to_string(context.column)};
            // Keep the same configuration directory, independently of the process CWD.
            arguments.push_back("-settingsDir="+stateDirectory());
            if (StartupLanguage(language) >= 0) arguments.push_back("-l"+language);
            arguments.push_back("--"); arguments.push_back(path);
            if (!LaunchArguments(arguments,error)) { alert(error); return true; }
            if (command == CmdMoveNewInstance) CloseTabs({current},0,tabs_);
            return true;
        }
        if (path.empty()) { setStatus("请先保存当前文件。"); return true; }
        if (command == CmdOpenTerminal || command == CmdOpenPowerShell) {
            const auto directory = std::filesystem::absolute(std::filesystem::u8path(path)).parent_path().u8string();
            std::string error; std::vector<std::string> arguments;
            if (!terminalArguments(command == CmdOpenPowerShell,directory,arguments,error) ||
                !LaunchArguments(arguments,error,directory)) alert(error);
            return true;
        }
        if (command == CmdCurrentFolderWorkspace) {
            AddWorkspaceFolder(std::filesystem::u8path(path).parent_path().u8string()); return true;
        }
        std::string error;
        if (!FileLaunch(command == CmdRevealCurrentFile,path,error)) alert(error);
        return true;
    }

 int MainFrame::StartupLanguage(const std::string &name) {
        if (name.empty()) return -1;
        if (name == "normal" || name == "text" || name == "null") return 1;
        const auto requested = W(name).Lower();
        for (int n = 1;n < languageChoiceCount;++n) {
            const auto &choice = languageChoices[n];
            const auto lexer = *choice.lexer ? choice.lexer : App::lexerForPath(choice.example);
            if (requested == W(choice.label).Lower() ||
                requested == W(themeLanguageForPath(choice.example,lexer)).Lower()) return n;
        }
        return -1;
    }

void MainFrame::ApplyStartup(const StartupOptions &options) {
        if (options.fullReadOnly || options.savingForbidden)
            app_.setGlobalReadOnly(options.fullReadOnly,options.savingForbidden);
        if (options.monitoringMode && !monitoringMode_) {
            monitoringMode_ = true;
            app_.enableMonitoringMode();
            for (const auto &[id,disk] : diskDocs_)
                if (!disk->hasUnsavedChanges()) {
                    auto &pending = pendingStartup_[id]; pending.phase = 2; pending.monitor = true;
                }
        }
        for (const auto &[id,disk] : diskDocs_) if (app_.globalReadOnly()) disk->setUserReadOnly(true);
        startupAutomation_ = options.exportFunctionList || options.quickPrint;
        if (!started_) {
            started_ = true;
            automaticRun_ = startupAutomation_;
            startupCheckPending_ = !automaticRun_ && app_.settings().updateMode == UpdateSchedule::Startup;
        }
        const int language = StartupLanguage(options.language);
        if (!options.language.empty() && language < 0) { alert("无法识别启动语言："+options.language); return; }
        OpenInputs(options,language);
        if (options.hasX || options.hasY) Move(options.hasX ? options.x : GetPosition().x,options.hasY ? options.y : GetPosition().y);
        if (options.hideTabbar) startupHideTabbar_ = true;
        UpdateTabVisibility();
        MenuBar()->Check(CmdTabbar,app_.settings().tabbarVisible && !startupHideTabbar_);
        if (options.alwaysOnTop) setAlwaysOnTop(true);
        if (!options.title.empty()) { startupTitle_ = W(options.title); SetTitle(GetTitle()+" - "+startupTitle_); }
    }

void MainFrame::OpenInputs(const StartupOptions &options,int language) {
        std::vector<StartupFile> files;
        for (const auto &input : options.files) {
            std::error_code ec;
            namespace fs = std::filesystem;
            const auto path = fs::u8path(input.path);
            auto pattern = W(path.filename().u8string());
            const bool glob = (pattern.Contains("*") || pattern.Contains("?")) && !fs::exists(path,ec);
            if (!glob && !fs::is_directory(path,ec)) { files.push_back(input); continue; }
            if (!glob && options.foldersAsWorkspace) { AddWorkspaceFolder(input.path); continue; }
            auto root = glob ? path.parent_path() : path;
            if (root.empty()) root = ".";
#ifdef _WIN32
            pattern.MakeLower();
            if (pattern == "*.*") pattern = "*";
#endif
            const auto before = files.size();
            const auto append = [&](const fs::directory_entry &entry) {
                std::error_code status;
                if (!entry.is_regular_file(status)) return;
                if (glob) {
                    auto name = W(entry.path().filename().u8string());
#ifdef _WIN32
                    name.MakeLower();
#endif
                    if (!name.Matches(pattern)) return;
                }
                auto file = input; file.path = entry.path().u8string(); files.push_back(std::move(file));
            };
            if (options.recursive) {
                for (fs::recursive_directory_iterator it(root,ec),end; !ec && it != end;it.increment(ec)) append(*it);
            } else {
                for (fs::directory_iterator it(root,ec),end; !ec && it != end;it.increment(ec)) append(*it);
            }
            if (ec) setStatus("无法读取启动目录："+root.u8string());
            else if (before == files.size() && glob) setStatus("未找到匹配文件："+input.path);
        }
        if (files.size() > 200 && !startupAutomation_ && showInterfaceMessage(this,
            W("即将打开 "+std::to_string(files.size())+" 个文件，是否继续？"),"批量打开",
            wxYES_NO|wxNO_DEFAULT|wxICON_QUESTION) != wxID_YES) return;
        for (const auto &file : files) {
            if (options.openSession) {
                std::string error;
                if (!app_.importNppSession(file.path,false,error)) alert(error);
                continue;
            }
            OpenInput(file.path,file.line,file.column);
            // A failed open must not apply flags or automation to the previous tab.
            const auto current = ActiveDisk() ? ActiveDisk()->input() : CurrentFilePath();
            std::error_code ec;
            if (current != file.path && !std::filesystem::equivalent(std::filesystem::u8path(current),
                std::filesystem::u8path(file.path),ec)) continue;
            if (auto *disk = ActiveDisk()) {
                pendingStartup_[SelectedId()] = {file,language,options.customLanguage,
                    options.readOnly || app_.globalReadOnly(),options.monitor || monitoringMode_,0,options.exportFunctionList,options.quickPrint};
            } else {
                if (language >= 0) app_.onCommand(static_cast<Command>(CmdLanguageBase+language));
                if (!options.customLanguage.empty() && !app_.chooseCustomLanguage(options.customLanguage))
                    alert("启动指定的自定义语言不存在："+options.customLanguage);
                if (file.position != UINT64_MAX) app_.gotoPosition(file.position);
                if (options.readOnly) app_.setUserReadOnly(app_.activeDocument(),true);
                if (options.monitor && !app_.monitoring()) app_.onCommand(CmdMonitorFile);
                if (options.exportFunctionList) QueueFunctionExport(app_.activeDocument(),file.path);
                if (options.quickPrint) QuickPrint(app_.activeDocument());
            }
        }
    }

void MainFrame::ApplyPendingStartup() {
        for (auto it = pendingStartup_.begin();it != pendingStartup_.end();) {
            const auto found = diskDocs_.find(it->first);
            if (found == diskDocs_.end()) { it = pendingStartup_.erase(it); continue; }
            auto *disk = found->second; auto &request = it->second;
            if (disk->busy()) { ++it; continue; }
            if (request.phase == 0) {
                ++request.phase;
                if (!request.custom.empty()) {
                    const auto configuration = app_.syntaxForPath(disk->path(),-1,request.custom);
                    if (!configuration.custom) setStatus("启动指定的自定义语言不存在："+request.custom);
                    else disk->rebuildSyntax(configuration);
                } else if (request.language >= 0) disk->dispatchCommand(static_cast<Command>(CmdLanguageBase+request.language));
                ++it; continue;
            }
            if (request.phase == 1) {
                ++request.phase;
                if (request.file.position != UINT64_MAX) disk->gotoTextPosition(request.file.position);
                else disk->gotoLine(request.file.line,request.file.column);
                ++it; continue;
            }
            if (request.readOnly) disk->setUserReadOnly(true);
            if (request.monitor && !disk->following() && !disk->hasUnsavedChanges()) disk->setFollowing(true);
            if (request.exportFunctions) QueueFunctionExport(it->first,request.file.path);
            if (request.quickPrint) QuickPrint(it->first);
            it = pendingStartup_.erase(it);
        }
    }

 MainFrame::MainFrame(std::string stateDirectory ,bool restoreSession ) : LanguageFrame(nullptr, wxID_ANY, "NotepadSharp", wxDefaultPosition, wxSize(1040, 720)),
        app_(*this), stateDirectory_(std::move(stateDirectory)) {
        SetMinSize(FromDIP(wxSize(720,480)));
        Bind(wxEVT_SYS_COLOUR_CHANGED,[this](wxSysColourChangedEvent &event) {
            ApplyInterfaceText(app_.settings()); RebuildToolbar(app_.settings());
            for (auto *child : GetChildren()) refreshInterfaceLanguage(child,app_.settings());
            Layout(); Refresh(); event.Skip();
        });
        CreateMenus();
        Bind(wxEVT_UPDATE_UI,[this](wxUpdateUIEvent &event) {
            event.Enable(!CurrentFilePath().empty());
            event.Check(ActiveDisk() ? ActiveDisk()->systemReadOnly() : app_.systemReadOnly(app_.activeDocument()));
        },CmdSystemReadOnly);
        auto *root = new wxBoxSizer(wxVERTICAL);
        toolbar_ = new wxAuiToolBar(this,wxID_ANY,wxDefaultPosition,wxDefaultSize,
            wxAUI_TB_HORIZONTAL|wxAUI_TB_OVERFLOW|wxAUI_TB_PLAIN_BACKGROUND);
        toolbar_->SetName("editor_toolbar");
        root->Add(toolbar_,0,wxEXPAND);
        RebuildToolbar(app_.settings());
        toolbar_->Bind(wxEVT_UPDATE_UI,[this](wxUpdateUIEvent &event) {
            UpdateToolbarAction(event);
        });
        viewSplitter_ = new wxSplitterWindow(this,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxSP_LIVE_UPDATE);
        for (size_t group = 0;group < 2;++group) {
            auto &book = tabGroups_[group];
            tabContainers_[group] = new wxPanel(viewSplitter_);
            book = new wxAuiNotebook(tabContainers_[group], wxID_ANY, wxDefaultPosition, wxDefaultSize,
                wxAUI_NB_TOP | wxAUI_NB_TAB_MOVE | wxAUI_NB_SCROLL_BUTTONS |
                wxAUI_NB_CLOSE_ON_ACTIVE_TAB | wxAUI_NB_MIDDLE_CLICK_CLOSE);
            book->SetDropTarget(new FileDrop(*this));
            verticalTabs_[group] = new VerticalTabs(tabContainers_[group],
                [this,group](int id) { tabs_ = tabGroups_[group]; SelectDocument(id); RefreshVerticalTabs(); },
                [this,group](int id) { if (!tabGroupBusy_) CloseTabs({id},0,tabGroups_[group]); },
                [this,group](int id) {
                    tabs_ = tabGroups_[group]; SelectDocument(id);
                    wxCommandEvent event(wxEVT_MENU,CmdPinTab); OnMenu(event); RefreshVerticalTabs();
                },
                [this,group](int id) {
                    tabs_ = tabGroups_[group]; wxAuiNotebookEvent event(wxEVT_AUINOTEBOOK_TAB_RIGHT_DOWN,tabs_->GetId());
                    event.SetSelection(tabs_->FindPage(PageInGroup(id,tabs_))); OnTabContext(event);
                },
                [this,group](int id,int target) {
                    auto order = GroupOrder(tabGroups_[group]); const auto it = std::find(order.begin(),order.end(),id);
                    const auto to = std::find(order.begin(),order.end(),target);
                    if (it == order.end() || to == order.end()) return;
                    const auto range = std::minmax(it,to);
                    if (std::any_of(range.first,range.second+1,[&](int candidate) { return TabPinned(candidate) != TabPinned(id); })) return;
                    const auto index = to-order.begin(); order.erase(it); order.insert(order.begin()+index,id);
                    ApplyTabOrder(tabGroups_[group],order); RefreshVerticalTabs();
                },[this](int id,const wxString &title) { return TabToolTip(id,title); },
                [this](int id) { PreviewTabMap(id); });
            auto *sizer = new wxBoxSizer(wxHORIZONTAL); verticalTabs_[group]->Hide();
            sizer->Add(verticalTabs_[group],0,wxEXPAND); sizer->Add(book,1,wxEXPAND); tabContainers_[group]->SetSizer(sizer);
        }
        tabs_ = tabGroups_[0]; tabContainers_[1]->Hide();
        viewSplitter_->Initialize(tabContainers_[0]); viewSplitter_->SetSashGravity(0.5);
        viewSplitter_->SetMinimumPaneSize(FromDIP(120));
        SetDropTarget(new FileDrop(*this));
        status_ = CreateStatusBar(1,wxSTB_ELLIPSIZE_END|wxSTB_SHOW_TIPS);
        status_->SetMinHeight(FromDIP(28));
        workspace_ = new WorkspacePanel(this,
            [this](const std::string &path) { app_.openPath(path); },
            [this](int id) { SelectDocument(id); },
            [this](size_t pos) { if (auto *disk = ActiveDisk()) disk->navigate(pos); else app_.gotoPosition(pos); },
            [this](const std::string &message) { setStatus(message); },
            [this] { PersistWorkspace(); });
        workspace_->Hide();
        resultsSplitter_ = new wxSplitterWindow(this,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxSP_LIVE_UPDATE);
        contentPanel_ = new wxPanel(resultsSplitter_);
        auto *editorArea=new wxPanel(contentPanel_);
        viewSplitter_->Reparent(editorArea); workspace_->Reparent(contentPanel_);
        workspace_->documentPanel()->Reparent(contentPanel_); workspace_->functionPanel()->Reparent(contentPanel_);
        auto *content = new wxBoxSizer(wxHORIZONTAL);
        content->Add(viewSplitter_, 1, wxEXPAND);
        editorArea->SetSizer(content);
        projectManager_.SetManagedWindow(contentPanel_);
        projectManager_.AddPane(editorArea,wxAuiPaneInfo().Name("editor").CenterPane());
        projectManager_.AddPane(workspace_,wxAuiPaneInfo().Name("workspace").Caption("文件夹工作区").Left()
            .BestSize(FromDIP(wxSize(260,500))).MinSize(FromDIP(wxSize(150,100))).Hide());
        projectManager_.AddPane(workspace_->documentPanel(),wxAuiPaneInfo().Name("documents").Caption("文档列表").Left()
            .BestSize(FromDIP(wxSize(360,450))).MinSize(FromDIP(wxSize(180,100))).Hide());
        projectManager_.AddPane(workspace_->functionPanel(),wxAuiPaneInfo().Name("functions").Caption("函数列表").Right()
            .BestSize(FromDIP(wxSize(280,450))).MinSize(FromDIP(wxSize(180,100))).Hide());
        workspace_->configureSelectionActions([this](const std::vector<int> &ids) {
            if (sessionIOBusy_ || tabGroupBusy_ || app_.macroPlaying() || ids.empty()) return;
            const std::set<int> keep(ids.begin(),ids.end());
            auto others = TabOrder();
            const auto count = others.size();
            others.erase(std::remove_if(others.begin(),others.end(),[&](int id){ return keep.count(id); }),others.end());
            if (!others.empty() && others.size() < count) CloseTabs(std::move(others));
        },[this](const auto &ids,bool paths) { CopyDocumentNames(ids,paths); });
        workspace_->configureDocumentActions(
            [this](const auto &ids) { if (!tabGroupBusy_) SaveSelectedTabs(ids); },
            [this](const auto &ids) { if (!tabGroupBusy_) CloseTabs(ids); },
            [this] { auto settings = app_.settings(); workspace_->readListPreferences(settings); app_.setSettings(settings); });
        Bind(wxEVT_AUI_PANE_CLOSE,[this](wxAuiManagerEvent &e) {
            if (e.GetPane()) {
                auto *finder = dynamic_cast<SearchResultsPanel *>(e.GetPane()->window);
                if (std::find(resultFinders_.begin(),resultFinders_.end(),finder) != resultFinders_.end()) {
                    e.Veto();
                    wxWeakRef<SearchResultsPanel> live(finder);
                    CallAfter([this,live] { if (live) RemoveResultFinder(live); });
                    return;
                }
            }
            if (e.GetPane() && e.GetPane()->window == customLanguages_ && !customLanguages_->flush()) { e.Veto(); return; }
            e.Skip(); CallAfter([this] { UpdateViewMenu(); });
        });
        characterPanel_ = new CharacterPanel(contentPanel_,[this] {
            auto *disk = ActiveDisk();
            return disk && disk->document() ? disk->document()->encoding() : app_.documentEncoding(app_.activeDocument());
        },[this](const std::string &text) { InsertPanelText(text); });
        clipboardPanel_ = new ClipboardHistoryPanel(contentPanel_,[this](const std::string &text) { InsertPanelText(text); });
        projectManager_.AddPane(characterPanel_,wxAuiPaneInfo().Name("characters").Caption("字符面板").Right()
            .BestSize(FromDIP(wxSize(620,450))).MinSize(FromDIP(wxSize(250,120))).Hide());
        projectManager_.AddPane(clipboardPanel_,wxAuiPaneInfo().Name("clipboard").Caption("剪贴板历史").Right()
            .BestSize(FromDIP(wxSize(300,450))).MinSize(FromDIP(wxSize(180,120))).Hide());
        customLanguages_ = new CustomLanguagesPanel(contentPanel_,app_,
            [this] { projectManager_.GetPane(customLanguages_).Hide(); projectManager_.Update(); },
            [this] {
                auto &pane = projectManager_.GetPane(customLanguages_);
                if (pane.IsFloating()) pane.Dock().Right(); else pane.Float();
                projectManager_.Update();
            });
        projectManager_.AddPane(customLanguages_,wxAuiPaneInfo().Name("custom-languages").Caption("自定义语言").Right()
            .BestSize(FromDIP(wxSize(700,650))).MinSize(FromDIP(wxSize(420,250)))
            .FloatingSize(FromDIP(wxSize(950,720))).Float().Hide());
        for (size_t i=0;i<3;++i) {
            projectPanels_[i]=new ProjectTreePanel(contentPanel_,
                [this](const std::string &path) { app_.openPath(path); },
                [this,i] { activeProjectPanel_=i; },
                [this,i] { PersistProjectPanel(i); },
                [this](const std::string &error) { setStatus(error); });
            projectManager_.AddPane(projectPanels_[i],wxAuiPaneInfo().Name(wxString::Format("project%zu",i))
                .Caption(wxString::Format("项目面板 %zu",i+1)).Left().Layer(1).Position(i)
                .BestSize(FromDIP(wxSize(260,500))).MinSize(FromDIP(wxSize(150,100))).Hide());
        }
        projectManager_.Update();
        results_ = new SearchResultsPanel(resultsSplitter_,
            [this](const SearchResult &hit) { app_.selectSearchResult(hit); },
            [this](const std::vector<size_t> &rows) { app_.applyFolderReplacement(rows); },
            [this] { app_.cancelBackground(); }, [this] { ShowResults(false); });
        results_->setFindInResults([this](const auto &) { ShowFindInResults(results_); });
        results_->setOpenPaths([this](const auto &paths) { for (const auto &path : paths) OpenInput(path); });
        results_->setPreferencesHandler([this](bool wrap,bool purge) {
            auto settings=app_.settings(); settings.finderWrap=wrap; settings.finderPurge=purge;
            std::string error;
            if (!app_.saveSettingsChecked(settings,error)) { setStatus(error); return false; }
            return true;
        });
        results_->resultControl()->Bind(wxEVT_SET_FOCUS,[this](wxFocusEvent &e) {
            activeResultFinder_ = results_; e.Skip();
        });
        resultsSplitter_->Initialize(contentPanel_); results_->Hide();
        resultsSplitter_->SetMinimumPaneSize(FromDIP(80));
        restoreView_ = new wxButton(this,wxID_ANY,"恢复完整界面");
        restoreView_->SetName("restore_editor_chrome");
        restoreView_->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            if (postIt_) togglePostIt();
            else if (distractionFree_) toggleDistractionFree();
            else { auto settings = app_.settings(); settings.menuVisible = true; app_.setSettings(settings); }
        });
        root->Add(restoreView_,0,wxALIGN_RIGHT|wxALL,4); restoreView_->Hide();
        root->Add(resultsSplitter_,1,wxEXPAND);
        incremental_ = new IncrementalFindBar(this,[this](const FindRequest &query,int direction) {
            QueueIncremental(query,direction);
        },[this] { CloseIncremental(); });
        incremental_->ConfigureLanguage(app_.settings());
        root->Add(incremental_,0,wxEXPAND);
        incrementalTimer_.SetOwner(this,wxWindow::NewControlId());
        Bind(wxEVT_TIMER,[this](wxTimerEvent &) { DispatchIncremental(); },incrementalTimer_.GetId());
        SetSizer(root);
        Bind(wxEVT_SIZE,[this](wxSizeEvent &e) { e.Skip(); if (distractionFree_) UpdateDistractionPadding(); });
        search_ = new SearchFrame(this);
        search_->ConfigureHistoryCallback([this](const SearchHistory &history) {
            app_.updateSearchHistory(history); incremental_->ConfigureOptions(history);
        });
        incremental_->ConfigureOptionsChanged([this](bool matchCase,bool highlight,bool count) {
            search_->UpdateIncrementalOptions(matchCase,highlight,count);
        });
        search_->ConfigureLanguage(app_.settings());
        search_->SetDocumentAction([this](const FindRequest &request) {
            PerformDocumentSearch(request);
        });
        search_->ConfigureSelectionRefresh([this](const std::function<void(const FindRequest &)> &finish) {
            if (auto *disk = ActiveDisk()) {
                if (!disk->busy() && disk->document() && !disk->binaryMode())
                    disk->prepareSearchSeed([this,disk,finish](const FindRequest &value) {
                        auto seed = value;
                        if (ActiveDisk() != disk) seed.selectionAvailable = false;
                        finish(seed);
                    },false);
                else { auto seed = app_.searchRequest(); seed.selectionAvailable = false; finish(seed); }
            } else {
                auto settings = app_.settings(); settings.fillFindSelection = false;
                const int id = SelectedId();
                finish(nativeFindDialogSeed(app_.searchRequest(),settings,
                    [this,id](unsigned m,uintptr_t w,intptr_t l) { return send(id,m,w,l); }));
            }
        });
        search_->ConfigureFolders([this] { return ActiveProjectPanel()->workspace().projects(); },
            [this](const FolderRequest &request) { app_.beginFolderSearch(request); },
            [this] {
                std::string path;
                if (auto *disk = ActiveDisk()) path = disk->path();
                else for (const auto &doc : app_.documents())
                    if (doc.id == app_.activeDocument()) { path = doc.path; break; }
                return app_.settings().fillDirectoryFromActive && !path.empty() ?
                    std::filesystem::u8path(path).parent_path().u8string() : workspace_->folder();
            });
        search_->ConfigureActiveDocumentPath([this] { return CurrentFilePath(); });
        search_->ConfigureProjectPanels([this](size_t panel) {
            return panel < 3 ? projectPanels_[panel]->workspace().projects() : std::vector<WorkspaceProject>{};
        });
        search_->ConfigureDocumentFilter([this] {
            const auto configuration = ActiveDisk() ? ActiveDisk()->syntaxConfiguration() :
                app_.documentSyntax(app_.activeDocument());
            return languageSearchFilter(app_.settings(),syntaxThemeLanguage(configuration.properties,configuration.lexer),
                configuration.custom ? customLanguageExtensions(*configuration.custom) : std::string(),bool(configuration.custom));
        });
        Bind(wxEVT_MENU, &MainFrame::OnMenu, this);
        Bind(wxEVT_MENU_OPEN, &MainFrame::OnMenuOpen, this);
        Bind(wxEVT_TOOL, &MainFrame::OnMenu, this);
        for (auto *book : tabGroups_) {
            Bind(wxEVT_AUINOTEBOOK_PAGE_CHANGED, &MainFrame::OnPageChanged, this, book->GetId());
            Bind(wxEVT_AUINOTEBOOK_PAGE_CLOSE, &MainFrame::OnPageClose, this, book->GetId());
            Bind(wxEVT_AUINOTEBOOK_TAB_RIGHT_DOWN, &MainFrame::OnTabContext, this, book->GetId());
            Bind(wxEVT_AUINOTEBOOK_BUTTON,[this,book](wxAuiNotebookEvent &e) {
                if (e.GetInt() != wxAUI_BUTTON_PIN) { e.Skip(); return; }
                if (e.GetSelection() < 0 || size_t(e.GetSelection()) >= book->GetPageCount()) return;
                tabs_ = book; SelectDocument(IdOf(book->GetPage(e.GetSelection())));
                wxCommandEvent command(wxEVT_MENU,CmdPinTab); OnMenu(command);
            },book->GetId());
            Bind(wxEVT_AUINOTEBOOK_BEGIN_DRAG,[this,book](wxAuiNotebookEvent &e) {
                draggingOrders_[book] = GroupOrder(book); e.Skip();
            },book->GetId());
            Bind(wxEVT_AUINOTEBOOK_DRAG_DONE,[this,book](wxAuiNotebookEvent &e) {
                const auto before = draggingOrders_.find(book); const auto after = GroupOrder(book);
                if (before != draggingOrders_.end()) {
                    if (before->second.size() == after.size() && !std::equal(before->second.begin(),before->second.end(),after.begin(),
                        [this](int a,int b) { return TabPinned(a) == TabPinned(b); })) ApplyTabOrder(book,before->second);
                    draggingOrders_.erase(before);
                }
                SyncTabOrder(); RefreshVerticalTabs(); e.Skip();
            },book->GetId());
        }
        Bind(wxEVT_CLOSE_WINDOW, &MainFrame::OnClose, this);
#if defined(__WXMSW__) && wxUSE_TASKBARICON
        Bind(wxEVT_ICONIZE,[this](wxIconizeEvent &event) {
            event.Skip();
            if (event.IsIconized() && (trayMode_ & 1)) CallAfter([this] {
                if (IsIconized()) TryTray(1);
            });
        });
#endif
        Bind(wxEVT_TIMER, &MainFrame::OnTimer, this);
        timer_.SetOwner(this);
        timer_.Start(2000);
        checkpoint_.SetOwner(this, wxID_HIGHEST + 24);
        checkpoint_.Start(30000);
        navigationTimer_.SetOwner(this, wxID_HIGHEST + 25);
        navigationTimer_.Start(500);
        cycleSave_.SetOwner(this,wxID_HIGHEST+27);
        backgroundTimer_.SetOwner(this,wxID_HIGHEST+26); backgroundTimer_.Start(100);
        LoadWindowSettings();
        app_.start(restoreSession);
        initializing_ = false;
        for (int group = 0;group < 2;++group)
            if (auto *view = GroupEditor(group)) groupZoom_[group] = int(view->send(SCI_GETZOOM));
        customLanguages_->synchronize(true);
        workspace_->setResourceLimits(app_.settings().resources);
        for (auto *panel:projectPanels_) panel->setResourceLimits(app_.settings().resources);
        workspace_->configureNavigation(this->stateDirectory(),app_.canWriteState(),[this] { navigationDirty_ = true; });
        search_->ConfigureHistory(this->stateDirectory(),app_.canWriteState());
        incremental_->ConfigureOptions(app_.searchHistory());
        const auto toolPath = ToolSettingsPath();
        std::error_code toolError;
        if (std::filesystem::exists(std::filesystem::u8path(toolPath),toolError) &&
            !loadToolSettings(toolPath,tools_,app_.settings().resources,&toolsSignature_))
            alert("工具配置损坏，已保留原文件并使用默认值。");
        std::string contextError;
        if (!LoadContextMenuConfiguration(contextError))
            alert("右键菜单配置未应用，原文件与现有设置已保留。\n"+contextError+
                "\n可从「设置 → 编辑右键菜单」打开并修正。");
        RefreshRunMenu();
        pageSetup_ = printSetup(tools_.print);
        MenuBar()->Check(CmdPrintColours,tools_.print.syntaxColours);
        InstallShortcuts();
        const auto recovered = DiskDocument::recoveryFiles(DiskCacheRoot()).size();
        if (recovered) setStatus("有 "+std::to_string(recovered)+" 个分页文件可从「代码工具 → 恢复未保存的分页文件」恢复。");
        Centre();
    }

MainFrame::~MainFrame()  {
        PreviewTabMap();
#if defined(__WXMSW__) && wxUSE_TASKBARICON
        tray_.reset();
#endif
        if (postIt_) togglePostIt();
        if (hiddenMenu_) { SetMenuBar(hiddenMenu_); hiddenMenu_ = nullptr; }
        if (!closing_ && !docs_.empty()) app_.onCloseRequested();
        while (!clones_.empty()) RemoveClone(clones_.begin()->first);
        projectManager_.UnInit();
#ifdef __WXMSW__
        // wxAUI normally relayouts the remaining pages after every removal.
        // During teardown their splitters no longer have a top-level parent.
        for (auto *book : tabGroups_) if (book) book->Freeze();
#endif
    }

intptr_t MainFrame::send(int doc, unsigned msg, uintptr_t wp, intptr_t lp)  {
        auto it = docs_.find(doc); if (it == docs_.end()) return 0;
        return it->second->send(msg, wp, lp);
    }

void MainFrame::updateLineNumberMargins(int doc,bool shown,bool dynamic)  {
        const auto it = docs_.find(doc);
        if (it != docs_.end()) it->second->setLineNumberPreferences(shown,dynamic);
    }

void MainFrame::captureViewPreferences(EditorSettings &settings) const  {
        if (applyingZoomPreferences_ || !tabGroups_[0] || !tabGroups_[1]) return;
        auto *main = GroupEditor(0),*sub = GroupEditor(1);
        settings.zoom = main ? int(main->send(SCI_GETZOOM)) : groupZoom_[0];
        settings.zoom2 = sub ? int(sub->send(SCI_GETZOOM)) : groupZoom_[1];
        settings.zoomSync = sync_.zoom;
        if (settings.zoomSync) settings.zoom2 = settings.zoom;
    }

void MainFrame::initializeEditorZoom(int doc,const EditorSettings &)  {
        const auto found = docs_.find(doc);
        if (found == docs_.end()) return;
        InitializeViewZoom(found->second,BookOf(found->second) == tabGroups_[1]);
    }

std::vector<DecorationView> MainFrame::decorationViews(int)  {
        std::vector<DecorationView> result;
        for (auto *book : {tabs_,tabGroups_[tabs_ == tabGroups_[0] ? 1 : 0]}) {
            if (!book->IsShown()) continue;
            auto *page = book->GetCurrentPage(); const int id = IdOf(page);
            if (auto *view = GroupEditor(book == tabGroups_[1]); view && id)
                result.push_back({id,[view](unsigned m,uintptr_t w,intptr_t l) { return view->send(m,w,l); }});
        }
        return result;
    }

bool MainFrame::openWebAddress(const std::string &url,const std::string &browser,std::string &error)  {
        return webLauncher_ ? webLauncher_(url,browser,error) : launchWebAddress(url,browser,error);
    }

void MainFrame::setFileLauncher(std::function<bool(bool,const std::string &,std::string &)> launch) {
        fileLauncher_ = std::move(launch);
    }

void MainFrame::setWebLauncher(std::function<bool(const std::string &,const std::string &,std::string &)> launch) {
        webLauncher_ = std::move(launch);
    }

void MainFrame::setQuickPrintAction(std::function<void(int,bool)> action) { quickPrintAction_ = std::move(action); }

static std::string linkTextAt(EditorBridge *view,intptr_t pos,const EditorSettings &settings) {
    if (!settings.urlStyle || !view->send(SCI_INDICATORVALUEAT,UrlIndicator,pos)) return {};
    const auto a = view->send(SCI_INDICATORSTART,UrlIndicator,pos),b = view->send(SCI_INDICATOREND,UrlIndicator,pos);
    if (a < 0 || b <= a || size_t(b-a) > ResourceLimits::mib(settings.resources.selectionTextMiB)) return {};
    std::string url(size_t(b-a)+1,0);
    Sci_TextRangeFull range{{a,b},url.data()};
    view->send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range));
    url.resize(size_t(b-a));
    return url;
}

bool MainFrame::BrowserCommand(Command command) {
        const bool named = command >= CmdBrowserFirefox && command <= CmdBrowserIE;
        if ((command < CmdOpenUrl || command > CmdSearchEngine) && !named && command != CmdCopyLink) return false;
        auto settings = app_.settings(); std::string error;
        std::string selectedBrowser = settings.browserPath;
        if (named) {
            const char *programs[] = {"Firefox","Google Chrome","Microsoft Edge","Internet Explorer"};
            const auto name = std::string(programs[command-CmdBrowserFirefox]);
            std::vector<std::string> paths;
#ifdef __APPLE__
            paths = {"/Applications/"+name+".app"};
            if (auto *directory = std::getenv("HOME")) paths.push_back(std::string(directory)+"/Applications/"+name+".app");
#elif defined(_WIN32)
            const char *relative[] = {"Mozilla Firefox/firefox.exe","Google/Chrome/Application/chrome.exe",
                "Microsoft/Edge/Application/msedge.exe","Internet Explorer/iexplore.exe"};
            for (const char *key : {"ProgramFiles","ProgramFiles(x86)","LOCALAPPDATA"})
                if (const char *directory = std::getenv(key))
                    paths.push_back((std::filesystem::u8path(directory)/relative[command-CmdBrowserFirefox]).u8string());
#else
            const char *executables[] = {"firefox","google-chrome","microsoft-edge","iexplore"};
            if (const char *environment = std::getenv("PATH")) {
                std::istringstream entries(environment); std::string directory;
                while (std::getline(entries,directory,':')) paths.push_back(
                    (std::filesystem::u8path(directory)/executables[command-CmdBrowserFirefox]).u8string());
            }
#endif
            selectedBrowser.clear();
            for (const auto &path : paths) { std::error_code ec; if (std::filesystem::exists(std::filesystem::u8path(path),ec)) { selectedBrowser = path; break; } }
            if (selectedBrowser.empty()) {
                wxFileDialog dialog(this,W("未找到 "+name+"，请选择该浏览器程序"),{},{},"程序|*",wxFD_OPEN);
                if (dialog.ShowModal() != wxID_OK) return true;
                selectedBrowser = U(dialog.GetPath());
            }
        }
        if (command == CmdSearchEngine) { wxCommandEvent event(wxEVT_MENU,CmdSettings); OnMenu(event); return true; }
        if (command == CmdBrowserChoose || (command == CmdBrowserPreview && settings.browserPath.empty())) {
            wxFileDialog dialog(this,"选择浏览器程序或 macOS .app",{},{},"程序|*",wxFD_OPEN);
            if (dialog.ShowModal() != wxID_OK) return true;
            settings.browserPath = U(dialog.GetPath()); app_.setSettings(settings);
            if (command == CmdBrowserChoose) return true;
        }
        std::string url;
        if (command == CmdBrowserPreview || named) {
            const auto path = CurrentFilePath();
            if (path.empty()) { setStatus("请先保存文件，再用浏览器预览。"); return true; }
            url = path;
        } else {
            auto *view = GroupEditor(tabs_ == tabGroups_[1]); if (!view) return true;
            if (command == CmdInternetSearch) {
                if (auto *disk = ActiveDisk()) {
                    const auto context = disk->toolContext({},error);
                    if (!error.empty() || context.selectionUnsupported || context.selectionTooLarge || context.selection.empty()) {
                        setStatus(!error.empty() ? error : "请先选择资源预算内的普通文本选区。"); return true;
                    }
                    url = internetSearchUrl(context.selection,settings);
                    if (!openWebAddress(url,{},error)) alert(error);
                    return true;
                }
                const auto text = SelectedText(view,ResourceLimits::mib(settings.resources.selectionTextMiB));
                if (view->send(SCI_GETSELECTIONS) != 1 || text.empty() || view->send(SCI_SELECTIONISRECTANGLE)) {
                    setStatus("请先选中要搜索的文字。"); return true;
                }
                url = internetSearchUrl(text,settings);
            } else {
                url = linkTextAt(view,view->send(SCI_GETCURRENTPOS),settings);
                if (url.empty()) { setStatus("光标处没有链接或链接超出文本资源限额。"); return true; }
            }
        }
        if (command == CmdCopyLink) { WriteClipboardText(url); return true; }
        if (!openWebAddress(url,named ? selectedBrowser : command == CmdBrowserPreview ? settings.browserPath : std::string(),error)) alert(error);
        return true;
    }

SessionViews MainFrame::sessionViews(int doc)  {
        auto state = docs_.at(doc)->sessionState(); state.tabs = Placement(doc); state.horizontal = dualHorizontal_;
        state.synchronization = sync_; state.sync = sync_.vertical; return state;
    }

std::vector<int> MainFrame::visibleDocumentIDs() const  {
        std::vector<int> ids;
        for (int group = 0;group < 2;++group) {
            if (!viewSplitter_->IsSplit() && viewSplitter_->GetWindow1() != tabContainers_[group]) continue;
            const int id = IdOf(tabGroups_[group]->GetCurrentPage());
            if (id && std::find(ids.begin(),ids.end(),id) == ids.end()) ids.push_back(id);
        }
        return ids;
    }

void MainFrame::restoreSessionViews(int doc,const SessionViews &state)  {
        RestorePlacement(doc,state.tabs,state.dual,state.horizontal);
        sync_ = state.synchronization;
        docs_.at(doc)->restoreSession(state); SyncViewMenu(doc);
    }

void MainFrame::restoreReloadViews(int doc,const SessionViews &state)  {
        // Tabs and split groups already exist. Do not queue session placement
        // that would later override the next explicitly selected document.
        docs_.at(doc)->restoreSession(state);
    }

void MainFrame::externalReloadToEnd(int doc,bool activation )  {
        if (!docs_.count(doc)) return;
        auto *view = docs_.at(doc)->activeView();
        if (!activation) {
            for (int group = 0;group < 2;++group) {
                if (!viewSplitter_->IsSplit() && viewSplitter_->GetWindow1() != tabContainers_[group]) continue;
                if (IdOf(tabGroups_[group]->GetCurrentPage()) == doc) {
                    view = GroupEditor(group); break;
                }
            }
        }
        if (view) view->send(SCI_DOCUMENTEND);
    }

void MainFrame::focusSpecialFile(const std::string &path)  {
        for (const auto &entry : diskDocs_) if (entry.second->path() == path) {
            SelectDocument(entry.first); return;
        }
    }

void MainFrame::customLanguageReassigned(const std::string &previousName,const std::string &newName) {
        for (const auto &[id,disk] : diskDocs_) disk->reassignCustomLanguage(previousName,newName);
    }

void MainFrame::settingsChanged(const EditorSettings &settings)  {
        PreviewTabMap();
#if defined(__WXMSW__) && wxUSE_TASKBARICON
        if (configuredTrayMode_ != settings.trayMode) {
            configuredTrayMode_ = trayMode_ = settings.trayMode;
            if (!trayMode_) SetTrayMode(false);
        }
#endif
        applyingZoomPreferences_ = true;
        if (!initializing_ || TabOrder().empty()) {
            sync_.zoom = settings.zoomSync || (initializing_ && legacyZoomSync_);
            groupZoom_[0] = settings.zoom;
            groupZoom_[1] = sync_.zoom ? settings.zoom : settings.zoom2;
            for (const auto &[id,views] : docs_)
                InitializeViewZoom(views,BookOf(Owner(id)) == tabGroups_[1]);
            for (const auto &[id,disk] : diskDocs_)
                InitializeViewZoom(disk->views(),BookOf(Owner(id)) == tabGroups_[1]);
        }
        applyingZoomPreferences_ = false;
        ApplyViews();
        RefreshRecentFiles();
        InstallShortcuts();
        ApplyInterfaceSettings(settings);
        ApplyInterfaceText(settings);
        if (search_) search_->ConfigureLanguage(settings);
        if (incremental_) incremental_->ConfigureLanguage(settings);
        if (runDialog_) runDialog_->Configure(settings,false);
        for (auto *child : GetChildren()) refreshInterfaceLanguage(child,settings);
        if (characterPanel_) characterPanel_->ConfigureLanguage(settings);
        if (customLanguages_) {
            customLanguages_->ConfigureLanguage(settings);
            projectManager_.GetPane(customLanguages_).Caption(W(dialogAttribute(settings,"UserDefine","title","自定义语言")));
        }
        for (auto *child : GetChildren()) {
            if (auto *textHash = dynamic_cast<TextHashDialog *>(child)) textHash->ConfigureLanguage(settings);
            if (auto *fileHash = dynamic_cast<FileHashDialog *>(child)) fileHash->ConfigureLanguage(settings);
            // Main-window layout skips top-level children. Refresh their
            // inherited interface geometry without touching document content.
            if (child->IsTopLevel() && dynamic_cast<LanguageLayout *>(child)) child->Layout();
        }
        results_->setSettings(settings);
        for (auto *finder : resultFinders_) {
            finder->setSettings(settings);
            projectManager_.GetPane(finder).Caption(W(nativeMiscString(settings,"find-result-caption","搜索结果")));
        }
        if (!resultFinders_.empty()) projectManager_.Update();
        workspace_->setResourceLimits(settings.resources);
        workspace_->configureLists(settings);
        for (auto *panel:projectPanels_) panel->setResourceLimits(settings.resources);
        for (const auto &entry : diskDocs_) {
            entry.second->setResourceLimits(settings.resources); entry.second->refreshAppearance();
        }
        if (distractionFree_) toggleDistractionFree();
        toolbar_->Show(settings.toolbarVisible); status_->Show(settings.statusbarVisible);
        docPeekOnTab_ = settings.docPeekOnTab;
        docPeekOnMap_ = settings.docPeekOnMap;
        for (size_t group = 0;group < 2;++group) {
            auto *book = tabGroups_[group];
            long style = book->GetWindowStyleFlag();
            style &= ~(wxAUI_NB_TAB_MOVE|wxAUI_NB_CLOSE_ON_ACTIVE_TAB|wxAUI_NB_CLOSE_ON_ALL_TABS|
                wxAUI_NB_MULTILINE|wxAUI_NB_PIN_ON_ACTIVE_TAB|wxAUI_NB_UNPIN_ON_ALL_PINNED);
            if (settings.tabDrag) style |= wxAUI_NB_TAB_MOVE;
            if (settings.tabCloseButton) style |= settings.tabInactiveButtons ? wxAUI_NB_CLOSE_ON_ALL_TABS : wxAUI_NB_CLOSE_ON_ACTIVE_TAB;
            if (settings.tabMultiLine && !settings.tabVertical) style |= wxAUI_NB_MULTILINE;
            if (settings.tabPinButton) style |= wxAUI_NB_PIN_ON_ACTIVE_TAB|wxAUI_NB_UNPIN_ON_ALL_PINNED;
            book->SetArtProvider(new PreferenceTabArt(settings,[pins = tabPins_](wxWindow *page) {
                const auto found = pins->find(page); return found != pins->end() && found->second;
            },[colours = tabColours_](wxWindow *page) {
                const auto found = colours->find(page); return found == colours->end() ? TabColourState{} : found->second;
            }));
            book->SetWindowStyleFlag(style);
            for (const int id : GroupOrder(book)) if (const auto title = tabTitles_.find(id);title != tabTitles_.end())
                setTabTitle(id,U(title->second));
            tabContainers_[group]->Layout();
        }
        UpdateTabVisibility(); RefreshVerticalTabs();
        dualHorizontal_ = settings.splitHorizontal; UpdateSplit();
        checkpoint_.Start(settings.snapshotIntervalMs);
        auto *root = GetSizer(); root->Detach(incremental_);
        if (settings.incrementalAtTop) root->Insert(2,incremental_,0,wxEXPAND);
        else root->Add(incremental_,0,wxEXPAND);
        Layout(); SendSizeEvent();
        UpdateViewMenu();
        if (distractionFree_) UpdateDistractionPadding();
    }

void MainFrame::initializeEditorDirection(int doc,const EditorSettings &settings)  {
        if (!docs_.count(doc)) return;
        for (auto *editor : {docs_.at(doc)->primary(),docs_.at(doc)->secondary()}) if (editor)
            editor->send(SCI_SETBIDIRECTIONAL,nativeEditorRightToLeft(settings) ? SC_BIDIRECTIONAL_R2L : SC_BIDIRECTIONAL_DISABLED);
    }

bool MainFrame::importNppConfiguration(const std::string &path,NppImportReport &report,std::string &error) {
        auto candidate = app_.settings(); auto candidateTools = tools_;
        if (!readNppConfiguration(path,candidate,error,&candidateTools,&report)) return false;
        if (!app_.canWriteState()) { error = "另一实例正在使用此配置目录，当前实例不能写入配置。"; return false; }
        SearchHistoryPublication searchReview;
        if (report.searchHistoryPresent && !searchReview.prepare(
            (std::filesystem::u8path(stateDirectory())/"search.nsh").u8string(),report.searchHistory,error)) return false;
        std::string previousContext,nextContext;
        bool updateContext = false;
        if (report.contextMenus) {
            std::error_code ec;
            updateContext = std::filesystem::exists(std::filesystem::u8path(ContextMenuPath()),ec);
            if (ec) { error = "无法读取现有右键菜单："+ec.message(); return false; }
            if (updateContext) {
                for (const auto &doc : app_.documents()) {
                    if (!doc.modified || doc.path.empty()) continue;
                    if (std::filesystem::equivalent(std::filesystem::u8path(doc.path),
                        std::filesystem::u8path(ContextMenuPath()),ec) && !ec) {
                        error = "contextMenu.xml 有未保存的编辑，请先保存或关闭该标签再导入。"; return false;
                    }
                }
                if (!readFileBounded(ContextMenuPath(),ResourceLimits::mib(candidate.resources.sessionMetadataMiB),
                    previousContext,error) || !serializeNppContextMenu(candidate,candidateTools,nextContext,error)) return false;
            }
        }
        PrepareShortcutCommands(candidate);
        if (shortcutInvalid(shortcutCommands_,candidate)) {
            InstallShortcuts(); error = "导入快捷键格式无效。"; return false;
        }
        ConfigurationPublication toolPublication;
        std::string serializedTools;
        if ((!tools_.tools.empty() && !VerifyTools()) ||
            !serializeToolSettings(candidateTools,serializedTools,error,candidate.resources) ||
            !toolPublication.prepare(ToolSettingsPath(),serializedTools,
                ResourceLimits::mib(std::max(candidate.resources.externalSettingsMiB,app_.settings().resources.externalSettingsMiB)),error)) {
            InstallShortcuts(); return false;
        }
        const auto rollbackTools = [&] {
            std::string failure;
            const bool published = toolPublication.published;
            if (!toolPublication.rollback(failure)) error += "\n工具配置回滚失败："+failure;
            else if (published && toolPublication.existed && !CommandTrust::approve(
                toolPublication.path,toolPublication.previous,failure)) error += "\n原工具确认记录恢复失败："+failure;
        };
        if (!toolPublication.publish(error) ||
            !CommandTrust::approve(toolPublication.path,toolPublication.replacement,error)) {
            rollbackTools(); InstallShortcuts(); return false;
        }
        if (updateContext && !replaceFileChecked(ContextMenuPath(),previousContext,nextContext,error)) {
            rollbackTools(); InstallShortcuts(); return false;
        }
        if (!app_.importNppConfiguration(path,candidate,error)) {
            if (updateContext) {
                std::string rollbackError;
                if (!replaceFileChecked(ContextMenuPath(),nextContext,previousContext,rollbackError))
                    error += "\n恢复右键菜单文件失败："+rollbackError;
            }
            rollbackTools(); InstallShortcuts(); return false;
        }
        tools_ = std::move(candidateTools); toolsSignature_ = CommandTrust::signature(toolPublication.replacement);
        RefreshRunMenu();
        for (const auto &[id,frame] : diskDocs_) frame->setPrintSettings(tools_.print);
        report.searchHistoryApplied = report.searchHistoryPresent;
        InstallShortcuts(); return true;
    }

void MainFrame::searchHistoryChanged(const SearchHistory &history)  {
        if (search_) search_->SetHistory(history);
        if (incremental_) incremental_->ConfigureOptions(history);
    }

std::string MainFrame::ContextMenuPath() const {
        return (std::filesystem::u8path(stateDirectory())/"contextMenu.xml").u8string();
    }

bool MainFrame::LoadContextMenuConfiguration(std::string &error) {
        const auto path = std::filesystem::u8path(ContextMenuPath());
        std::error_code ec;
        const bool exists = std::filesystem::exists(path,ec);
        if (ec) { error = "无法读取右键菜单路径："+ec.message(); return false; }
        if (!exists) return true;
        auto settings = app_.settings();
        if (!readNppContextMenu(path.u8string(),settings,tools_,error)) return false;
        if (!app_.setSettings(settings)) { error = "无法应用右键菜单设置。"; return false; }
        return true;
    }

bool MainFrame::EditContextMenu(std::string &error) {
        const auto path = ContextMenuPath();
        std::error_code ec;
        const bool exists = std::filesystem::exists(std::filesystem::u8path(path),ec);
        if (ec) { error = "无法读取右键菜单路径："+ec.message(); return false; }
        if (!exists) {
            if (!app_.canWriteState()) { error = "当前实例未取得配置目录写入锁，无法创建 contextMenu.xml。"; return false; }
            std::string bytes;
            if (!serializeNppContextMenu(app_.settings(),tools_,bytes,error) ||
                !createFileExclusive(path,bytes,error)) return false;
        } else if (!std::filesystem::is_regular_file(std::filesystem::u8path(path),ec)) {
            error = "contextMenu.xml 不是可编辑的普通文件。"; return false;
        }
        OpenInput(path);
        setStatus("已打开 contextMenu.xml。保存后重启 NotepadSharp，右键菜单才会更新。");
        return true;
    }

std::string MainFrame::DebugInformation() const {
        return std::string("NotepadSharp " NOTEPADSHARP_VERSION "\n")+
            "Build: "+__DATE__+" "+__TIME__+"\n"+
            "OS: "+U(wxGetOsDescription())+"\n"+
            "Process: "+std::to_string(sizeof(void *)*8)+"-bit\n"+
            "wxWidgets: "+wxVERSION_NUM_DOT_STRING+"\n"+
            "Executable: "+U(wxStandardPaths::Get().GetExecutablePath())+"\n"+
            "Configuration: "+stateDirectory()+"\n"+
            "Configuration write lock: "+(app_.canWriteState() ? "yes" : "no")+"\n"+
            "Ordinary documents: "+std::to_string(docs_.size())+"\n"+
            "Paged documents: "+std::to_string(diskDocs_.size())+"\n"+
            "Global read-only: "+(app_.globalReadOnly() ? "yes" : "no")+"\n"+
            "Saving forbidden: "+(app_.savingForbidden() ? "yes" : "no")+"\n";
    }

int MainFrame::createEditor()  {
        const int id = nextId_++;
        auto *editor = new EditorViews(tabs_, [this,id](const SCNotification &n) {
            if (n.nmhdr.code == SCN_MODIFIED) {
                navigationDirty_ = true;
                if (id == app_.activeDocument()) workspace_->invalidateSymbols();
            }
            app_.onNotify(id,&n);
        });
        for (auto *view : {editor->primary(),editor->secondary()})
            view->setContextMenuBuilder([this](wxMenu &menu) { return BuildContextMenu(menu); });
        for (auto *view : {editor->primary(),editor->secondary()})
            view->enableSharedClipboard([this] { return ResourceLimits::mib(app_.settings().resources.selectionTextMiB); },
                [this](const std::string &error) { alert(error); });
        editor->setKeyboardRouter([this](wxKeyEvent &e) {
            if (e.AltDown() && (e.GetKeyCode() == WXK_UP || e.GetKeyCode() == WXK_DOWN) &&
                send(app_.activeDocument(),SCI_CALLTIPACTIVE,0,0)) {
                app_.cycleCallTip(e.GetKeyCode() == WXK_UP ? -1 : 1); return true;
            }
            if ((e.GetKeyCode() == WXK_RETURN || e.GetKeyCode() == WXK_NUMPAD_ENTER || e.GetKeyCode() == WXK_TAB) &&
                send(app_.activeDocument(),SCI_AUTOCACTIVE,0,0)) {
                const auto c = app_.settings().completion;
                const bool accept = e.GetKeyCode() == WXK_TAB ? c.acceptTab : c.acceptEnter;
                if (accept) send(app_.activeDocument(),SCI_AUTOCCOMPLETE,0,0);
                else { send(app_.activeDocument(),SCI_AUTOCCANCEL,0,0); return false; }
                return true;
            }
            return routeEditorShortcut(keyboardShortcuts_,e,[this](int command) {
                CallAfter([this,command] {
                    wxCommandEvent event(wxEVT_MENU,command);
                    GetEventHandler()->ProcessEvent(event);
                });
            });
        });
        editor->send(SCI_SETMODEVENTMASK, SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT);
        editor->setFocusObserver([this,id,editor](EditorBridge *view) { FocusView(id,editor,view); });
        editor->setScrollObserver([this](EditorBridge *view) { SyncOtherGroup(view); });
        editor->setZoomObserver([this](EditorBridge *view) { SyncGroupZoom(view); });
        editor->setMap(documentMap_);
        editor->setSynchronization(sync_.vertical,sync_.horizontal,sync_.zoom);
        docs_[id] = editor;
        tabs_->AddPage(editor, "未命名", true);
        editor->SetDropTarget(new FileDrop(*this));
        BindNativeDrop(editor->primary());
        BindNativeDrop(editor->secondary());
        return id;
    }

void MainFrame::destroyEditor(int doc)  {
        PreviewTabMap();
        auto it = docs_.find(doc); if (it == docs_.end()) return;
        RemoveClone(doc);
        pendingSelection_[0] = pendingSelection_[0] == it->second ? nullptr : pendingSelection_[0];
        pendingSelection_[1] = pendingSelection_[1] == it->second ? nullptr : pendingSelection_[1];
        auto *book = BookOf(it->second);
        const int page = book->FindPage(it->second);
        if (page != wxNOT_FOUND) book->DeletePage(page);
        tabPins_->erase(it->second); tabColours_->erase(it->second); tabTitles_.erase(doc); tabDecorations_.erase(doc);
        docs_.erase(it);
        UpdateSplit();
    }

void MainFrame::showEditor(int doc)  {
        auto it = docs_.find(doc); if (it == docs_.end()) return;
        auto *window = PageInGroup(doc,tabs_);
        if (!window) { window = it->second; tabs_ = BookOf(window); }
        const int page = tabs_->FindPage(window);
        if (page != wxNOT_FOUND && tabs_->GetSelection() != page) tabs_->SetSelection(page);
        it->second->selectView(window == it->second ? it->second->primary() : it->second->secondary());
        SyncViewMenu(doc);
        it->second->focusEditor();
        ++tabChangeSerial_;
        RememberActiveTab();
        if (navigationDoc_ != doc) { navigationDirty_ = true; workspace_->invalidateSymbols(); }
    }

void MainFrame::setWindowTitle(const std::string &title)  {
        SetEditorTitle(ActiveDisk() ? W(ActiveDisk()->windowTitle()) : W(title));
    }

void MainFrame::setStatus(const std::string &text)  { SetStatusText(W(text)); }

void MainFrame::setTabTitle(int doc, const std::string &title)  {
        tabTitles_[doc] = W(title);
        for (auto *book : tabGroups_) if (auto *window = PageInGroup(doc,book)) {
            const int page = book->FindPage(window); if (page != wxNOT_FOUND) {
                book->SetPageText(page,compactTabCaption(W(title),app_.settings().tabCompactLength));
                book->SetPageToolTip(page,W(title));
            }
        }
        RefreshVerticalTabs();
    }

void MainFrame::setTabDecoration(int id,bool pinned,int color)  {
        wxWindow *window = docs_.count(id) ? static_cast<wxWindow *>(docs_.at(id)) :
            diskDocs_.count(id) ? static_cast<wxWindow *>(diskDocs_.at(id)) : nullptr;
        if (!window) return;
        tabDecorations_[id] = {pinned,color};
        for (auto *book : tabGroups_) if (auto *page = PageInGroup(id,book)) {
            (*tabPins_)[page] = pinned; (*tabColours_)[page] = {color,tabs_ == book};
        }
        RefreshVerticalTabs();
        for (auto *book : tabGroups_) if (auto *page = PageInGroup(id,book)) {
            book->SetPageBitmap(book->FindPage(page),wxNullBitmap); book->Refresh();
        }
    }

bool MainFrame::askDeleteFile(const std::string &path)  {
        return showNativeMessage(this,nativeMessage(app_.settings(),"DoDeleteOrNot","移入回收站",
            "将文件“$STR_REPLACE$”移入回收站并关闭此文件的所有视图？未保存的编辑将放弃。",
            0,&path),wxOK|wxCANCEL|wxICON_QUESTION) == wxID_OK;
    }

std::string MainFrame::promptOpenPath()  {
        const auto result = FileDialog({nativeCommandString(app_.settings(),CmdOpen,"打开文件"),{},{},"所有文件 (*.*)|*.*|文本文件 (*.txt)|*.txt"});
        return result.accepted && !result.paths.empty() ? result.paths.front() : std::string();
    }

std::vector<std::string> MainFrame::promptOpenPaths()  {
        auto result = FileDialog({nativeCommandString(app_.settings(),CmdOpen,"打开文件"),{},{},"所有文件 (*.*)|*.*|文本文件 (*.txt)|*.txt",false,true});
        return result.accepted ? result.paths : std::vector<std::string>{};
    }

WorkflowDialogResult MainFrame::FileDialog(WorkflowDialogRequest request) {
        return chooseWorkflowFile(this,std::move(request),app_.settings(),CurrentFilePath(),
            [this](const EditorSettings &settings) { return app_.setSettings(settings); },
            [this](const std::string &error) { alert(error); },fileDialogHandler_);
    }

std::string MainFrame::promptOpenSessionPath()  {
        const auto result = FileDialog({nativeCommandString(app_.settings(),CmdLoadSession,"载入会话"),{}, {},
            workflowFilter("会话",app_.settings().sessionExtension,".nss")});
        return result.accepted && !result.paths.empty() ? result.paths.front() : std::string();
    }

std::string MainFrame::promptSaveSessionPath(const std::string &suggested)  {
        const auto result = FileDialog({nativeCommandString(app_.settings(),CmdSaveSession,"保存会话"),{},suggested,
            workflowFilter("会话",app_.settings().sessionExtension,".nss"),true});
        return result.accepted && !result.paths.empty() ?
            workflowSavePath(result.paths.front(),app_.settings().sessionExtension,".nss") : std::string();
    }

std::string MainFrame::promptDirectory()  {
        return chooseNativeDirectory(this,app_.settings(),
            nativeMiscString(app_.settings(),"find-in-files-select-folder","选择搜索文件夹"));
    }

std::string MainFrame::promptEncoding(const std::string &initial,bool reload)  {
        return chooseTextEncoding(this,app_.settings(),initial,reload,reload ? CmdReopenEncoding : CmdEncodingChoose);
    }

std::string MainFrame::promptSavePath(const std::string &suggested)  {
        return promptSavePath(suggested,CmdSaveAs);
    }

std::string MainFrame::promptSavePath(const std::string &suggested,int command) {
        const auto fallback = command == CmdSaveCopy ? "保存副本" : command == CmdRenameFile ? "重命名文件" : "保存文件";
        const auto result = FileDialog({nativeCommandString(app_.settings(),command,fallback),{},suggested,"所有文件 (*.*)|*.*",true});
        return result.accepted && !result.paths.empty() ? result.paths.front() : std::string();
    }

bool MainFrame::promptRenameTab(const std::string &suggested,std::string &name) {
        return promptNativeTabName(this,app_.settings(),suggested,name);
    }

SaveChoice MainFrame::askSave(const std::string &name)  {
        const int result = askNativeDocumentSave(this,app_.settings(),name);
        return result==wxID_YES?SaveChoice::Save:result==wxID_NO?SaveChoice::Discard:SaveChoice::Cancel;
    }

SaveChoice MainFrame::askReloadDocument(const NativeMessage &message,const std::string &) {
        return showNativeMessage(this,message,wxYES_NO|wxICON_WARNING) == wxID_YES ?
            SaveChoice::Discard : SaveChoice::Cancel;
    }

bool MainFrame::askEncodingSave(const NativeMessage &message,const std::string &) {
        return showNativeMessage(this,message,wxYES_NO|wxICON_QUESTION) == wxID_YES;
    }

bool MainFrame::askEncodingLoss(const NativeMessage &message) {
        return showNativeMessage(this,message,wxYES_NO|wxICON_QUESTION) == wxID_YES;
    }

SaveAllChoice MainFrame::askSaveAll(size_t dirtyTabs)  {
        NativeMessageDialog dialog(this,W(dialogItem(app_.settings(),"DoSaveAll",1766,
            U(wxString::Format("是否保存全部 %zu 个已修改的标签？",dirtyTabs)))),
            W(dialogAttribute(app_.settings(),"DoSaveAll","title","全部保存")),wxYES_NO|wxCANCEL|wxICON_QUESTION);
        dialog.SetLayoutDirection(nativeInterfaceRightToLeft(app_.settings()) ? wxLayout_RightToLeft : wxLayout_LeftToRight);
        dialog.SetYesNoCancelLabels(W(dialogItem(app_.settings(),"DoSaveAll",6,"保存")),
            W(dialogItem(app_.settings(),"DoSaveAll",4,"保存并不再询问")),W(dialogItem(app_.settings(),"DoSaveAll",7,"取消")));
        const int result = dialog.ShowModal();
        return result == wxID_YES ? SaveAllChoice::Save :
            result == wxID_NO ? SaveAllChoice::SaveWithoutAsking : SaveAllChoice::Cancel;
    }

bool MainFrame::saveAllEditors()  {
        const auto documents = app_.documents();
        const auto dirty = [&](int id) {
            if (const auto found = diskDocs_.find(id);found != diskDocs_.end())
                return found->second->hasUnsavedChanges();
            return std::any_of(documents.begin(),documents.end(),[id](const auto &doc) {
                return doc.id == id && doc.modified;
            });
        };
        size_t dirtyTabs = 0;
        for (auto *book : tabGroups_) for (const int id : GroupOrder(book))
            if (dirty(id)) ++dirtyTabs;
        if (app_.confirmSaveAll(dirtyTabs,dirty(SelectedId()))) {
            const bool ordinarySaved = app_.saveAll(false);
            SaveDiskTabs(TabOrder(),0,ordinarySaved);
        }
        return true;
    }

void MainFrame::alert(const std::string &message)  {
        showNativeMessage(this,{"NotepadSharp",message,nativeInterfaceRightToLeft(app_.settings())});
    }

void MainFrame::alertMessage(const NativeMessage &message)  { showNativeMessage(this,message); }

void MainFrame::reviewCommandConfiguration(const std::string &path,const std::string &message)  {
        OpenInput(path);
        if (auto *disk = ActiveDisk(); disk && disk->path() == path) disk->setUserReadOnly(true);
        else for (const auto &doc : app_.documents())
            if (doc.path == path) app_.setUserReadOnly(doc.id,true);
        alert(message);
    }

void MainFrame::findFeedback(const std::string &message)  {
        if (incremental_ && incremental_->IsShown()) incremental_->Feedback(message);
        else if(search_) search_->SetFeedback(W(message)); else alert(message);
    }

int MainFrame::editorViewIndex(int doc) const  {
        const auto at = docs_.find(doc);
        return at != docs_.end() && at->second->activeView() == at->second->secondary() ? 1 : 0;
    }

void MainFrame::showIncrementalFind()  {
        incrementalDoc_ = SelectedId();
        std::string selected;
        if (auto *disk = ActiveDisk()) {
            incrementalOrigin_ = disk->selectionCaret();
            if (!disk->busy()) selected = SelectedText(disk->editor(),ResourceLimits::mib(app_.settings().resources.selectionTextMiB));
        } else if (docs_.count(incrementalDoc_)) {
            auto *view = docs_.at(incrementalDoc_)->activeView();
            incrementalOrigin_ = uint64_t(view->send(SCI_GETCURRENTPOS));
            selected = SelectedText(view,ResourceLimits::mib(app_.settings().resources.selectionTextMiB));
        }
        incremental_->Open(selected); Layout();
    }

void MainFrame::PerformDocumentSearch(const FindRequest &request) {
        if (auto *disk = ActiveDisk(); disk && request.action != FindAction::FindAllOpen &&
            request.action != FindAction::ReplaceAllOpen) disk->performFind(request);
        else app_.performFind(request);
    }

bool MainFrame::showFindDialog(const FindRequest &seed,bool replaceMode,const std::function<void(const FindRequest &)> &)  {
        search_->ShowFor(seed,replaceMode,[this](const FindRequest &request) { PerformDocumentSearch(request); }); return true;
    }

bool MainFrame::showFolderSearch(const FindRequest &seed,bool replaceMode)  {
        search_->ShowFolder(seed,replaceMode,false); return true;
    }

bool MainFrame::confirmReplaceAllOpen()  {
        const auto settings = app_.settings();
        NativeMessage message{nativeMiscString(settings,"replace-in-open-docs-confirm-title","确认全部文档替换"),
            nativeMiscString(settings,"replace-in-open-docs-confirm-message","是否替换所有打开文档中的全部匹配？"),
            nativeInterfaceRightToLeft(settings)};
        return showNativeMessage(this,message,wxOK|wxCANCEL|wxCANCEL_DEFAULT|wxICON_QUESTION) == wxID_OK;
    }

FolderRequest MainFrame::promptFolderSearch(const FindRequest &seed,bool replaceMode)  {
        return promptFolderRequest(this,seed,replaceMode,workspace_->folder());
    }

bool MainFrame::presentSearchResults(const std::string &summary,const std::vector<SearchResult> &rows,bool preview)  {
        activeResultFinder_ = results_;
        results_->setResults(summary,rows,preview); ShowResults(true);
        if (!preview && !rows.empty() && !app_.settings().findAlwaysVisible && search_) {
            search_->Hide(); results_->focusResults();
        }
        return true;
    }

bool MainFrame::presentResultSearchResults(const std::string &summary,const std::vector<SearchResult> &rows)  {
        if (discardResultSearch_) { discardResultSearch_ = false; return true; }
        auto *finder = pendingResultFinder_ ? pendingResultFinder_.get() : CreateResultFinder();
        pendingResultFinder_ = nullptr;
        finder->setResults(summary,rows,false);
        projectManager_.GetPane(finder).Show(); projectManager_.Update();
        activeResultFinder_ = finder; finder->focusResults();
        return true;
    }

SearchResultsPanel *MainFrame::CreateResultFinder() {
        auto live = std::make_shared<wxWeakRef<SearchResultsPanel>>();
        auto *finder = new SearchResultsPanel(contentPanel_,
            [this](const SearchResult &hit) { app_.selectSearchResult(hit); },
            [](const std::vector<size_t> &) {},
            [this] { app_.cancelBackground(); },
            [this,live] { if (*live) RemoveResultFinder(live->get()); });
        *live = finder;
        finder->setVolatile(true);
        finder->setOpenPaths([this](const auto &paths) { for (const auto &path : paths) OpenInput(path); });
        finder->SetName("independent_search_results");
        finder->setSettings(app_.settings());
        finder->resultControl()->SetLayoutDirection(results_->resultControl()->GetLayoutDirection());
        finder->setFindInResults([this,live](const auto &) { if (*live) ShowFindInResults(live->get()); });
        finder->resultControl()->Bind(wxEVT_SET_FOCUS,[this,live](wxFocusEvent &e) {
            if (*live) activeResultFinder_ = live->get(); e.Skip();
        });
        resultFinders_.push_back(finder);
        projectManager_.AddPane(finder,wxAuiPaneInfo()
            .Name(wxString::Format("result-finder-%llu",static_cast<unsigned long long>(++resultFinderSerial_)))
            .Caption(W(nativeMiscString(app_.settings(),"find-result-caption","搜索结果")))
            .Bottom().Layer(1).Position(resultFinders_.size()-1)
            .BestSize(FromDIP(wxSize(700,240))).MinSize(FromDIP(wxSize(250,100)))
            .CloseButton(true).Floatable(true).Movable(true));
        projectManager_.Update();
        return finder;
    }

void MainFrame::RemoveResultFinder(SearchResultsPanel *finder) {
        const auto found = std::find(resultFinders_.begin(),resultFinders_.end(),finder);
        if (found == resultFinders_.end()) return;
        if (pendingResultFinder_ == finder) {
            app_.cancelBackground(); pendingResultFinder_ = nullptr; discardResultSearch_ = true;
        }
        if (activeResultFinder_ == finder) activeResultFinder_ = results_;
        resultFinders_.erase(found);
        projectManager_.DetachPane(finder); projectManager_.Update(); finder->Destroy();
    }

void MainFrame::ShowFindInResults(SearchResultsPanel *source) {
        if (!source) return;
        resultSearchSources_ = source->sourceFiles();
        if (resultSearchSources_.empty()) { setStatus("搜索结果没有可供再次搜索的源文档。"); return; }
        if (!resultFind_) resultFind_ = new FindInResultsDialog(this,[this](const FindRequest &query,bool lines) {
            if (app_.backgroundBusy()) { setStatus("已有后台任务，请先取消并等待结束。"); return; }
            discardResultSearch_ = false;
            auto *destination = CreateResultFinder(); pendingResultFinder_ = destination;
            app_.beginResultSearch(resultSearchSources_,query,lines);
            if (!app_.backgroundBusy()) {
                pendingResultFinder_ = nullptr; RemoveResultFinder(destination);
            }
        });
        resultFind_->Configure(app_.settings()); resultFind_->SearchModal();
    }

bool MainFrame::navigateSearchResults(bool forward)  {
        return (activeResultFinder_ ? activeResultFinder_.get() : results_)->navigateNext(forward);
    }

void MainFrame::searchProgress(const std::string &message,bool busy)  {
        if (pendingResultFinder_) pendingResultFinder_->setProgress(message,busy);
        else {
            results_->setProgress(message,busy);
            if (busy) ShowResults(true);
        }
    }

void MainFrame::invalidateSearchResults()  {
        if (results_) results_->invalidate();
        for (auto *finder : resultFinders_) finder->invalidate();
    }

int MainFrame::promptGoto(int currentLine,int lineCount)  { return promptNumber("转到行",currentLine,lineCount); }

GoToRequest MainFrame::promptGotoPosition(uint64_t currentLine,uint64_t lines,uint64_t currentOffset,uint64_t length)  {
        GoToDialog dialog(this,currentLine,lines,currentOffset,length,app_.settings(),app_.gotoOffsetMode());
        dialog.ShowModal(); app_.rememberGotoOffsetMode(dialog.offsetMode());
        return dialog.request();
    }

std::string MainFrame::promptText(const std::string &title,const std::string &initial)  {
        LanguageWindow<wxTextEntryDialog> dialog(this,W(title),"NotepadSharp",W(initial));
        dialog.SetLayoutDirection(GetLayoutDirection());
        return dialog.ShowModal() == wxID_OK ? U(dialog.GetValue()) : std::string();
    }

void MainFrame::promptMacroSave(
        const std::function<bool(const std::string &,const std::string &,std::string &)> &save) {
        ShortcutSaveDialog dialog(this,app_.settings(),[&](const std::string &name,const std::string &key,std::string &error) {
            if (!key.empty()) {
                wxAcceleratorEntry entry;
                if (!shortcutEntry(W(key),wxID_ANY,entry)) { error = "快捷键格式无效。"; return false; }
            }
            return save(name,key,error);
        },[this](const std::string &key) {
            if (key.empty()) return wxString();
            auto candidate = app_.settings();
            ImportedShortcut binding; binding.macro = "当前宏"; binding.keys = {key};
            ShortcutCommand command{3900,"当前宏","",candidate.importedShortcuts.size()};
            candidate.importedShortcuts.push_back(std::move(binding));
            auto commands = shortcutCommands_; commands.push_back(std::move(command));
            return shortcutConflictText(commands,candidate,3900);
        },"保存当前宏");
        dialog.SetName("macro_save");
        dialog.ShowModal();
    }

int MainFrame::chooseItem(const std::string &title,const std::vector<std::string> &items)  {
        wxArrayString choices; for (const auto &item : items) choices.Add(W(item));
        LanguageWindow<wxSingleChoiceDialog> dialog(this,W(title),"NotepadSharp",choices);
        dialog.SetLayoutDirection(GetLayoutDirection());
        return dialog.ShowModal() == wxID_OK ? dialog.GetSelection() : -1;
    }

ColumnRequest MainFrame::promptColumn()  {
        ColumnDialog dialog(this,app_.settings());
        const auto action = dialog.ShowModal();
        app_.rememberColumnEditor(dialog.state());
        return action == wxID_OK ? dialog.result() : ColumnRequest{};
    }

std::string MainFrame::clipboardText()  {
        if (!wxTheClipboard->Open()) return {};
        wxTextDataObject data; const bool read = wxTheClipboard->GetData(data);
        wxTheClipboard->Close(); return read ? U(data.GetText()) : std::string();
    }

int MainFrame::promptNumber(const std::string &title,int initial,int maximum)  {
        LanguageWindow<wxNumberEntryDialog> dialog(this,W(title+" (1-"+std::to_string(maximum)+")"),"行号：",W(title),initial,1,std::max(1,maximum));
        return dialog.ShowModal()==wxID_OK?static_cast<int>(dialog.GetValue()):0;
    }

std::string MainFrame::monoFont() const  { return "JetBrains Mono"; }

int MainFrame::defaultEol() const  {
#ifdef _WIN32
        return SC_EOL_CRLF;
#else
        return SC_EOL_LF;
#endif
    }

std::string MainFrame::stateDirectory() const  { return stateDirectory_.empty() ? U(wxStandardPaths::Get().GetUserConfigDir()+"/NotepadSharp") : stateDirectory_; }

bool MainFrame::askReloadExternal(const std::string &message) {
        return askReloadExternal(nativeMessage(app_.settings(),"DoReloadOrNotAndLooseChange",
            "磁盘文件已变化",message),true);
    }

bool MainFrame::askReloadExternal(const NativeMessage &message,bool dirty) {
        return showNativeMessage(this,message,wxYES_NO|
            (dirty ? wxICON_WARNING|wxNO_DEFAULT : wxICON_QUESTION|wxYES_DEFAULT)) == wxID_YES;
    }

bool MainFrame::askKeepExternalFile(const NativeMessage &message) {
        return showNativeMessage(this,message,wxYES_NO|wxICON_QUESTION|wxYES_DEFAULT) == wxID_YES;
    }

bool MainFrame::askKeepAbsentSessionFiles(const std::string &path,bool manual)  {
        const std::string note = manual ? "\n拒绝保留或以后关闭这些标签，不会修改手动保存的会话文件。" :
            "\n拒绝保留或以后关闭这些标签，会在退出时从自动保存的会话中移除。";
        return showNativeMessage(this,nativeMessage(app_.settings(),
            manual ? "FileInaccessibleUserSession" : "FileInaccessibleDefaultSessionXml",
            "会话文件无法访问","会话中的部分文件暂时无法访问。是否为它们保留空白、只读标签？"
            "\n文件重新出现时可重新载入。\n$STR_REPLACE$"+note,0,&path),
            wxYES_NO|wxICON_QUESTION|wxYES_DEFAULT) == wxID_YES;
    }

bool MainFrame::askOverwriteExternal(const std::string &message) {
        return askOverwriteExternal(nativeMessage(app_.settings(),"ConfirmOverwriteExternal","确认覆盖外部修改",message));
    }

bool MainFrame::askOverwriteExternal(const NativeMessage &message) {
        return showNativeMessage(this,message,wxYES_NO|wxICON_WARNING|wxNO_DEFAULT) == wxID_YES;
    }

void MainFrame::setFullScreen(bool enabled)  { ShowFullScreen(enabled); }

void MainFrame::showCharacterPanel()  {
        characterPanel_->refresh(); ToggleUtilityPane(characterPanel_); UpdateViewMenu();
    }

void MainFrame::showClipboardHistory()  {
        clipboardPanel_->capture(); ToggleUtilityPane(clipboardPanel_); UpdateViewMenu();
    }

void MainFrame::toggleDistractionFree()  {
        if (postIt_) togglePostIt();
        if (!distractionFree_ && IsFullScreen()) {
            setStatus("请先退出全屏，再进入专注模式。"); return;
        }
        if (!distractionFree_) {
            beforeDistraction_.perspective = projectManager_.SavePerspective();
            beforeDistraction_.sidebar = workspace_->IsShown();
            beforeDistraction_.results = resultsSplitter_->IsSplit();
            beforeDistraction_.incremental = incremental_->IsShown();
            beforeDistraction_.toolbar = toolbar_->IsShown(); beforeDistraction_.status = status_->IsShown();
            beforeDistraction_.sash = viewSplitter_->GetSashPosition();
            beforeDistraction_.margins.clear();
            for (auto *view : AllEditorControls())
                beforeDistraction_.margins[view] = {view->send(SCI_GETMARGINLEFT),view->send(SCI_GETMARGINRIGHT)};
            distractionFree_ = true;
            if (viewSplitter_->IsSplit()) viewSplitter_->Unsplit(tabContainers_[tabs_ == tabGroups_[0] ? 1 : 0]);
            for (auto &pane : projectManager_.GetAllPanes()) if (pane.name != "editor") pane.Hide();
            projectManager_.Update();
            workspace_->Hide(); ShowResults(false); incremental_->Hide(); toolbar_->Hide(); status_->Hide();
            UpdateTabVisibility(); ShowFullScreen(true); restoreView_->Show(); Layout();
            UpdateDistractionPadding();
        } else {
            distractionFree_ = false; ShowFullScreen(false); restoreView_->Hide();
            toolbar_->Show(beforeDistraction_.toolbar); status_->Show(beforeDistraction_.status);
            UpdateTabVisibility();
            projectManager_.LoadPerspective(beforeDistraction_.perspective,true);
            workspace_->Show(beforeDistraction_.sidebar); ShowResults(beforeDistraction_.results);
            incremental_->Show(beforeDistraction_.incremental);
            UpdateSplit();
            if (viewSplitter_->IsSplit()) viewSplitter_->SetSashPosition(beforeDistraction_.sash);
            for (auto *view : AllEditorControls()) {
                const auto saved = beforeDistraction_.margins.find(view);
                const auto settings = app_.settings();
                view->send(SCI_SETMARGINLEFT,0,saved == beforeDistraction_.margins.end() ? settings.paddingLeft : saved->second.first);
                view->send(SCI_SETMARGINRIGHT,0,saved == beforeDistraction_.margins.end() ? settings.paddingRight : saved->second.second);
            }
            Layout(); ActivateSelected();
        }
        UpdateViewMenu();
    }

void MainFrame::togglePostIt()  {
        if (distractionFree_) toggleDistractionFree();
        if (!postIt_) {
            beforePostIt_.style = GetWindowStyleFlag(); beforePostIt_.menu = wxFrame::GetMenuBar();
            beforePostIt_.toolbar = toolbar_->IsShown(); beforePostIt_.status = status_->IsShown();
            beforePostIt_.rect = GetRect();
            postIt_ = true;
            toolbar_->Hide(); status_->Hide();
            UpdateTabVisibility();
            SetMenuBar(nullptr);
            SetWindowStyleFlag((beforePostIt_.style & ~(wxCAPTION|wxSYSTEM_MENU|wxMINIMIZE_BOX|wxMAXIMIZE_BOX|wxCLOSE_BOX|wxRESIZE_BORDER)) |
                wxBORDER_NONE|wxSTAY_ON_TOP);
            SetSize(beforePostIt_.rect); restoreView_->Show();
        } else {
            postIt_ = false;
            SetWindowStyleFlag(beforePostIt_.style);
            SetMenuBar(beforePostIt_.menu); beforePostIt_.menu = nullptr;
            toolbar_->Show(beforePostIt_.toolbar); status_->Show(beforePostIt_.status);
            UpdateTabVisibility();
            restoreView_->Hide();
        }
        Layout(); UpdateViewMenu();
    }

void MainFrame::setAlwaysOnTop(bool enabled)  { SetWindowStyleFlag(enabled ? GetWindowStyleFlag()|wxSTAY_ON_TOP : GetWindowStyleFlag()&~wxSTAY_ON_TOP); }

void MainFrame::quit()  {
        if (closing_ || preparingClose_ || emptyQuitQueued_) return;
        if (!tabGroupBusy_) {
#if defined(__WXMSW__) && wxUSE_TASKBARICON
            exiting_ = true;
#endif
            Close(); return;
        }
        emptyQuitQueued_ = true;
        CallAfter([this] {
            emptyQuitQueued_ = false;
            if (!closing_ && !preparingClose_) quit();
        });
    }

bool MainFrame::IsClosing() const { return closing_; }

void MainFrame::OpenInput(const std::string &path,uint64_t line ,uint64_t column ) {
        if (sessionIOBusy_) return;
        std::error_code ec;
        if (std::filesystem::is_directory(std::filesystem::u8path(path),ec)) {
            workspace_->setFolder(path); ShowWorkspace(true); ApplyViews(); Layout();
        } else {
            // Resolve already-open tabs before applying a changed paging threshold.
            app_.openPath(path);
            if (!line) return;
            auto *disk = ActiveDisk();
            const auto current = disk ? disk->input() : app_.documentPath(app_.activeDocument());
            if (current != path && !std::filesystem::equivalent(std::filesystem::u8path(current),
                std::filesystem::u8path(path),ec)) return;
            if (disk) disk->gotoLine(line,column);
            else app_.gotoLine(line,column);
        }
    }

OpenRoute MainFrame::routeOpen(const std::string &path,bool interactive) {
        const auto settings = app_.settings();
        if (matchesWorkflowExtension(path,settings.sessionExtension)) {
            if (!app_.loadSession(path)) alert("无法读取会话文件，当前文档保持不变。");
            return OpenRoute::Handled;
        }
        if (matchesWorkflowExtension(path,settings.workspaceExtension)) {
            if (ActiveProjectPanel()->loadWorkspace(path)) {
                PersistProjectPanel(activeProjectPanel_); ShowProjectPanel(activeProjectPanel_);
            }
            return OpenRoute::Handled;
        }
        for (const auto &[id,frame] : diskDocs_) {
            std::error_code ec;
            if (frame->path() == path || (std::filesystem::equivalent(std::filesystem::u8path(frame->path()),
                std::filesystem::u8path(path),ec) && !ec)) { SelectDocument(id); return OpenRoute::Handled; }
        }
        const auto limit = app_.ordinaryOpenLimit();
        if (!needsDiskDocument(path,limit)) return OpenRoute::Ordinary;
        std::error_code ec;
        const auto size = std::filesystem::file_size(std::filesystem::u8path(path),ec);
        int mode = 0;
        // Session recovery and headless operations must never wait for a choice.
        if (interactive && settings.askLargeFileMode && !initializing_ && !startupAutomation_ &&
            !app_.macroPlaying() && !ec && size > limit && size < 1024ull*1024*1024) {
            wxArrayString choices;
            choices.Add("分页编辑"); choices.Add("分页只读"); choices.Add("十六进制编辑");
            if (size <= App::fullTextLimit) choices.Add("普通文本（整文件载入，内存占用较高）");
            const auto name = W(std::filesystem::u8path(path).filename().u8string());
            auto message = name + wxString::Format("\n%.2f MiB，超过自动分页阈值 %d MiB。",
                double(size)/(1024*1024),settings.resources.ordinaryOpenMiB);
            if (size > App::fullTextLimit) message += "\n超过 128 MiB 的文件仅支持分页或十六进制。";
            wxSingleChoiceDialog dialog(this,message,"选择大文件打开方式",choices);
            dialog.SetSelection(0);
            if (dialog.ShowModal() != wxID_OK) return OpenRoute::Cancelled;
            mode = dialog.GetSelection();
            if (mode == 3 && size <= App::fullTextLimit) return OpenRoute::FullText;
        }
        auto *disk = OpenDiskEditor(path,mode == 2);
        if (mode == 1) disk->setUserReadOnly(true);
        return OpenRoute::Handled;
    }

bool MainFrame::hasSpecialEditors() const  { return !diskDocs_.empty(); }

std::vector<DocumentInfo> MainFrame::specialDocuments() const {
        std::vector<DocumentInfo> result;
        for (const auto &[id,frame] : diskDocs_) if (!frame->IsBeingDeleted())
            result.push_back({id,frame->bufferName(),frame->path(),{},frame->hasUnsavedChanges(),frame->pinned(),frame->tabColor()});
        return result;
    }

bool MainFrame::restorePagedVersion(const VersionHistory &store,const HistoryEntry &entry,std::string &error)  {
        std::unique_ptr<DiskDocument> restored;
        const auto target = (std::filesystem::u8path(DiskCacheRoot())/
            ("恢复副本-"+entry.id+"-"+std::filesystem::u8path(entry.source).filename().u8string())).u8string();
        if (!sessionIO("恢复完整历史版本",[&](DiskDocument::Progress &progress,std::string &failure) {
            restored = DiskDocument::create(target,DiskCacheRoot(),progress,failure);
            if (!restored) return false;
            const auto codec = entry.recovery && !entry.raw ? "UTF-8" : entry.encoding;
            if (!restored->rewrite([&](const FileByteSink &sink,std::string &problem) {
                HistoryEntry parsed;
                return store.stream(entry.id,parsed,[&](const char *bytes,size_t count) {
                    if (progress.cancel) { problem = "已取消版本恢复。"; return false; }
                    progress.bytes += count; return sink(bytes,count);
                },problem);
            },progress,failure,codec)) return false;
            if (codec != entry.encoding && !restored->convertEncoding(entry.encoding,progress,failure)) return false;
            return true;
        },error)) return false;
        const auto manifest = restored->manifest();
        restored->retainRecovery(); restored.reset();
        OpenDiskEditor(manifest,false,true);
        return true;
    }

bool MainFrame::openSpecialResult(const SearchResult &hit)  {
        for (const auto &[id,frame] : diskDocs_) {
            const auto current = frame->document() ? frame->document()->path() : frame->input();
            std::error_code ec;
            if (std::filesystem::equivalent(std::filesystem::u8path(current),std::filesystem::u8path(hit.path),ec) && !ec) {
                SelectDocument(id); frame->gotoResult(hit); return true;
            }
        }
        if (!needsDiskDocument(hit.path,app_.ordinaryOpenLimit())) return false;
        for (const auto &doc : app_.documents()) {
            std::error_code ec;
            if (!doc.path.empty() && (doc.path == hit.path || std::filesystem::equivalent(
                std::filesystem::u8path(doc.path),std::filesystem::u8path(hit.path),ec))) return false;
        }
        OpenDiskEditor(hit.path,false)->gotoResult(hit); return true;
    }

bool MainFrame::collectFolderSnapshots(const FolderRequest &request,std::vector<FolderSnapshot> &snapshots,std::string &error)  {
        for (const auto &[id,frame] : diskDocs_) {
            const auto path = frame->document() ? frame->document()->path() : frame->input();
            if (!folderContainsPath(request,path)) continue;
            for (const auto &existing : snapshots) {
                std::error_code ec;
                if (existing.path == path || (std::filesystem::equivalent(std::filesystem::u8path(existing.path),
                    std::filesystem::u8path(path),ec) && !ec)) {
                    error = "同一文件同时存在多个独立编辑副本，请保留一个编辑窗口后搜索：\n"+path; return false;
                }
            }
            FolderSnapshot snapshot;
            if (!frame->captureFolderSnapshot(snapshot,error)) return false;
            snapshots.push_back(std::move(snapshot));
        }
        return true;
    }

std::string MainFrame::folderSnapshotDirectory() const  { return DiskCacheRoot(); }

std::function<void()> MainFrame::captureEditorSelection()  {
        const auto selected = SelectedId(); auto *group = tabs_;
        return [this,selected,group] { tabs_ = group; SelectDocument(selected); };
    }

std::vector<std::vector<std::string>> MainFrame::projectSearchRoots() const  {
        std::vector<std::vector<std::string>> roots;
        for (const auto *panel : projectPanels_) roots.push_back(panel->workspace().searchRoots());
        return roots;
    }

bool MainFrame::replaceSpecialOpen(const FindRequest &query,std::string &error)  {
        const auto limits = app_.settings().resources;
        std::vector<FolderReplacement> files;
        for (const auto &[id,frame] : diskDocs_) {
            if (!frame->document() || frame->document()->binary() || frame->editor()->send(SCI_GETREADONLY)) continue;
            FolderSnapshot snapshot;
            if (!frame->captureFolderSnapshot(snapshot,error)) return false;
            FolderReplacement replacement; replacement.path = snapshot.path;
            replacement.diskVersion = snapshot.diskVersion;
            replacement.spool = std::make_shared<FolderReplacement::Preview>();
            auto output = sessionIO("替换分页文档",[&](DiskDocument::Progress &progress,std::string &failure) {
                auto copy = snapshot.disk->snapshot(failure);
                if (!copy) return false;
                DiskDocument::SearchOptions options; options.regex = query.regex; options.matchCase = query.matchCase;
                options.wholeWord = query.wholeWord; options.dotAll = query.dotMatchesNewline;
                options.extended = query.extended; options.unicode = query.unicode; options.wrap = true;
                options.maxMatches = limits.searchReplacements;
                options.growthLimit = ResourceLimits::mib(limits.searchGrowthMiB);
                options.memoryLimit = ResourceLimits::mib(limits.searchMemoryMiB);
                options.timeLimit = limits.searchTimeMs;
                uint64_t count = 0;
                if (!copy->replaceText(query.find,query.replace,options,count,progress,failure)) return false;
                if (count) replacement.spool->document = std::move(copy);
                return true;
            },error);
            if (!output) return false;
            if (replacement.spool->document) files.push_back(std::move(replacement));
        }
        size_t buffers = 0;
        return applyFolderSnapshots(files,buffers,error);
    }

bool MainFrame::appendSpecialSearchResults(const FindRequest &query,std::vector<SearchResult> &hits,size_t limit,std::string &error)  {
        const auto limits = app_.settings().resources;
        std::vector<FolderSnapshot> snapshots;
        for (int id : TabOrder()) if (diskDocs_.count(id)) {
            auto *disk = diskDocs_.at(id);
            if (disk->document() && disk->document()->binary()) continue;
            FolderSnapshot snapshot;
            if (!disk->captureFolderSnapshot(snapshot,error)) return false;
            snapshots.push_back(std::move(snapshot));
        }
        if (snapshots.empty()) return true;
        return sessionIO("搜索所有打开文档",[&](DiskDocument::Progress &progress,std::string &failure) {
            for (const auto &snapshot : snapshots) {
                const auto &document = *snapshot.disk;
                if (!document.scanSearch(query,false,[&](const auto &match,const auto &) {
                    if (hits.size() >= limit) { failure = "搜索结果超过当前条数预算，请提高预算后重试。"; return false; }
                    DiskDocument::Location location;
                    if (!document.location(match.begin,location,progress,failure)) return false;
                    SearchResult hit; hit.start = match.begin; hit.end = match.end;
                    hit.path = snapshot.path; hit.label = snapshot.path;
                    hit.line = location.line; hit.column = location.column;
                    hit.rawOffsets = true; hit.diskVersion = snapshot.diskVersion; hit.encoding = document.encoding();
                    if (!searchSnippet(hit,document,match.begin,failure)) return false;
                    hits.push_back(std::move(hit));
                    return true;
                },progress,failure,ResourceLimits::mib(limits.searchMemoryMiB),0,false,
                    limits.searchTimeMs) || !failure.empty()) return false;
            }
            return true;
        },error);
    }

bool MainFrame::applyFolderSnapshots(std::vector<FolderReplacement> &files,size_t &buffers,std::string &error,
        bool saveFiles )  {
        if (saveFiles && app_.savingForbidden()) { error = "此实例启动时禁止保存，文件替换未执行。"; return false; }
        struct BusyGuard {
            bool &value; bool previous;
            ~BusyGuard() { value = previous; }
        } guard{sessionIOBusy_,sessionIOBusy_};
        std::unique_ptr<wxWindowDisabler> disable;
        if (saveFiles) {
            sessionIOBusy_ = true;
            disable = std::make_unique<wxWindowDisabler>();
        }
        struct Pending { size_t index; DiskEditorFrame *frame; std::unique_ptr<DiskDocument::Adoption> prepared; };
        std::vector<Pending> pending;
        for (size_t index = 0;index < files.size();++index) {
            const auto &file = files[index];
            DiskEditorFrame *target = nullptr;
            for (const auto &[id,frame] : diskDocs_) {
                const auto current = frame->document() ? frame->document()->path() : frame->input();
                std::error_code ec;
                if (current == file.path || (std::filesystem::equivalent(std::filesystem::u8path(current),
                    std::filesystem::u8path(file.path),ec) && !ec)) { target = frame; break; }
            }
            if (target && file.doc) { error = "替换目标同时存在普通和分页编辑副本，请重新预览：\n"+file.path; return false; }
            if (!target && !file.diskVersion.empty()) { error = "分页源窗口已关闭，请重新预览：\n"+file.path; return false; }
            if (!target) continue;
            auto prepared = target->prepareFolderSnapshot(file,error);
            if (!prepared) return false;
            pending.push_back({index,target,std::move(prepared)});
        }
        // All versions and output files are ready before publishing any editor changes.
        for (auto &item : pending) {
            if (!item.frame->applyFolderSnapshot(*item.prepared,error)) {
                error += "\n已应用 "+std::to_string(buffers)+" 个分页文档，可在各窗口撤销。"; return false;
            }
            ++buffers;
            if (saveFiles) {
                // Use the existing paged save path: it owns worker exclusion,
                // encoding, source validation, backup, save point and UI refresh.
                // A nested yield may not dispatch timer messages. Drain the
                // paged editor's worker directly while the windows are disabled.
                const auto pollEditor = [&] {
                    item.frame->poll();
                    wxYieldIfNeeded();
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                };
                while (item.frame->busy()) pollEditor();
                bool finished = false,saved = false;
                item.frame->save(false,[&](bool result) { saved = result; finished = true; });
                while (!finished) pollEditor();
                if (!saved) {
                    error = "分页文件替换结果未能保存，编辑器内容保留并可撤销：\n"+item.frame->path();
                    return false;
                }
            }
        }
        for (auto it = pending.rbegin();it != pending.rend();++it) files.erase(files.begin()+it->index);
        return true;
    }

 std::string MainFrame::SelectedText(EditorBridge *view,uint64_t budget) {
        const auto a = view->send(SCI_GETSELECTIONSTART),b = view->send(SCI_GETSELECTIONEND);
        if (uint64_t(b-a) > budget || b == a) return {};
        std::string text(size_t(b-a)+1,0);
        Sci_TextRangeFull range{{a,b},text.data()};
        view->send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range)); text.resize(size_t(b-a)); return text;
    }

void MainFrame::CloseIncremental() {
        incrementalTimer_.Stop(); incrementalPending_ = incrementalRunning_ = false;
        incremental_->Close();
        if (auto *disk = ActiveDisk()) { disk->clearIncrementalMarks(); if (!disk->busy()) disk->focusEditor(); }
        else { app_.clearIncrementalMarks(); if (docs_.count(SelectedId())) docs_.at(SelectedId())->focusEditor(); }
        Layout();
    }

void MainFrame::QueueIncremental(const FindRequest &query,int direction) {
        if (SelectedId() != incrementalDoc_) {
            incrementalDoc_ = SelectedId();
            incrementalOrigin_ = ActiveDisk() ? ActiveDisk()->selectionCaret() :
                docs_.count(incrementalDoc_) ? uint64_t(docs_.at(incrementalDoc_)->send(SCI_GETCURRENTPOS)) : 0;
        }
        incrementalRequest_ = query; incrementalFrom_ = incrementalOrigin_;
        if (direction) {
            if (auto *disk = ActiveDisk()) {
                incrementalFrom_ = direction < 0 ? (disk->selectionRange().begin ? disk->selectionRange().begin-1 : disk->document()->size()) :
                    disk->selectionRange().end;
            } else if (docs_.count(incrementalDoc_)) {
                auto *view = docs_.at(incrementalDoc_)->activeView();
                const auto begin = view->send(SCI_GETSELECTIONSTART);
                incrementalFrom_ = direction < 0 ? uint64_t(begin ? begin-1 : view->send(SCI_GETLENGTH)) :
                    uint64_t(view->send(SCI_GETSELECTIONEND));
            }
        }
        incrementalPending_ = true; DispatchIncremental();
    }

void MainFrame::DispatchIncremental() {
        if (!incremental_->IsShown() || incrementalDoc_ != SelectedId()) {
            incrementalPending_ = incrementalRunning_ = false; return;
        }
        if (auto *disk = ActiveDisk()) {
            if (disk->busy()) { incrementalTimer_.StartOnce(100); return; }
            if (incrementalRunning_) {
                incrementalRunning_ = false; incremental_->Feedback(U(disk->statusText())); incremental_->FocusInput();
            }
            if (incrementalPending_) {
                incrementalPending_ = false;
                disk->incrementalFind(incrementalRequest_,incrementalFrom_,incremental_->highlight(),incremental_->count());
                incrementalRunning_ = disk->busy();
                if (incrementalRunning_) incrementalTimer_.StartOnce(100);
            }
        } else if (incrementalPending_) {
            incrementalPending_ = false;
            app_.incrementalFind(incrementalRequest_,intptr_t(incrementalFrom_),incremental_->highlight(),incremental_->count());
            incremental_->FocusInput();
        }
    }

std::vector<PagedSession> MainFrame::pagedSessions(bool snapshot)  {
        std::vector<PagedSession> states;
        auto order = TabOrder();
        if (!snapshot) {
            const auto documents = app_.documents();
            order.erase(std::remove_if(order.begin(),order.end(),[&](int id) {
                const auto doc = std::find_if(documents.begin(),documents.end(),[&](const auto &d) { return d.id == id; });
                return doc != documents.end() && doc->path.empty();
            }),order.end());
        }
        for (size_t index = 0;index < order.size();++index) if (diskDocs_.count(order[index])) {
            auto *frame = diskDocs_.at(order[index]);
            if (!frame->IsBeingDeleted()) {
                auto state = frame->sessionState(snapshot);
                state.tabIndex = static_cast<int>(index);
                state.selected = frame == (preparingClose_ ? closeSelection_ : SelectedPage());
                state.tabs = Placement(order[index],snapshot);
                state.horizontal = dualHorizontal_;
                state.synchronization = sync_; state.syncScroll = sync_.vertical;
                if (!state.path.empty() || (snapshot && !state.bufferName.empty())) states.push_back(state);
            }
        }
        return states;
    }

bool MainFrame::capturePagedArchive(std::vector<PagedSession> &states,std::string &error)  {
        states = pagedSessions(true);
        size_t index = 0;
        for (int id : TabOrder()) if (diskDocs_.count(id)) {
            auto *frame = diskDocs_.at(id);
            FolderSnapshot snapshot;
            if (!frame->captureFolderSnapshot(snapshot,error)) return false;
            auto state = frame->sessionState(true);
            state.tabIndex = states.at(index).tabIndex; state.selected = states.at(index).selected;
            state.archiveSource = std::move(snapshot.disk);
            states.at(index++) = std::move(state);
        }
        return true;
    }

bool MainFrame::sessionIO(const std::string &title,const std::function<bool(DiskDocument::Progress &,std::string &)> &work,
                   std::string &error)  {
        sessionIOBusy_ = true;
        wxProgressDialog dialog(W(title),"正在处理…",100,this,wxPD_APP_MODAL|wxPD_CAN_ABORT|wxPD_ELAPSED_TIME);
        DiskDocument::Progress progress;
        std::atomic<bool> done{false}; bool success = false;
        std::thread worker([&] {
            try { success = work(progress,error); }
            catch (const std::exception &e) { error = e.what(); }
            catch (...) { error = "后台任务失败。"; }
            done.store(true);
        });
        auto updated = std::chrono::steady_clock::now();
        while (!done.load()) {
            const auto now = std::chrono::steady_clock::now();
            if (now-updated >= std::chrono::milliseconds(40)) {
                if (!dialog.Pulse(wxString::Format("已处理 %.1f MiB",double(progress.bytes.load())/1048576)))
                    progress.cancel = true;
                updated = now;
            }
            wxYieldIfNeeded(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        worker.join(); sessionIOBusy_ = false;
        return success && !progress.cancel;
    }

bool MainFrame::prepareSessionReplacement()  {
        sessionIOBusy_ = true;
        wxWindowDisabler disable;
        std::vector<DiskEditorFrame *> frames;
        for (const auto &[id,frame] : diskDocs_)
            if (!frame->IsBeingDeleted()) frames.push_back(frame);
        for (auto *frame : frames) {
            bool done = false,accepted = false;
            frame->prepareShutdown([&](bool result) { accepted = result; done = true; });
            while (!done) { wxYieldIfNeeded(); std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
            if (!accepted) { cancelSessionReplacement(); return false; }
        }
        return true;
    }

void MainFrame::cancelSessionReplacement()  {
        for (const auto &[id,frame] : diskDocs_)
            if (!frame->IsBeingDeleted()) frame->cancelShutdown();
        sessionIOBusy_ = false;
    }

void MainFrame::finishSessionReplacement(const std::vector<PagedSession> &states)  {
        std::vector<DiskEditorFrame *> frames;
        for (const auto &[id,frame] : diskDocs_)
            if (!frame->IsBeingDeleted()) frames.push_back(frame);
        for (auto *frame : frames) {
            const auto *doc = frame->document();
            const bool retain = doc && std::any_of(states.begin(),states.end(),[&](const PagedSession &state) {
                return state.recovery == doc->manifest();
            });
            frame->detachSession(retain); RemoveDisk(frame);
        }
        sessionIOBusy_ = false;
    }

void MainFrame::restorePagedSessions(const std::vector<PagedSession> &states)  {
        auto *selected = SelectedPage();
        restoringTabs_ = true;
        if (!states.empty()) sync_ = states.front().synchronization;
        for (const auto &state : states) {
            std::error_code ec;
            const bool recovery = !state.recovery.empty() &&
                std::filesystem::is_regular_file(std::filesystem::u8path(state.recovery),ec);
            if (!recovery && !std::filesystem::is_regular_file(std::filesystem::u8path(state.path),ec)) continue;
            auto *frame = OpenDiskEditor(recovery ? state.recovery : state.path,state.views[0].hex,recovery);
            const int id = IdOf(frame);
            RestorePlacement(id,state.tabs,state.dual,state.horizontal);
            frame->restoreSession(state);
            if (!state.tabs.present && state.tabIndex >= 0) {
                tabs_->RemovePage(tabs_->FindPage(frame));
                tabs_->InsertPage(std::min<size_t>(state.tabIndex,tabs_->GetPageCount()),frame,W(frame->title()),false);
            }
            if (state.selected) selected = frame;
        }
        restoringTabs_ = false;
        SyncTabOrder();
        if (pendingActiveGroup_ >= 0) {
            for (int n = 0;n < 2;++n) if (pendingSelection_[n] && tabGroups_[n]->FindPage(pendingSelection_[n]) != wxNOT_FOUND)
                tabGroups_[n]->ChangeSelection(tabGroups_[n]->FindPage(pendingSelection_[n]));
            tabs_ = tabGroups_[pendingActiveGroup_]; pendingActiveGroup_ = -1;
            pendingSelection_[0] = pendingSelection_[1] = nullptr;
        } else if (selected && BookOf(selected)) {
            tabs_ = BookOf(selected); tabs_->SetSelection(tabs_->FindPage(selected));
        }
        UpdateSplit();
        ActivateSelected();
    }

wxAuiNotebook *MainFrame::tabGroup(size_t n) const { return n < 2 ? tabGroups_[n] : nullptr; }

std::string MainFrame::DiskCacheRoot() const {
        return (std::filesystem::u8path(stateDirectory())/"pages").u8string();
    }

DiskEditorFrame *MainFrame::OpenDiskEditor(const std::string &path,bool hex,bool recovery ,uint64_t line ,uint64_t column ) {
        // Do not give the same recovery index to two windows.
        for (const auto &[id,frame] : diskDocs_) {
            if (frame->IsBeingDeleted()) continue;
            if (frame->input() == path) { SelectDocument(id); if (line) frame->gotoLine(line,column); return frame; }
            if (frame->busy() || !frame->document()) continue;
            const auto *doc = frame->document();
            std::error_code ec;
            if ((recovery && doc->manifest() == path) || (!recovery &&
                std::filesystem::equivalent(std::filesystem::u8path(doc->path()),std::filesystem::u8path(path),ec) && !ec)) {
                SelectDocument(id); if (line) frame->gotoLine(line,column); return frame;
            }
        }
        const int id = nextId_++;
        auto *frame = new DiskEditorFrame(tabs_,path,DiskCacheRoot(),hex,recovery,line,column,&app_,tools_.print);
        frame->setFileDialogHandler([this](const auto &request) {
            return fileDialogHandler_ ? fileDialogHandler_(request) : showWorkflowDialog(this,request);
        });
        if (app_.globalReadOnly()) frame->setUserReadOnly(true);
        diskDocs_[id] = frame;
        if (monitoringMode_ && !recovery && !hex) {
            auto &pending = pendingStartup_[id]; pending.phase = 2; pending.monitor = true;
        }
        frame->connectHost([this,id,frame] {
            setTabTitle(id,frame->title());
            setTabDecoration(id,frame->pinned(),frame->tabColor());
            if (ActiveDisk() == frame) {
                SetEditorTitle(W(frame->windowTitle()));
                const auto key = frame->navigationKey();
                if (diskNavigationKey_ != key) {
                    diskNavigationKey_ = key; navigationDirty_ = true; workspace_->invalidateSymbols();
                }
            }
        },[this,frame](const wxString &text) { if (ActiveDisk() == frame) SetStatusText(text); },
            [this](int command) { wxCommandEvent event(wxEVT_MENU,command); OnMenu(event); },
            [this,frame] {
                RemoveDisk(frame);
                if (TabOrder().empty()) {
                    app_.onCommand(CmdNew);
                    if (app_.settings().quitOnEmpty) quit();
                }
                app_.checkpoint();
            });
        if (app_.macroRecording()) frame->setSharedMacroRecording(true);
        frame->views()->setKeyboardRouter([this](wxKeyEvent &e) {
            return routeEditorShortcut(keyboardShortcuts_,e,[this](int command) {
                CallAfter([this,command] { wxCommandEvent event(wxEVT_MENU,command); OnMenu(event); });
            });
        });
        frame->views()->setFocusObserver([this,id,frame](EditorBridge *view) { FocusView(id,frame->views(),view); });
        frame->views()->setScrollObserver([this](EditorBridge *view) { SyncOtherGroup(view); });
        frame->views()->setZoomObserver([this](EditorBridge *view) { SyncGroupZoom(view); });
        for (auto *view : {frame->views()->primary(),frame->views()->secondary()})
            view->setContextMenuBuilder([this](wxMenu &menu) { return BuildContextMenu(menu); });
        frame->SetDropTarget(new FileDrop(*this));
        BindNativeDrop(frame->views()->primary());
        BindNativeDrop(frame->views()->secondary());
        tabs_->AddPage(frame,W(frame->title()),true);
        InitializeViewZoom(frame->views(),tabs_ == tabGroups_[1]);
        UpdateSplit();
        ActivateSelected(); return frame;
    }

void MainFrame::BindNativeDrop(EditorBridge *view) {
        view->setLinkMenuBuilder([this,view](wxMenu &menu,intptr_t pos) {
            const auto &settings = app_.settings();
            const auto url = linkTextAt(view,pos,settings);
            if (url.empty()) return;
            const int id = menu.Append(wxID_ANY,"复制链接地址")->GetId();
            menu.Bind(wxEVT_MENU,[this,url](wxCommandEvent &) { WriteClipboardText(url); },id);
            menu.AppendSeparator();
        });
        view->Bind(NS_EVT_NATIVE_FILES,[this](wxStyledTextEvent &event) {
            const auto paths = nativeDroppedFiles(event.GetText());
            CallAfter([this,paths] { OpenDroppedFiles(paths); });
        });
    }

 MainFrame::FileDrop::FileDrop(MainFrame &frame) : frame_(frame) {}

bool MainFrame::FileDrop::OnDropFiles(wxCoord,wxCoord,const wxArrayString &files)  {
        return frame_.OpenDroppedFiles(files);
    }

bool MainFrame::OpenDroppedFiles(const wxArrayString &files) {
        if (files.empty() || sessionIOBusy_ || closing_) return false;
        StartupOptions request;
        request.foldersAsWorkspace = !app_.settings().folderDropOpenFiles;
        bool folders = false,documents = false;
        for (const auto &file : files) {
            std::error_code ec;
            const auto path = U(file);
            if (std::filesystem::is_directory(std::filesystem::u8path(path),ec)) folders = true;
            else documents = true;
            request.files.push_back({path,0,1});
        }
        if (request.foldersAsWorkspace && folders && documents) {
            alert("请分开拖入文件和目录，或在首选项中启用“打开目录内的文件”。");
            return false;
        }
        if (!folders) {
            for (const auto &file : request.files) OpenInput(file.path);
        } else OpenInputs(request,-1);
        return true;
    }

wxMenuBar *MainFrame::MenuBar() const { return wxFrame::GetMenuBar() ? wxFrame::GetMenuBar() :
        beforePostIt_.menu ? beforePostIt_.menu : hiddenMenu_; }

 bool MainFrame::ToggleToolbarAction(int command) {
        switch (command) {
        case CmdSyncScroll: case CmdSyncHorizontal: case CmdWrap: case CmdAllSymbols:
        case CmdIndentGuides: case CmdDocumentMap: case CmdDocumentList: case CmdFunctionList:
        case CmdSidebar: case CmdMonitorFile: return true;
        default: return false;
        }
    }

void MainFrame::RebuildToolbar(const EditorSettings &settings) {
        toolbar_->ClearTools();
        auto style = toolbar_->GetWindowStyleFlag() & ~wxAUI_TB_TEXT;
        if (settings.toolbarStyle == 5) style |= wxAUI_TB_TEXT;
        toolbar_->SetWindowStyleFlag(style);
        toolbar_->SetArtProvider(new EditorToolbarArt());
        toolbar_->SetMargins(FromDIP(10),FromDIP(6));
        toolbar_->SetToolPacking(FromDIP(4));
        toolbar_->SetToolBorderPadding(FromDIP(6));
        toolbar_->GetArtProvider()->SetElementSize(wxAUI_TBART_SEPARATOR_SIZE,FromDIP(12));
        const int logical = settings.toolbarStyle == 2 || settings.toolbarStyle == 4 ? 32 : 16;
        // Bitmap bundles use DIP sizes. On wxMSW the content scale stays at 1
        // even at 200% DPI, so a pre-scaled bitmap would be enlarged twice.
        const double scale = toolbar_->GetDPIScaleFactor();
        const int pixels = std::max(1,int(std::lround(logical*scale)));
        std::string error;
        for (size_t index = 0;index < originalToolbar().size();++index) {
            if (std::find(settings.toolbarHidden.begin(),settings.toolbarHidden.end(),int(index)) != settings.toolbarHidden.end()) continue;
            const auto &button = originalToolbar()[index];
            if (!button.originalCommand) { toolbar_->AddSeparator(); continue; }
            const int command = nppCommandId(button.originalCommand);
            if (!command) continue;
            const auto *item = MenuBar()->FindItem(command);
            const auto label = item ? item->GetItemLabelText() : W(button.customName);
            auto normal = settings.toolbarStyle == 5 ? wxNullBitmap : ToolbarImages::load(button,settings,false,pixels,scale,error);
            auto disabled = settings.toolbarStyle == 5 ? wxNullBitmap : ToolbarImages::load(button,settings,true,pixels,scale,error);
            if (settings.toolbarStyle == 0 && settings.toolbarIconDirectory.empty()) {
                const auto palette = ApplePalette::current(&settings);
                auto symbol = appleToolbarSymbol(button.originalCommand,pixels,scale,false,palette.dark);
                if (symbol.IsOk()) {
                    normal = symbol;
                    disabled = appleToolbarSymbol(button.originalCommand,pixels,scale,true,palette.dark);
                }
            }
            toolbar_->AddTool(command,label,normal,disabled,ToggleToolbarAction(command) ? wxITEM_CHECK : wxITEM_NORMAL,label,{},nullptr);
        }
        toolbar_->Realize();
        projectManager_.SetArtProvider(new EditorDockArt(*this));
        for (auto *book : tabGroups_) if (book)
            if (auto *manager = wxAuiManager::GetManager(book))
                manager->SetArtProvider(new EditorDockArt(*book));
        if (!error.empty()) wxLogWarning("%s",W(error));
    }

void MainFrame::UpdateToolbarAction(wxUpdateUIEvent &event) {
        const int command = event.GetId();
        if (!toolbar_->FindTool(command) || !workspace_ || closing_) { event.Skip(); return; }
        auto *disk = ActiveDisk();
        auto *view = GroupEditor(tabs_ == tabGroups_[1]);
        const bool ready = view && (!disk || !disk->busy());
        const bool editable = ready && !view->send(SCI_GETREADONLY);
        const bool recording = app_.macroRecording();
        const bool recorded = app_.hasRecordedMacro();
        bool enabled = true,checked = false;
        switch (command) {
        case CmdSave: {
            const auto documents = app_.documents();
            const auto selected = std::find_if(documents.begin(),documents.end(),
                [this](const auto &doc) { return doc.id == app_.activeDocument(); });
            enabled = ready && !app_.savingForbidden() && (disk ? disk->hasUnsavedChanges() :
                selected != documents.end() && selected->modified);
            break;
        }
        case CmdSaveAll: {
            const auto documents = app_.documents();
            enabled = !app_.savingForbidden() && (std::any_of(documents.begin(),documents.end(),[](const auto &d) { return d.modified; }) ||
                std::any_of(diskDocs_.begin(),diskDocs_.end(),[](const auto &d) { return d.second->hasUnsavedChanges(); })); break;
        }
        case CmdUndo: case CmdRedo:
            enabled = editable && (view->send(command == CmdUndo ? SCI_CANUNDO : SCI_CANREDO) ||
                (disk && disk->document() && (command == CmdUndo ? disk->document()->undoCount() : disk->document()->redoCount()))); break;
        case CmdCopy: case CmdCut:
            enabled = ready && (command == CmdCopy || editable) && (disk ?
                disk->selectionAnchor() != disk->selectionCaret() :
                view->send(SCI_GETSELECTIONSTART) != view->send(SCI_GETSELECTIONEND)); break;
        case CmdPaste: enabled = editable && view->send(SCI_CANPASTE); break;
        case CmdSyncScroll: enabled = dualView_; checked = sync_.vertical; break;
        case CmdSyncHorizontal: enabled = dualView_; checked = sync_.horizontal; break;
        case CmdWrap: checked = view && view->send(SCI_GETWRAPMODE) != SC_WRAP_NONE; break;
        case CmdAllSymbols: checked = view && view->send(SCI_GETVIEWWS) != SCWS_INVISIBLE && view->send(SCI_GETVIEWEOL); break;
        case CmdIndentGuides: checked = view && view->send(SCI_GETINDENTATIONGUIDES) != SC_IV_NONE; break;
        case CmdDocumentMap: checked = documentMap_; break;
        case CmdDocumentList: checked = projectManager_.GetPane(workspace_->documentPanel()).IsShown(); break;
        case CmdFunctionList: checked = projectManager_.GetPane(workspace_->functionPanel()).IsShown(); break;
        case CmdSidebar: checked = projectManager_.GetPane(workspace_).IsShown(); break;
        case CmdMonitorFile: enabled = ready && !CurrentFilePath().empty(); checked = disk ? disk->following() : app_.monitoring(); break;
        case CmdMacroStart: enabled = ready && !recording; break;
        case CmdMacroStop: enabled = recording; break;
        case CmdMacroPlay: case CmdMacroName: enabled = ready && !recording && recorded; break;
        case CmdMacroRepeat: enabled = ready && !recording && (recorded || !app_.macroNames().empty()); break;
        default: break;
        }
        event.Enable(enabled);
        if (ToggleToolbarAction(command)) event.Check(checked);
    }

void MainFrame::ApplyInterfaceSettings(const EditorSettings &settings) {
        const auto direction = nativeInterfaceRightToLeft(settings) ? wxLayout_RightToLeft : wxLayout_LeftToRight;
        if (GetLayoutDirection() != direction) {
            std::vector<std::pair<EditorBridge *,intptr_t>> editorDirections;
            const auto capture = [&](EditorViews *views) {
                if (!views) return;
                for (auto *editor : {views->primary(),views->secondary()}) if (editor)
                    editorDirections.emplace_back(editor,editor->send(SCI_GETBIDIRECTIONAL));
            };
            for (const auto &[id,views] : docs_) capture(views);
            for (const auto &[id,disk] : diskDocs_) capture(disk->views());
            SetLayoutDirection(direction);
            // wx propagates parent layout changes to native editors. Existing
            // document/session choices have priority over the new language default.
            for (const auto &[editor,value] : editorDirections) editor->send(SCI_SETBIDIRECTIONAL,value);
        }
        const auto caption = [&](wxWindow *window,const char *key,const char *fallback) {
            if (window) projectManager_.GetPane(window).Caption(W(dialogAttribute(settings,key,"name",fallback)));
        };
        caption(workspace_,"Panels/FolderAsWorkspace/PanelTitle","文件夹工作区");
        caption(workspace_ ? workspace_->documentPanel() : nullptr,"Panels/DocList/PanelTitle","文档列表");
        caption(workspace_ ? workspace_->functionPanel() : nullptr,"Panels/FunctionList/PanelTitle","函数列表");
        caption(characterPanel_,"Panels/AsciiInsertion/PanelTitle","字符面板");
        caption(clipboardPanel_,"Panels/ClipboardHistory/PanelTitle","剪贴板历史");
        for (size_t n = 0;n < 3;++n) if (auto *panel = projectPanels_[n]) {
            panel->ConfigureLanguage(settings);
            projectManager_.GetPane(panel).Caption(W(dialogAttribute(settings,
                "Panels/ProjectManager/PanelTitle","name","项目面板")+" "+std::to_string(n+1)));
        }
        projectManager_.Update();
        auto *bar = MenuBar(); if (!bar) return;
        if (defaultMenuTitles_.empty())
            for (size_t n = 0;n < bar->GetMenuCount();++n) defaultMenuTitles_.push_back(bar->GetMenuLabel(n));
        for (size_t n = 0;n < bar->GetMenuCount();++n) {
            const auto translated = settings.menuTranslations.find(menuIdentities_.at(n));
            bar->SetMenuLabel(n,translated == settings.menuTranslations.end() ? defaultMenuTitles_[n] : W(translated->second));
        }
        std::function<void(wxMenu *)> visit = [&](wxMenu *menu) {
            for (auto *item : menu->GetMenuItems()) {
                if (item->GetSubMenu()) visit(item->GetSubMenu());
                if (item->IsSeparator() || macroCommands_.count(item->GetId())) continue;
                defaultMenuLabels_.emplace(item->GetId(),item->GetItemLabel().BeforeFirst('\t'));
                auto label = defaultMenuLabels_.at(item->GetId());
                if (const auto key = submenuKeys_.find(item->GetId()); key != submenuKeys_.end()) {
                    const auto translation = settings.submenuTranslations.find(key->second);
                    if (translation != settings.submenuTranslations.end()) label = W(translation->second);
                    else if (key->second == "font" && settings.menuTranslations.count(7)) label = W(settings.menuTranslations.at(7));
                } else {
                    const auto translation = settings.commandTranslations.find(item->GetId());
                    if (translation != settings.commandTranslations.end()) label = W(translation->second);
                }
                const auto current = item->GetItemLabel();
                if (current.Contains("\t")) label += "\t"+current.AfterFirst('\t');
                item->SetItemLabel(label);
            }
        };
        for (size_t n = 0;n < bar->GetMenuCount();++n) visit(bar->GetMenu(n));
        RebuildToolbar(settings);
        if (!postIt_) {
            if (!settings.menuVisible && wxFrame::GetMenuBar()) { hiddenMenu_ = bar; SetMenuBar(nullptr); }
            else if (settings.menuVisible && hiddenMenu_) { SetMenuBar(hiddenMenu_); hiddenMenu_ = nullptr; }
            restoreView_->Show(!settings.menuVisible || distractionFree_);
        }
    }

std::vector<EditorBridge *> MainFrame::AllEditorControls() const {
        std::vector<EditorBridge *> result;
        for (const auto &[id,view] : docs_) {
            result.push_back(view->primary()); result.push_back(view->secondary());
        }
        for (const auto &[id,disk] : diskDocs_) {
            result.push_back(disk->views()->primary()); result.push_back(disk->views()->secondary());
        }
        return result;
    }

void MainFrame::InsertPanelText(const std::string &text) {
        if (text.size() > ResourceLimits::mib(app_.settings().resources.selectionTextMiB)) {
            setStatus("插入内容超过选区文本资源限额，文档保留。"); return;
        }
        if (auto *disk = ActiveDisk()) {
            if (disk->busy()) { setStatus("请等待或取消当前分页任务，再插入面板内容。"); return; }
            if (disk->editor()->send(SCI_GETREADONLY)) { setStatus("文档只读，无法插入面板内容。"); return; }
            disk->replaceSelectionText(text); disk->editor()->SetFocus();
        }
        else if (const int id = app_.activeDocument()) {
            if (send(id,SCI_GETREADONLY,0,0)) { setStatus("文档只读，无法插入面板内容。"); return; }
            app_.replaceTypedSelections(text); docs_.at(id)->activeView()->SetFocus();
        }
    }

void MainFrame::ToggleUtilityPane(wxWindow *panel) {
        if (distractionFree_) toggleDistractionFree();
        auto &pane = projectManager_.GetPane(panel); pane.Show(!pane.IsShown()); projectManager_.Update(); UpdateViewMenu();
    }

void MainFrame::FocusUtilityPane(wxWindow *panel,wxWindow *target) {
        ++tabChangeSerial_;
        if (distractionFree_) toggleDistractionFree();
        projectManager_.GetPane(panel).Show(true);
        projectManager_.Update(); UpdateViewMenu();
        target->SetFocus();
    }

void MainFrame::UpdateDistractionPadding() {
        if (!distractionFree_) return;
        EditorBridge *editor = ActiveDisk() ? ActiveDisk()->editor() :
            docs_.count(app_.activeDocument()) ? docs_.at(app_.activeDocument())->activeView() : nullptr;
        if (!editor) return;
        const int padding = std::max(0,editor->GetClientSize().x/app_.settings().distractionFreeDivisor);
        editor->send(SCI_SETMARGINLEFT,0,padding); editor->send(SCI_SETMARGINRIGHT,0,padding);
    }

void MainFrame::SetEditorTitle(const wxString &title) {
        SetTitle(title+(startupTitle_.empty() ? wxString() : " - "+startupTitle_));
    }

std::shared_ptr<FunctionParser> MainFrame::ExportParser(const std::string &language,std::string &error) {
        std::shared_ptr<FunctionParser> parser;
        loadConfiguredFunctionParser((std::filesystem::u8path(stateDirectory())/"functionList").u8string(),
            language,parser,error,app_.settings().resources);
        return parser;
    }

void MainFrame::QueueFunctionExport(int id,const std::string &path) {
        const auto limits = app_.settings().resources;
        if (diskDocs_.count(id)) {
            diskDocs_.at(id)->captureNavigation([this,path,limits](auto snapshot,const auto &language,const auto &failure) {
                std::string error = failure; auto parser = ExportParser(language,error);
                if (!snapshot || !error.empty()) { alert(error); return; }
                startupExports_.push_back({path,std::make_unique<NavigationJob>(std::move(snapshot),language,parser,limits)});
            });
        } else {
            for (const auto &doc : app_.documents()) if (doc.id == id) {
                std::string error; auto parser = ExportParser(doc.language,error);
                if (!error.empty()) { alert(error); return; }
                startupExports_.push_back({path,std::make_unique<NavigationJob>(app_.activeText(),doc.language,parser,limits)});
                break;
            }
        }
    }

void MainFrame::QuickPrint(int id) {
        if (quickPrintAction_) { quickPrintAction_(id,false); return; }
        SelectDocument(id);
        if (diskDocs_.count(id)) diskDocs_.at(id)->printImmediately();
        else PrintDocument(false,false);
    }

void MainFrame::PollStartupAutomation() {
        for (auto it = startupExports_.begin();it != startupExports_.end();) {
            if (!it->job->done()) { ++it; continue; }
            const auto &result = it->job->result(); std::string error = result.error;
            if (error.empty() && !result.cancelled)
                writeFileAtomic(it->path+".result.json",serializeFunctionList(
                    std::filesystem::u8path(it->path).filename().u8string(),result.symbols),error);
            if (!error.empty()) alert(error);
            it = startupExports_.erase(it);
        }
        if (startupAutomation_ && pendingStartup_.empty() && startupExports_.empty() &&
            std::none_of(diskDocs_.begin(),diskDocs_.end(),[](const auto &entry) { return entry.second->busy(); })) {
            startupAutomation_ = false; CallAfter([this] { Close(); });
        }
    }

ToolContext MainFrame::CurrentToolContext(std::string &error) {
        auto context = ActiveDisk() ? ActiveDisk()->toolContext(workspace_->folder(),error) : app_.toolContext(workspace_->folder());
        context.appPath = U(wxStandardPaths::Get().GetExecutablePath());
        return context;
    }

void MainFrame::RunTool(const std::string &name) {
        const auto found = std::find_if(tools_.tools.begin(),tools_.tools.end(),[&](const auto &t) { return t.name == name; });
        if (found == tools_.tools.end()) { alert("外部工具不存在："+name); return; }
        if (!VerifyTools()) return;
        std::string error; const auto context = CurrentToolContext(error); ToolInvocation invocation;
        if (!error.empty() || !expandTool(*found,context,invocation,error,app_.settings().resources)) { alert(error); return; }
        if (!LaunchRunInvocation(*found,invocation,error)) alert(error);
    }

bool MainFrame::LaunchRunInvocation(const ExternalTool &tool,const ToolInvocation &invocation,std::string &error) {
        if (invocation.argv.empty()) { error = "运行命令为空。"; return false; }
        if (!tool.commandLine.empty()) {
            const auto &program = invocation.argv.front();
            const auto colon = program.find(':');
            bool uri = colon != std::string::npos && colon > 1 &&
                ((program[0] >= 'A' && program[0] <= 'Z') || (program[0] >= 'a' && program[0] <= 'z'));
            for (size_t n = 1;uri && n < colon;++n) {
                const char c = program[n];
                uri = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.';
            }
            if (uri) {
                if (invocation.argv.size() > 1) return AssociatedLaunch(program,
                    {invocation.argv.begin()+1,invocation.argv.end()},invocation.directory,error);
                return webLauncher_ ? webLauncher_(program,{},error) : launchWebAddress(program,{},error);
            }
            auto path = std::filesystem::u8path(program);
            if (path.is_relative()) path = (invocation.directory.empty() ? std::filesystem::current_path() :
                std::filesystem::u8path(invocation.directory))/path;
            std::error_code ec;
            const bool directory = std::filesystem::is_directory(path,ec);
            const bool file = std::filesystem::is_regular_file(path,ec);
#ifdef __WXMSW__
            // GENERIC_EXECUTE is commonly granted to ordinary Windows documents.
            // Only send runnable programs and command scripts to the process runner.
            const auto extension = W(path.extension().u8string()).Lower();
            const bool executable = extension == ".exe" || extension == ".com" ||
                extension == ".bat" || extension == ".cmd";
#else
            const bool executable = file && wxIsExecutable(W(path.u8string()));
#endif
            if (directory || (file && !executable)) {
                if (invocation.argv.size() > 1) return AssociatedLaunch(path.lexically_normal().u8string(),
                    {invocation.argv.begin()+1,invocation.argv.end()},invocation.directory,error);
                return FileLaunch(false,path.lexically_normal().u8string(),error);
            }
        }
        auto *output = new ToolOutputFrame(this,tool,invocation,app_.settings().resources);
        if (!output->started()) { error = output->startError(); output->Destroy(); return false; }
        output->Show(); return true;
    }

bool MainFrame::AssociatedLaunch(const std::string &target,const std::vector<std::string> &arguments,
        const std::string &directory,std::string &error) {
        return associationLauncher_ ? associationLauncher_(target,arguments,directory,error) :
            launchAssociatedTarget(target,arguments,directory,error);
    }

void MainFrame::RefreshRunMenu() {
        if (!runMenu_) return;
        while (runMenu_->GetMenuItemCount()) runMenu_->Destroy(runMenu_->FindItemByPosition(0));
        runCommands_.clear(); runIds_.clear();
        const auto &translations = app_.settings().commandTranslations;
        const auto translated = translations.find(CmdExternalTools);
        Add(runMenu_,CmdExternalTools,(translated == translations.end() ? wxString("运行...") : W(translated->second))+"\tF5");
        Add(runMenu_,CmdManageExternalTools,"管理运行命令...");
        Add(runMenu_,CmdValidateCommands,"确认宏与工具配置...");
        runMenu_->AppendSeparator();
        std::map<std::string,wxMenu *> folders;
        for (const auto &tool : tools_.tools) {
            auto *menu = runMenu_;
            if (!tool.folder.empty()) {
                auto &folder = folders[tool.folder];
                if (!folder) { folder = new wxMenu; runMenu_->AppendSubMenu(folder,W(tool.folder)); }
                menu = folder;
            }
            runIds_.push_back(wxWindow::NewControlId()); const int id = runIds_.back();
            menu->Append(id,W(tool.name)); runCommands_[id] = tool.name;
        }
    }

void MainFrame::RefreshMacroMenu() {
        if (!macroMenu_) return;
        for (auto *item : macroItems_) macroMenu_->Destroy(item);
        macroItems_.clear(); macroCommands_.clear(); macroIds_.clear();
        const auto names = app_.macroNames();
        if (!names.empty()) macroItems_.push_back(macroMenu_->AppendSeparator());
        for (const auto &name : names) {
            macroIds_.push_back(wxWindow::NewControlId());
            const int id = macroIds_.back();
            auto label = W(name); label.Replace("&","&&");
            macroItems_.push_back(macroMenu_->Append(id,label)); macroCommands_[id] = name;
        }
    }

std::string MainFrame::ToolSettingsPath() const {
        return (std::filesystem::u8path(stateDirectory()) / "tools.nst").u8string();
    }

bool MainFrame::PersistTools(const ToolSettings &settings) {
        if (!app_.canWriteState()) { alert("另一实例正在使用此配置目录，当前实例不能保存工具设置。"); return false; }
        if (!tools_.tools.empty() && !VerifyTools()) return false;
        std::string error;
        if (!saveToolSettings(ToolSettingsPath(),settings,error,app_.settings().resources,&toolsSignature_)) { alert(error); return false; }
        tools_ = settings;
        RefreshRunMenu();
        for (const auto &[id,frame] : diskDocs_)
            frame->setPrintSettings(tools_.print);
        return true;
    }

bool MainFrame::SaveRunCommand(const std::string &command,const std::string &name,const std::string &key,std::string &error) {
        if (!app_.canWriteState()) { error = "当前实例不能保存运行命令。"; return false; }
        if (!tools_.tools.empty() && !VerifyTools()) { error = "请先确认现有工具配置。"; return false; }
        auto candidateTools = tools_;
        ExternalTool tool; tool.name = name; tool.commandLine = command;
        candidateTools.tools.push_back(tool);
        auto candidateSettings = app_.settings();
        if (!key.empty()) {
            wxAcceleratorEntry entry;
            if (!shortcutEntry(W(key),wxID_ANY,entry) || !originalRunShortcutValid(entry.GetKeyCode(),
                (entry.GetFlags()&wxACCEL_CTRL) != 0,(entry.GetFlags()&wxACCEL_ALT) != 0)) {
                error = "快捷键无效；字母、数字、空格、退格和回车需要 Ctrl 或 Alt。"; return false;
            }
            ImportedShortcut binding; binding.tool = name; binding.keys = {key};
            candidateSettings.importedShortcuts.push_back(std::move(binding));
        }
        if (!validateToolSettings(candidateTools,candidateSettings.resources) || !validateSettings(candidateSettings)) {
            error = "命令名称重复、命令无效或配置超过资源预算。"; return false;
        }
        PrepareShortcutCommands(candidateSettings);
        wxString invalidKey;
        const bool invalid = shortcutInvalid(shortcutCommands_,candidateSettings,&invalidKey);
        InstallShortcuts();
        if (invalid) { error = "快捷键格式无效："+U(invalidKey); return false; }
        std::string serialized,approval;
        ConfigurationPublication publication,receipt;
        if (!serializeToolSettings(candidateTools,serialized,error,candidateSettings.resources) ||
            !CommandTrust::approvalRecord(serialized,approval,error) ||
            !publication.prepare(ToolSettingsPath(),serialized,
                ResourceLimits::mib(candidateSettings.resources.externalSettingsMiB),error) ||
            !receipt.prepare(ToolSettingsPath()+".hmac",approval,256,error)) return false;
        const auto rollback = [&] {
            std::string failure;
            if (!receipt.rollback(failure)) error += "\n工具确认记录回滚失败："+failure;
            if (!publication.rollback(failure)) error += "\n工具配置回滚失败："+failure;
        };
        if (!publication.publish(error) || !receipt.publish(error) ||
            !CommandTrust::verify(publication.path,CommandTrust::signature(serialized),serialized.size()+1,error) ||
            !app_.saveSettingsChecked(candidateSettings,error)) { rollback(); return false; }
        tools_ = std::move(candidateTools); toolsSignature_ = CommandTrust::signature(publication.replacement);
        RefreshRunMenu(); InstallShortcuts(); return true;
    }

void MainFrame::ShowRunDialog() {
        if (!runDialog_) runDialog_ = new RunDialog(this,[this](const std::string &command,std::string &error) {
            ExternalTool tool; tool.name = "运行命令"; tool.commandLine = command;
            const auto context = CurrentToolContext(error); ToolInvocation invocation;
            if (!error.empty() || !expandTool(tool,context,invocation,error,app_.settings().resources)) return false;
            return LaunchRunInvocation(tool,invocation,error);
        },[this](const std::string &command,const std::string &name,const std::string &key,std::string &error) {
            return SaveRunCommand(command,name,key,error);
        },[this](const std::string &key) {
            if (key.empty()) return wxString();
            auto candidate = app_.settings();
            ImportedShortcut binding; binding.tool = "运行命令"; binding.keys = {key};
            ShortcutCommand command{3900,"运行命令","",candidate.importedShortcuts.size()};
            candidate.importedShortcuts.push_back(std::move(binding));
            auto commands = shortcutCommands_; commands.push_back(std::move(command));
            return shortcutConflictText(commands,candidate,3900);
        });
        runDialog_->Configure(app_.settings()); runDialog_->Show(); runDialog_->Raise(); runDialog_->FocusCommand();
    }

bool MainFrame::VerifyTools() {
        std::string error;
        if (CommandTrust::verify(ToolSettingsPath(),toolsSignature_,
            ResourceLimits::mib(app_.settings().resources.externalSettingsMiB)*2,error)) return true;
        reviewCommandConfiguration(ToolSettingsPath(),error); return false;
    }

bool MainFrame::ApproveCommands(std::string &error) {
        if (!app_.canWriteState()) { error = "当前实例不能写入配置目录。"; return false; }
        const auto macroPath = (std::filesystem::u8path(stateDirectory())/"macros.nsl").u8string();
        const auto toolPath = ToolSettingsPath();
        std::vector<std::pair<std::string,std::string>> files;
        for (const auto &path : {macroPath,toolPath}) {
            std::error_code ec;
            if (!std::filesystem::exists(std::filesystem::u8path(path),ec) && !ec) continue;
            std::string bytes;
            const auto limit = path == macroPath ? ResourceLimits::mib(app_.settings().resources.macroLibraryMiB) :
                ResourceLimits::mib(app_.settings().resources.externalSettingsMiB)*2;
            if (!readFileBounded(path,limit,bytes,error)) return false;
            files.emplace_back(path,std::move(bytes));
        }
        if (files.empty()) { setStatus("尚无保存的宏或工具配置。"); return true; }
        CommandReviewDialog dialog(this,files);
        if (dialog.ShowModal() != wxID_OK) { error.clear(); return false; }
        ToolSettings candidate;
        for (const auto &[path,bytes] : files) if (path == toolPath &&
            !parseToolSettings(bytes,candidate,app_.settings().resources)) {
            error = "工具配置格式无效，未确认，原配置保留。"; return false;
        }
        for (const auto &[path,bytes] : files) {
            if (path == macroPath) {
                if (!app_.approveMacroLibrary(error,&bytes)) return false;
            } else {
                if (!CommandTrust::approve(path,bytes,error)) return false;
                tools_ = std::move(candidate); toolsSignature_ = CommandTrust::signature(bytes);
                pageSetup_ = printSetup(tools_.print);
                for (const auto &[id,frame] : diskDocs_) frame->setPrintSettings(tools_.print);
            }
        }
        RefreshRunMenu(); InstallShortcuts();
        setStatus("已确认本机宏与工具配置，并重新载入。"); return true;
    }

bool MainFrame::SnapshotDocument(int id,std::string &text,std::string &error,uint64_t limit) {
        if (diskDocs_.count(id)) {
            FolderSnapshot snapshot;
            if (!diskDocs_.at(id)->captureFolderSnapshot(snapshot,error)) return false;
            return sessionIO("读取分页文档",[&](DiskDocument::Progress &progress,std::string &failure) {
                return snapshot.disk->readText(snapshot.disk->contentStart(),snapshot.disk->size(),limit,text,progress,failure);
            },error);
        }
        const auto length = app_.documentLength(id);
        if (length < 0) { error = "源文档已关闭。"; return false; }
        if (static_cast<uint64_t>(length) > limit) { error = "输入超过资源限额，可在设置中调整或选择较小范围。"; return false; }
        text = app_.textSnapshot(id); return true;
    }

bool MainFrame::ConvertAllEncoding(const std::string &encoding,std::string &error) {
        if (!app_.validateOpenedEncoding(encoding,error)) return false;
        struct Target {
            int id; FolderSnapshot source; FolderReplacement output;
            std::unique_ptr<DiskDocument::Adoption> prepared,rollback;
        };
        std::vector<Target> targets;
        for (int id : TabOrder()) if (diskDocs_.count(id)) {
            auto *frame = diskDocs_.at(id);
            if (frame->busy()) { error = "请等待分页文档的后台操作完成。"; return false; }
            const auto state = frame->sessionState(false);
            if (state.readOnly || state.views[0].hex || frame->following()) continue;
            Target target; target.id = id;
            if (!frame->captureFolderSnapshot(target.source,error)) return false;
            target.output.path = target.source.path; target.output.diskVersion = target.source.diskVersion;
            target.output.spool = std::make_shared<FolderReplacement::Preview>();
            targets.push_back(std::move(target));
        }
        if (!sessionIO("批量转换打开文档编码",[&](DiskDocument::Progress &progress,std::string &failure) {
            for (auto &target : targets) {
                auto &output = target.output.spool->document;
                output = target.source.disk->snapshot(failure);
                if (!output || !output->convertEncoding(encoding,progress,failure)) {
                    failure = target.source.path+"\n"+failure; return false;
                }
                output->acknowledge();
            }
            return true;
        },error)) return false;
        // All output bytes exist before the first document changes encoding.
        if (!app_.validateOpenedEncoding(encoding,error)) return false;
        for (auto &target : targets) {
            if (!diskDocs_.count(target.id)) { error = "批量转换的源文档已关闭。"; return false; }
            target.prepared = diskDocs_.at(target.id)->prepareFolderSnapshot(target.output,error);
            if (!target.prepared) return false;
            FolderReplacement original;
            original.path = target.source.path; original.diskVersion = target.source.diskVersion;
            original.spool = std::make_shared<FolderReplacement::Preview>();
            original.spool->document = target.source.disk->snapshot(error);
            if (!original.spool->document) return false;
            target.rollback = diskDocs_.at(target.id)->prepareFolderSnapshot(original,error);
            if (!target.rollback) return false;
        }
        size_t applied = 0;
        const auto rollback = [&] {
            for (size_t n = applied;n > 0;--n) {
                std::string failure;
                if (!diskDocs_.at(targets[n-1].id)->applyFolderSnapshot(*targets[n-1].rollback,failure,false))
                    error += "\n恢复失败："+targets[n-1].source.path+"："+failure;
            }
            for (size_t n = 0;n < applied;++n) diskDocs_.at(targets[n].id)->refreshAdoptedPage();
        };
        for (auto &target : targets) {
            if (!diskDocs_.at(target.id)->applyFolderSnapshot(*target.prepared,error,false)) { rollback(); return false; }
            ++applied;
        }
        if (!app_.convertOpenedEncoding(encoding,error)) { rollback(); return false; }
        for (auto &target : targets) diskDocs_.at(target.id)->refreshAdoptedPage();
        setStatus("所有可编辑的普通与分页文档已转换编码。");
        return true;
    }

void MainFrame::PrintDocument(bool preview,bool prompt ) {
        const auto id = app_.activeDocument();
        if (!id) return;
        if (app_.toolContext().selectionUnsupported) { alert("选区打印需要一个普通选区。"); return; }
        const auto limit = ResourceLimits::mib(app_.settings().resources.printInputMiB);
        if (send(id,SCI_GETSELECTIONEND,0,0)-send(id,SCI_GETSELECTIONSTART,0,0) > static_cast<int64_t>(limit)) {
            alert("打印选区超过资源限额。"); return;
        }
        const auto selected = app_.activeSelection(limit);
        std::string text = selected,error,name;
        if (selected.empty() && !SnapshotDocument(id,text,error,limit)) { alert(error); return; }
        name = app_.documentBufferName(id);
        if (!selected.empty()) name += "（选区）";
        const auto settings = app_.settings();
        const auto font = W(settings.fontFace.empty() ? monoFont() : settings.fontFace);
        const int begin = selected.empty() ? 0 : static_cast<int>(send(id,SCI_GETSELECTIONSTART,0,0));
        const auto syntax = PrintSyntax::capture([this,id](unsigned msg,uintptr_t w,intptr_t l) {
            return send(id,msg,w,l);
        },begin,static_cast<int>(text.size()));
        auto makePrintout = [&] {
            const auto tool = app_.toolContext();
            PrintContext context; context.file = tool.file.empty() ? tool.bufferName : tool.file; context.selection = tool.selection;
            context.word = tool.word; context.lineText = tool.lineText; context.line = tool.line-1; context.column = tool.column-1;
            context.appPath = U(wxStandardPaths::Get().GetExecutablePath());
            context.sourceLineOffset = send(id,SCI_LINEFROMPOSITION,begin,0);
            context.sourceContinuation = begin != send(id,SCI_POSITIONFROMLINE,context.sourceLineOffset,0);
            return new TextPrintout(this,W(name),text,font,settings.fontSize,pageSetup_,&syntax,
                tools_.print.syntaxColours,settings.resources,tools_.print,context);
        };
        wxPrintDialogData data(pageSetup_.GetPrintData());
        if (preview) {
            auto *printPreview = new wxPrintPreview(makePrintout(),makePrintout(),&data);
            if (!printPreview->IsOk()) { delete printPreview; alert("无法创建打印预览，请检查打印机或页面设置。"); return; }
            auto *frame = new LanguagePrintPreview(printPreview,this,settings,FromDIP(wxSize(900,700)));
            frame->Initialize(); frame->CentreOnParent(); frame->Show();
        } else {
            std::unique_ptr<TextPrintout> printout(makePrintout());
            wxPrinter printer(&data);
            if (!printer.Print(this,printout.get(),prompt) && wxPrinter::GetLastError() == wxPRINTER_ERROR)
                showNativePrintError(this,app_.settings());
            else pageSetup_.SetPrintData(printer.GetPrintDialogData().GetPrintData());
        }
    }

void MainFrame::ShowResults(bool show) {
        if (show && !resultsSplitter_->IsSplit()) {
            results_->Show(); resultsSplitter_->SplitHorizontally(contentPanel_,results_,-FromDIP(240));
        } else if (!show && resultsSplitter_->IsSplit()) resultsSplitter_->Unsplit(results_);
        if (auto *item = MenuBar()->FindItem(CmdSearchResults)) item->Check(show);
        Layout();
    }

std::string MainFrame::WindowSettingsPath() const {
        return (std::filesystem::u8path(stateDirectory()) / "window.ini").u8string();
    }

std::string MainFrame::WorkspaceSettingsPath() const {
        return (std::filesystem::u8path(stateDirectory()) / "workspace.nsw").u8string();
    }

void MainFrame::PersistWorkspace() {
        if (!app_.canWriteState() || corruptWorkspace_) return;
        std::string error;
        if (!workspace_->workspace().save(WorkspaceSettingsPath(),error)) setStatus(error);
    }

ProjectTreePanel *MainFrame::ActiveProjectPanel() const { return projectPanels_[activeProjectPanel_]; }

bool MainFrame::ConfirmProjectRemoval(size_t project,size_t node,const Workspace *source) {
        const auto &projects = (source ? *source : ActiveProjectPanel()->workspace()).projects();
        if (project >= projects.size() || (node != SIZE_MAX && node >= projects[project].nodes.size())) return false;
        const auto &nodes = projects[project].nodes;
        const bool file = node != SIZE_MAX && !nodes[node].path.empty();
        const bool children = node == SIZE_MAX ? !nodes.empty() || !projects[project].roots.empty() :
            std::any_of(nodes.begin(),nodes.end(),[&](const auto &child) { return child.parent == node; });
        if (!file && !children) return true;
        return showNativeMessage(this,nativeMessage(app_.settings(),file ? "ProjectPanelRemoveFileFromProject" :
            "ProjectPanelRemoveFolderFromProject",file ? "从项目移除文件" : "从项目移除文件夹",
            file ? "确定从项目中移除此文件吗？" : "所有子项都将被移除。\n确定从项目中移除此文件夹吗？"),
            wxYES_NO) == wxID_YES;
    }

std::string MainFrame::ProjectSettingsPath(size_t panel) const {
        return (std::filesystem::u8path(stateDirectory())/("project-panel-"+std::to_string(panel+1)+".xml")).u8string();
    }

void MainFrame::PersistProjectPanel(size_t panel) {
        if (!app_.canWriteState() || projectPanels_[panel]->corrupt()) return;
        std::string error;
        if (!projectPanels_[panel]->workspace().save(ProjectSettingsPath(panel),error)) { setStatus(error); return; }
        wxFileConfig config({}, {},W(WindowSettingsPath()),{},wxCONFIG_USE_LOCAL_FILE);
        config.DisableAutoSave();
        config.Write(wxString::Format("projectSource%zu",panel),W(projectPanels_[panel]->source()));
        config.Write(wxString::Format("projectDirty%zu",panel),projectPanels_[panel]->dirty());
        config.Write(wxString::Format("projectSourceOnly%zu",panel),false);
        wxStringOutputStream stream;
        if (!config.Save(stream) || !writeFileAtomic(WindowSettingsPath(),U(stream.GetString()),error))
            setStatus("项目缓存重开设置写入失败："+error);
    }

bool MainFrame::SaveProjectWorkspace(bool choosePath,bool copy,size_t index) {
        if (index == SIZE_MAX) index = activeProjectPanel_;
        auto *panel = projectPanels_[index];
        auto path = panel->source();
        if (choosePath || copy || path.empty()) {
            const auto extension = app_.settings().workspaceExtension;
            const auto current = std::filesystem::u8path(path);
            const auto result = FileDialog({panel->commandLabel(copy ? CmdWorkspaceSaveCopy :
                choosePath ? CmdWorkspaceSaveAs : CmdWorkspaceSave,"保存项目工作区"),current.parent_path().u8string(),
                path.empty() ? "workspace"+workflowExtension(extension,".xml") : current.filename().u8string(),
                workflowFilter("项目工作区",extension,".xml"),true});
            if (!result.accepted || result.paths.empty()) return false;
            path = workflowSavePath(result.paths.front(),extension,".xml");
        }
        if (!panel->saveWorkspace(path,copy)) {
            const auto title=panel->source().empty() ? U(projectManager_.GetPane(panel).caption) :
                std::filesystem::u8path(panel->source()).filename().u8string();
            showNativeMessage(this,nativeMessage(app_.settings(),"ProjectPanelSaveError",title,
                "写入工作区文件时发生错误。\n工作区尚未保存。",0,&title),wxOK|wxICON_ERROR);
            return false;
        }
        PersistProjectPanel(index);
        return true;
    }

bool MainFrame::PrepareProjectClose() {
        std::fill(std::begin(discardProjectOnClose_),std::end(discardProjectOnClose_),false);
        for (size_t i=0;i<3;++i) {
            auto *panel = projectPanels_[i];
            if (!panel->dirty()) continue;
            const auto title = panel->source().empty() ? U(projectManager_.GetPane(panel).caption) :
                std::filesystem::u8path(panel->source()).filename().u8string();
            const auto answer = showNativeMessage(this,nativeMessage(app_.settings(),"ProjectPanelChanged",title,
                "工作区已修改，是否保存？",0,&title),wxYES_NO|wxCANCEL|wxICON_QUESTION);
            if (answer == wxID_NO) discardProjectOnClose_[i] = true;
            else if (answer != wxID_YES || !SaveProjectWorkspace(false,false,i)) {
                std::fill(std::begin(discardProjectOnClose_),std::end(discardProjectOnClose_),false);
                return false;
            }
        }
        return true;
    }

bool MainFrame::ApproveProjectWorkspaceReplacement(bool creating) {
        if (!ActiveProjectPanel()->dirty()) return true;
        const auto answer = showNativeMessage(this,nativeMessage(app_.settings(),
            creating ? "ProjectPanelNewDoSaveDirtyWsOrNot" : "ProjectPanelOpenDoSaveDirtyWsOrNot",
            creating ? "新建工作区" : "打开工作区","当前工作区已修改，是否先保存？"),
            wxYES_NO|wxCANCEL|wxICON_QUESTION);
        return answer == wxID_NO || (answer == wxID_YES && SaveProjectWorkspace());
    }

void MainFrame::ShowProjectPanel(size_t panel,bool show) {
        activeProjectPanel_=panel;
        projectManager_.GetPane(projectPanels_[panel]).Show(show); projectManager_.Update();
        UpdateViewMenu();
    }

void MainFrame::ShowWorkspace(bool show) {
        projectManager_.GetPane(workspace_).Show(show); projectManager_.Update(); UpdateViewMenu();
    }

size_t MainFrame::ChooseProject() {
        const auto *panel=ActiveProjectPanel();
        const auto selected = panel->selectedProject();
        if (selected < panel->workspace().projects().size()) return selected;
        std::vector<std::string> labels;
        for (const auto &p : panel->workspace().projects()) labels.push_back(p.name);
        if (labels.size() == 1) return 0;
        if (labels.empty()) { setStatus("请先新建项目。"); return SIZE_MAX; }
        const int index = chooseItem("选择项目",labels);
        return index < 0 ? SIZE_MAX : static_cast<size_t>(index);
    }

size_t MainFrame::ChooseWorkspaceProject() {
        const auto &projects = workspace_->workspace().projects();
        const auto selected = workspace_->selectedProject();
        if (selected < projects.size()) return selected;
        if (projects.size() == 1) return 0;
        if (projects.empty()) { setStatus("请先在文件夹侧栏新建项目。"); return SIZE_MAX; }
        std::vector<std::string> names; for (const auto &project : projects) names.push_back(project.name);
        const auto selectedIndex = chooseItem("选择文件夹侧栏项目",names);
        return selectedIndex >= 0 && static_cast<size_t>(selectedIndex) < projects.size() ?
            static_cast<size_t>(selectedIndex) : SIZE_MAX;
    }

void MainFrame::ApplyViews() {
        PreviewTabMap();
        for (const auto &[id, view] : docs_) {
            view->setMap(documentMap_); view->setSynchronization(sync_.vertical,sync_.horizontal,sync_.zoom);
            if (view->externalSecondary()) view->setDual(true,dualHorizontal_);
        }
        for (const auto &[id,view] : diskDocs_) {
            view->setMap(documentMap_);
            if (view->synchronization().vertical != sync_.vertical || view->synchronization().horizontal != sync_.horizontal ||
                view->synchronization().zoom != sync_.zoom) view->setSynchronization(sync_.vertical,sync_.horizontal,sync_.zoom);
            if (view->views()->externalSecondary()) view->views()->setDual(true,dualHorizontal_);
        }
        UpdateSplit();
        UpdateViewMenu();
    }

void MainFrame::SyncViewMenu(int doc) {
        const auto *view = docs_.at(doc);
        dualView_ = viewSplitter_->IsSplit();
        documentMap_ = view->mapShown();
        UpdateViewMenu();
    }

void MainFrame::UpdateViewMenu() {
#if defined(__WXMSW__) && wxUSE_TASKBARICON
        MenuBar()->Check(CmdMinimizeToTray,(trayMode_ & 1) != 0);
#endif
        for (const auto &[id,value] : std::vector<std::pair<int,bool>>{
            {CmdDualView,dualView_},{CmdDualHorizontal,dualHorizontal_},{CmdDocumentMap,documentMap_},
            {CmdSyncScroll,sync_.vertical},{CmdSyncHorizontal,sync_.horizontal},{CmdSyncZoom,sync_.zoom},
            {CmdSidebar,projectManager_.GetPane(workspace_).IsShown()},
            {CmdDocumentList,projectManager_.GetPane(workspace_->documentPanel()).IsShown()},
            {CmdFunctionList,projectManager_.GetPane(workspace_->functionPanel()).IsShown()}})
            MenuBar()->Check(id,value);
        for (size_t i=0;i<3;++i) MenuBar()->Check(CmdProjectPanel1+i,projectManager_.GetPane(projectPanels_[i]).IsShown());
        MenuBar()->Check(CmdCharacterPanel,projectManager_.GetPane(characterPanel_).IsShown());
        MenuBar()->Check(CmdClipboardHistory,projectManager_.GetPane(clipboardPanel_).IsShown());
        MenuBar()->Check(CmdDistractionFree,distractionFree_); MenuBar()->Check(CmdPostIt,postIt_);
        MenuBar()->Check(CmdIndentGuides,app_.settings().indentGuides);
        MenuBar()->Check(CmdWrapSymbols,app_.settings().wrapSymbols);
        MenuBar()->Check(CmdNonPrinting,app_.settings().nonPrinting);
        MenuBar()->Check(CmdControlCharacters,app_.settings().controlCharacters);
        MenuBar()->Check(CmdToolbar,app_.settings().toolbarVisible);
        MenuBar()->Check(CmdStatusbar,app_.settings().statusbarVisible);
        MenuBar()->Check(CmdTabbar,app_.settings().tabbarVisible && !startupHideTabbar_);
    }

void MainFrame::LoadWindowSettings() {
        wxFileConfig config({}, {}, W(WindowSettingsPath()), {}, wxCONFIG_USE_LOCAL_FILE);
        dualView_ = config.ReadBool("dual",false); dualHorizontal_ = config.ReadBool("horizontal",false);
        documentMap_ = config.ReadBool("map",false);
        sync_.vertical = config.ReadBool("syncVertical",config.ReadBool("sync",false));
        sync_.horizontal = config.ReadBool("syncHorizontal",config.ReadBool("sync",false));
        sync_.zoom = config.ReadBool("syncZoom",false);
        EditorSettings nativeSettings; bool zoomSyncPresent = false;
        legacyZoomSync_ = sync_.zoom && loadSettings(
            (std::filesystem::u8path(stateDirectory())/"settings.nsp").u8string(),nativeSettings,&zoomSyncPresent) &&
            !zoomSyncPresent;
        wxLongLong_t lineDelta = 0,columnDelta = 0;
        config.Read("syncLineDelta","0").ToLongLong(&lineDelta);
        config.Read("syncColumnDelta","0").ToLongLong(&columnDelta);
        sync_.lineDelta = std::clamp<wxLongLong_t>(lineDelta,-INT32_MAX,INT32_MAX);
        sync_.columnDelta = std::clamp<wxLongLong_t>(columnDelta,-INT32_MAX,INT32_MAX);
        const auto path = config.Read("workspace","");
        std::error_code ec;
        if (std::filesystem::exists(std::filesystem::u8path(WorkspaceSettingsPath()),ec)) {
            corruptWorkspace_ = !workspace_->loadWorkspace(WorkspaceSettingsPath(),false);
            if (corruptWorkspace_) setStatus("工作区配置损坏，已保留原文件；可导入有效工作区恢复。");
        } else if (!path.empty() && wxDirExists(path)) workspace_->setFolder(U(path));
        projectManager_.GetPane(workspace_).Show(config.ReadBool("sidebar",false));
        for (size_t i=0;i<3;++i) {
            const auto source=U(config.Read(wxString::Format("projectSource%zu",i),""));
            const auto settings=ProjectSettingsPath(i);
            if (!config.ReadBool(wxString::Format("projectSourceOnly%zu",i),false) &&
                std::filesystem::exists(std::filesystem::u8path(settings),ec)) {
                const auto key = wxString::Format("projectDirty%zu",i);
                std::optional<bool> dirty;
                if (config.HasEntry(key)) dirty = config.ReadBool(key,false);
                projectPanels_[i]->setCorrupt(!projectPanels_[i]->restoreWorkspace(settings,source == settings ? "" : source,
                    dirty));
            } else if (!source.empty()) projectPanels_[i]->setCorrupt(!projectPanels_[i]->loadWorkspace(source));
            projectManager_.GetPane(projectPanels_[i]).Show(config.ReadBool(wxString::Format("projectShown%zu",i),false));
        }
        const auto perspective=config.Read("projectLayout","");
        if (!perspective.empty()) projectManager_.LoadPerspective(perspective,false);
        projectManager_.Update();
        ApplyViews(); Layout();
    }

bool MainFrame::SaveWindowSettings() {
        if (!app_.canWriteState()) {
            if (std::any_of(std::begin(discardProjectOnClose_),std::end(discardProjectOnClose_),[](bool v) { return v; })) {
                alert("无法写入项目重开设置，退出已取消；项目改动保留。"); return false;
            }
            return true;
        }
        if (distractionFree_) toggleDistractionFree();
        if (postIt_) togglePostIt();
        wxFileConfig config({}, {}, W(WindowSettingsPath()), {}, wxCONFIG_USE_LOCAL_FILE);
        config.DisableAutoSave();
        config.Write("dual",dualView_); config.Write("horizontal",dualHorizontal_);
        config.Write("map",documentMap_); config.Write("syncVertical",sync_.vertical);
        config.Write("syncHorizontal",sync_.horizontal); config.Write("syncZoom",sync_.zoom);
        config.Write("syncLineDelta",wxString::Format("%lld",static_cast<long long>(sync_.lineDelta)));
        config.Write("syncColumnDelta",wxString::Format("%lld",static_cast<long long>(sync_.columnDelta)));
        config.Write("workspace",W(workspace_->folder())); config.Write("sidebar",workspace_->IsShown());
        config.Write("projectLayout",projectManager_.SavePerspective());
        for (size_t i=0;i<3;++i) {
            config.Write(wxString::Format("projectSource%zu",i),W(projectPanels_[i]->source()));
            config.Write(wxString::Format("projectDirty%zu",i),!discardProjectOnClose_[i] && projectPanels_[i]->dirty());
            config.Write(wxString::Format("projectSourceOnly%zu",i),discardProjectOnClose_[i]);
            config.Write(wxString::Format("projectShown%zu",i),projectManager_.GetPane(projectPanels_[i]).IsShown());
            if (!discardProjectOnClose_[i]) PersistProjectPanel(i);
        }
        wxStringOutputStream stream; std::string error;
        if (!config.Save(stream) || !writeFileAtomic(WindowSettingsPath(),U(stream.GetString()),error)) {
            alert("窗口设置写入失败，退出已取消；项目改动保留。\n"+error);
            return false;
        }
        for (size_t i=0;i<3;++i) if (discardProjectOnClose_[i]) {
            std::error_code ec;
            if (projectPanels_[i]->source() != ProjectSettingsPath(i))
                std::filesystem::remove(std::filesystem::u8path(ProjectSettingsPath(i)),ec);
        }
        PersistWorkspace();
        return true;
    }

void MainFrame::CollectShortcuts() {
        if (!defaultShortcutCommands_.empty()) { shortcutCommands_ = defaultShortcutCommands_; return; }
        shortcutCommands_.clear();
        std::map<int,ShortcutCommand> commands;
        std::function<void(wxMenu *)> visit = [&](wxMenu *menu) {
            for (auto *item : menu->GetMenuItems()) {
                if (item->IsSubMenu()) visit(item->GetSubMenu());
                else if (!item->IsSeparator() && item->GetId() > 0 &&
                    !runCommands_.count(item->GetId()) && !macroCommands_.count(item->GetId())) {
                    const auto label = item->GetItemLabel();
                    auto &command = commands[item->GetId()];
                    command.id = item->GetId();
                    if (command.label.empty()) command.label = item->GetItemLabelText();
                    if (label.Contains("\t")) command.defaultKey = label.AfterFirst('\t');
                }
            }
        };
        for (size_t i = 0; i < MenuBar()->GetMenuCount(); ++i) visit(MenuBar()->GetMenu(i));
        for (const auto &[id,key] : std::vector<std::pair<int,wxString>>{
            {CmdDocumentSwitcher,"Ctrl+Tab"},{CmdPreviousDocumentSwitcher,"Ctrl+Shift+Tab"},{CmdDuplicateLine,"Ctrl+D"},
            {CmdCloseAll,"Ctrl+Shift+W"},{CmdFullScreen,"F11"},{CmdCompleteWord,"Ctrl+Space"},
            {CmdNextResult,"F4"},{CmdPrevResult,"Shift+F4"},{CmdToggleBookmark,"Ctrl+F2"},
            {CmdNextBookmark,"F2"},{CmdPrevBookmark,"Shift+F2"},{CmdMacroStart,"Ctrl+Shift+R"},
            {CmdMacroPlay,"Ctrl+Shift+P"},{CmdReopenClosed,"Ctrl+Shift+T"}}) commands[id].defaultKey = key;
        for (const auto &definition : originalMenuShortcuts()) {
            const auto found = commands.find(nppMenuCommand(definition.originalCommand));
            if (found != commands.end() && !definition.keys.empty()) {
                auto &command = found->second;
                command.defaultKeys.insert(command.defaultKeys.end(),definition.keys.begin(),definition.keys.end());
                command.defaultKey = definition.keys.back();
            }
        }
        for (auto &[id,command] : commands) {
            if (command.defaultKeys.size() > 1) {
                const auto keys = command.defaultKeys;
                for (size_t n = 0;n < keys.size();++n) {
                    auto slot = command;
                    slot.nth = static_cast<int>(n); slot.menuSlots = keys.size();
                    slot.defaultKey = keys[n]; slot.defaultKeys = {keys[n]};
                    shortcutCommands_.push_back(std::move(slot));
                }
            } else shortcutCommands_.push_back(std::move(command));
        }
        size_t editorIndex = 0;
        for (const auto &definition : originalEditorShortcuts()) {
            const int menu = nppMenuCommand(definition.originalCommand);
            auto found = std::find_if(shortcutCommands_.begin(),shortcutCommands_.end(),
                [&](const auto &command) { return menu && command.id == menu; });
            if (definition.message == SCI_SELECTIONDUPLICATE)
                found = std::find_if(shortcutCommands_.begin(),shortcutCommands_.end(),
                    [](const auto &command) { return command.id == CmdDuplicateLine; });
            if (found != shortcutCommands_.end()) {
                if (!definition.keys.empty()) {
                    found->message = definition.message;
                    found->defaultKeys = definition.keys;
                    found->defaultKey = definition.keys.front();
                }
            } else {
                ShortcutCommand command{3400+static_cast<int>(editorIndex),W(definition.label),""};
                command.message = definition.message;
                command.defaultKeys = definition.keys;
                command.nativeDefault = true;
                command.nth = -1;
                shortcutCommands_.push_back(std::move(command));
            }
            ++editorIndex;
        }
        defaultShortcutCommands_ = shortcutCommands_;
    }

void MainFrame::PrepareShortcutCommands(const EditorSettings &settings) {
        CollectShortcuts();
        importedCommands_.clear(); importedIds_.clear();
        for (const auto &command : shortcutCommands_) if (command.nativeDefault) {
            ImportedShortcut binding; binding.message = command.message;
            importedCommands_[command.id] = std::move(binding);
        }
        for (size_t n = 0;n < settings.importedShortcuts.size();++n) {
            const auto &binding = settings.importedShortcuts[n];
            if (binding.command) {
                if (std::none_of(shortcutCommands_.begin(),shortcutCommands_.end(),
                    [&](const auto &command) { return command.id == binding.command; })) {
                    const auto action = nppEncodingCommand(binding.command,settings);
                    shortcutCommands_.push_back({binding.command,
                        action.encoding.empty() ? wxString::Format("命令 %d",binding.command) :
                            W((action.reload ? "按编码重新读取：" : "编码：")+action.encoding),"",n,{}});
                }
                continue;
            }
            if (binding.message) {
                const auto found = std::find_if(shortcutCommands_.begin(),shortcutCommands_.end(),
                    [&](const auto &command) { return command.message == binding.message; });
                if (found != shortcutCommands_.end()) {
                    found->importedIndex = n;
                    if (found->nativeDefault) importedCommands_[found->id] = binding;
                    continue;
                }
            }
            importedIds_.push_back(wxWindow::NewControlId());
            const int id = importedIds_.back();
            importedCommands_[id] = binding;
            ShortcutCommand command{id,!binding.tool.empty() ? W(binding.tool) :
                binding.macro.empty() ? wxString::Format("编辑器消息 %u",binding.message) : W(binding.macro),""};
            command.importedIndex = n;
            command.message = binding.message;
            command.retiredKeys = OriginalEditorKeys(binding.message);
            shortcutCommands_.push_back(std::move(command));
        }
        std::stable_sort(shortcutCommands_.begin(),shortcutCommands_.end(),[&](const auto &a,const auto &b) {
            return shortcutPriority(a,settings) < shortcutPriority(b,settings);
        });
    }

void MainFrame::InstallShortcuts() {
        const auto settings = app_.settings();
        PrepareShortcutCommands(settings);
        std::vector<wxAcceleratorEntry> entries;
        keyboardShortcuts_ = resolveShortcuts(shortcutCommands_,settings);
        for (const auto &[key,binding] : keyboardShortcuts_.bindings)
            if (!binding.native) entries.push_back(binding.entry);
        for (const auto &command : shortcutCommands_) {
            const auto keys = shortcutKeys(command,settings);
            const auto key = keys.empty() ? wxString() : keys[0];
            if (auto *item = MenuBar()->FindItem(command.id))
                item->SetItemLabel(shortcutMenuLabel(command.label,key,command.id,keyboardShortcuts_));
        }
        SetAcceleratorTable(wxAcceleratorTable(static_cast<int>(entries.size()),entries.data()));
        using NamedKey = std::pair<wxString,int>;
        std::map<std::string,NamedKey> runKeys,macroKeys;
        for (const auto &command : shortcutCommands_) {
            if (command.importedIndex >= settings.importedShortcuts.size()) continue;
            const auto &binding = settings.importedShortcuts[command.importedIndex];
            if (binding.keys.empty()) continue;
            if (!binding.tool.empty()) runKeys.emplace(binding.tool,NamedKey{W(binding.keys.front()),command.id});
            if (!binding.macro.empty()) macroKeys.emplace(binding.macro,NamedKey{W(binding.keys.front()),command.id});
        }
        const auto labelNamed = [&](wxMenu *menu,const auto &commands,const auto &keys) {
            if (!menu) return;
            std::function<void(wxMenu *)> visit = [&](wxMenu *current) {
                for (auto *item : current->GetMenuItems()) {
                    if (auto *child = item->GetSubMenu()) visit(child);
                    const auto command = commands.find(item->GetId());
                    if (command == commands.end()) continue;
                    const auto found = keys.find(command->second);
                    auto label = W(command->second); label.Replace("&","&&");
                    item->SetItemLabel(shortcutMenuLabel(label,found == keys.end() ? wxString() : found->second.first,
                        found == keys.end() ? command->first : found->second.second,keyboardShortcuts_));
                }
            };
            visit(menu);
        };
        labelNamed(runMenu_,runCommands_,runKeys); labelNamed(macroMenu_,macroCommands_,macroKeys);
        const auto conflict = shortcutConflictText(shortcutCommands_,settings);
        if (!conflict.empty()) setStatus(U(conflict));
        else if (shortcutInvalid(shortcutCommands_,settings)) setStatus("快捷键配置中存在无效格式；其它绑定仍生效。");
    }

 std::vector<wxString> MainFrame::OriginalEditorKeys(unsigned message) {
        for (const auto &definition : originalEditorShortcuts())
            if (definition.message == message) return definition.keys;
        return {};
    }

void MainFrame::PerformImported(const ImportedShortcut &binding) {
        if (!binding.tool.empty()) RunTool(binding.tool);
        else if (!binding.macro.empty()) {
            app_.runNamedMacro(binding.macro);
        } else if (binding.message) {
            if (auto *disk = ActiveDisk()) disk->views()->activeView()->send(binding.message);
            else if (app_.activeDocument()) send(app_.activeDocument(),binding.message,0,0);
        } else if (binding.command) {
            wxCommandEvent event(wxEVT_MENU,binding.command); OnMenu(event);
        }
    }

bool MainFrame::BuildContextMenu(wxMenu &menu,bool tab ) {
        const auto settings = app_.settings();
        if (!(tab ? settings.customTabContextMenu : settings.customContextMenu)) return false;
        std::map<std::string,wxMenu *> folders;
        const auto ids = std::make_shared<std::vector<wxWindowIDRef>>();
        for (const auto &entry : tab ? settings.tabContextMenu : settings.contextMenu) {
            auto *target = &menu;
            if (!entry.folder.empty()) {
                auto &folder = folders[entry.folder];
                if (!folder) { folder = new wxMenu; menu.AppendSubMenu(folder,W(entry.folder)); }
                target = folder;
            }
            if (!entry.command && !entry.message && entry.tool.empty()) { if (target->GetMenuItemCount()) target->AppendSeparator(); continue; }
            wxString label = W(entry.label);
            if (label.empty()) {
                const auto *item = MenuBar()->FindItem(entry.command);
                const auto codec = nppEncodingCommand(entry.command,settings);
                label = !entry.tool.empty() ? W(entry.tool) : item ? item->GetItemLabelText() :
                    !codec.encoding.empty() ? W((codec.reload ? "按编码重新读取：" : "编码：")+codec.encoding) :
                    wxString::Format("编辑器命令 %u",entry.message);
            }
            ids->push_back(wxWindow::NewControlId()); const int id = ids->back();
            target->Append(id,label);
            target->Bind(wxEVT_MENU,[this,entry,ids](wxCommandEvent &) {
                ImportedShortcut b; b.command = entry.command; b.message = entry.message; b.tool = entry.tool; PerformImported(b);
            },id);
        }
        return true;
    }

wxAuiNotebook *MainFrame::BookOf(wxWindow *window) const {
        for (auto *book : tabGroups_) if (book->FindPage(window) != wxNOT_FOUND) return book;
        return nullptr;
    }

wxAuiNotebook *MainFrame::EventBook(const wxAuiNotebookEvent &event) const {
        for (auto *book : tabGroups_) if (book->GetId() == event.GetId()) return book;
        return tabs_;
    }

wxWindow *MainFrame::Owner(int id) const {
        if (docs_.count(id)) return docs_.at(id);
        if (diskDocs_.count(id)) return diskDocs_.at(id);
        return nullptr;
    }

bool MainFrame::TabPinned(int id) const {
        const auto decoration = tabDecorations_.find(id);
        return decoration != tabDecorations_.end() && decoration->second.first;
    }

EditorViews *MainFrame::Views(int id) const {
        if (docs_.count(id)) return docs_.at(id);
        if (diskDocs_.count(id)) return diskDocs_.at(id)->views();
        return nullptr;
    }

int MainFrame::IdOf(wxWindow *page) const {
        for (const auto &[id,view] : docs_) if (view == page) return id;
        for (const auto &[id,view] : diskDocs_) if (view == page) return id;
        for (const auto &[id,view] : clones_) if (view == page) return id;
        return 0;
    }

wxWindow *MainFrame::PageInGroup(int id,wxAuiNotebook *book) const {
        auto *owner = Owner(id);
        if (owner && book->FindPage(owner) != wxNOT_FOUND) return owner;
        const auto clone = clones_.find(id);
        return clone != clones_.end() && book->FindPage(clone->second) != wxNOT_FOUND ? clone->second : nullptr;
    }

std::vector<int> MainFrame::GroupOrder(wxAuiNotebook *book) const {
        std::vector<int> order;
        // NotebookOrder follows visible tab order after an AUI drag.
        std::map<int,wxWindow *> windows;
        for (size_t n = 0;n < book->GetPageCount();++n)
            if (const int id = IdOf(book->GetPage(n))) windows[id] = book->GetPage(n);
        return documentTabOrder(*book,windows);
    }

void MainFrame::SyncTabOrder() {
        std::vector<int> ordinary;
        for (int id : TabOrder()) if (docs_.count(id)) ordinary.push_back(id);
        app_.onTabOrderChanged(ordinary);
    }

void MainFrame::UpdateSplit() {
        if (distractionFree_) { UpdateDistractionPadding(); return; }
        const bool both = tabGroups_[0]->GetPageCount() && tabGroups_[1]->GetPageCount();
        if (viewSplitter_->IsSplit() && (!both ||
            viewSplitter_->GetSplitMode() != (dualHorizontal_ ? wxSPLIT_HORIZONTAL : wxSPLIT_VERTICAL))) {
            viewSplitter_->Unsplit(tabGroups_[1]->GetPageCount() ? tabContainers_[0] : tabContainers_[1]);
        }
        if (both && !viewSplitter_->IsSplit()) {
            tabContainers_[0]->Show(); tabContainers_[1]->Show();
            if (dualHorizontal_) viewSplitter_->SplitHorizontally(tabContainers_[0],tabContainers_[1]);
            else viewSplitter_->SplitVertically(tabContainers_[0],tabContainers_[1]);
            viewSplitter_->SetSashPosition((dualHorizontal_ ? viewSplitter_->GetClientSize().y : viewSplitter_->GetClientSize().x)/2);
        } else if (!both) {
            auto *visible = tabGroups_[0]->GetPageCount() ? tabGroups_[0] : tabGroups_[1]->GetPageCount() ? tabGroups_[1] : tabs_;
            auto *old = viewSplitter_->GetWindow1();
            auto *container = tabContainers_[visible == tabGroups_[0] ? 0 : 1];
            if (old != container) { viewSplitter_->ReplaceWindow(old,container); old->Hide(); }
            container->Show();
            if (!tabs_->GetPageCount()) tabs_ = visible;
        }
        dualView_ = viewSplitter_->IsSplit(); viewSplitter_->Layout();
        RefreshVerticalTabs();
    }

void MainFrame::UpdateTabVisibility() {
        const auto &settings = app_.settings();
        const bool visible = settings.tabbarVisible && !startupHideTabbar_ && !distractionFree_ && !postIt_;
        for (size_t group = 0;group < 2;++group) {
            tabGroups_[group]->SetTabCtrlHeight(visible && !settings.tabVertical ? -1 : 0);
            verticalTabs_[group]->Show(visible && settings.tabVertical);
            tabContainers_[group]->Layout();
        }
    }

void MainFrame::RefreshVerticalTabs() {
        if (!verticalTabs_[0] || !verticalTabs_[1]) return;
        const bool focusChanged = tabAppearanceGroup_ != tabs_;
        tabAppearanceGroup_ = tabs_;
        if (!app_.settings().tabVertical && !focusChanged) return;
        for (size_t group = 0;group < 2;++group) {
            std::vector<VerticalTabRow> rows;
            for (const int id : GroupOrder(tabGroups_[group])) {
                const auto page = tabGroups_[group]->FindPage(PageInGroup(id,tabGroups_[group]));
                const auto title = tabTitles_.count(id) ? tabTitles_.at(id) : tabGroups_[group]->GetPageText(page);
                const auto decoration = tabDecorations_.count(id) ? tabDecorations_.at(id) : std::make_pair(false,-1);
                (*tabColours_)[PageInGroup(id,tabGroups_[group])] = {decoration.second,tabs_ == tabGroups_[group]};
                rows.push_back({id,title,compactTabCaption(title,app_.settings().tabCompactLength),decoration.first,decoration.second});
            }
            if (app_.settings().tabVertical)
                verticalTabs_[group]->update(std::move(rows),IdOf(tabGroups_[group]->GetCurrentPage()),app_.settings(),tabs_ == tabGroups_[group]);
            tabGroups_[group]->Refresh();
        }
    }

void MainFrame::FocusView(int id,EditorViews *views,EditorBridge *view) {
        if (restoringTabs_ || closing_ || routingViewFocus_) return;
        wxWindow *parent = view;
        while (parent && parent != tabGroups_[0] && parent != tabGroups_[1]) parent = parent->GetParent();
        if (!parent) return;
        tabs_ = static_cast<wxAuiNotebook *>(parent);
        if (auto *page = PageInGroup(id,tabs_)) {
            const int index = tabs_->FindPage(page);
            if (tabs_->GetSelection() != index) tabs_->SetSelection(index);
        }
        if (docs_.count(id)) { views->selectView(view); app_.onTabChanged(id); }
        else {
            app_.onTabChanged(0);
            SetEditorTitle(W(diskDocs_.at(id)->windowTitle()));
            SetStatusText(diskDocs_.at(id)->statusText());
        }
        RefreshVerticalTabs();
    }

EditorBridge *MainFrame::GroupEditor(int group) const {
        auto *page = tabGroups_[group]->GetCurrentPage();
        const int id = IdOf(page); auto *views = Views(id);
        return views ? (page == Owner(id) ? views->primary() : views->secondary()) : nullptr;
    }

intptr_t MainFrame::GroupVisibleLine(EditorBridge *view) const {
        for (const auto &[id,disk] : diskDocs_)
            if (view == disk->views()->primary() || view == disk->views()->secondary()) return disk->visibleViewportLine(view);
        return view->send(SCI_GETFIRSTVISIBLELINE);
    }

void MainFrame::CaptureGroupOffset(bool vertical) {
        auto *main = GroupEditor(0),*sub = GroupEditor(1);
        if (!main || !sub) return;
        if (vertical) sync_.lineDelta = GroupVisibleLine(main)-GroupVisibleLine(sub);
        else {
            const auto sender = [](EditorBridge *v) -> ViewSyncSend {
                return [v](unsigned m,uintptr_t w,intptr_t l) { return v->send(m,w,l); };
            };
            sync_.columnDelta = viewColumn(sender(main))-viewColumn(sender(sub));
        }
    }

void MainFrame::InitializeViewZoom(EditorViews *views,int ownerGroup) {
        const bool before = syncingGroups_; syncingGroups_ = true;
        views->primary()->send(SCI_SETZOOM,groupZoom_[ownerGroup]);
        views->secondary()->send(SCI_SETZOOM,groupZoom_[sync_.zoom ? ownerGroup : 1-ownerGroup]);
        views->setSynchronization(sync_.vertical,sync_.horizontal,sync_.zoom);
        syncingGroups_ = before;
    }

void MainFrame::ApplyGroupZoom(int group,int zoom) {
        groupZoom_[group] = zoom;
        for (const int id : GroupOrder(tabGroups_[group])) {
            auto *views = Views(id);
            if (!views) continue;
            auto *view = PageInGroup(id,tabGroups_[group]) == Owner(id) ? views->primary() : views->secondary();
            if (view->send(SCI_GETZOOM) != zoom) view->send(SCI_SETZOOM,zoom);
        }
    }

void MainFrame::SyncGroupZoom(EditorBridge *view) {
        if (syncingGroups_ || restoringTabs_ || applyingZoomPreferences_) return;
        auto *main = GroupEditor(0),*sub = GroupEditor(1);
        const int group = view == main ? 0 : view == sub ? 1 : -1;
        if (group < 0) return;
        syncingGroups_ = true;
        const int zoom = int(view->send(SCI_GETZOOM));
        ApplyGroupZoom(group,zoom);
        if (sync_.zoom && viewSplitter_->IsSplit()) ApplyGroupZoom(1-group,zoom);
        syncingGroups_ = false;
    }

void MainFrame::SyncOtherGroup(EditorBridge *view) {
        if ((!sync_.vertical && !sync_.horizontal) || syncingGroups_ || restoringTabs_ || !viewSplitter_->IsSplit() ||
            view != GroupEditor(tabs_ == tabGroups_[1])) return;
        auto *otherBook = tabGroups_[tabs_ == tabGroups_[0] ? 1 : 0];
        const int id = IdOf(otherBook->GetCurrentPage()); auto *views = Views(id);
        if (!views) return;
        auto *other = otherBook->GetCurrentPage() == Owner(id) ? views->primary() : views->secondary();
        syncingGroups_ = true;
        const bool fromSecondary = tabs_ == tabGroups_[1];
        const auto from = [view](unsigned m,uintptr_t w,intptr_t l) { return view->send(m,w,l); };
        const auto to = [other](unsigned m,uintptr_t w,intptr_t l) { return other->send(m,w,l); };
        const auto line = sync_.vertical ? syncedLine(sync_,fromSecondary,GroupVisibleLine(view)) : -1;
        const auto x = sync_.horizontal ? syncedX(sync_,fromSecondary,from,to) : other->send(SCI_GETXOFFSET);
        if (diskDocs_.count(id)) diskDocs_.at(id)->synchronizeViewport(other,line,x);
        else {
            if (line >= 0) other->send(SCI_SETFIRSTVISIBLELINE,line);
            other->send(SCI_SETXOFFSET,x);
        }
        syncingGroups_ = false;
    }

TabPlacement MainFrame::Placement(int id,bool snapshot ) const {
        TabPlacement p; auto *owner = Owner(id); auto *book = BookOf(owner);
        if (!book) return p;
        p.present = true; p.group = book == tabGroups_[1]; p.activeGroup = tabs_ == tabGroups_[1];
        const auto savedGroup = [&](wxAuiNotebook *group) {
            auto order = GroupOrder(group);
            if (!snapshot) {
                const auto documents = app_.documents();
                order.erase(std::remove_if(order.begin(),order.end(),[&](int candidate) {
                    const auto doc = std::find_if(documents.begin(),documents.end(),[&](const auto &d) { return d.id == candidate; });
                    return doc != documents.end() && doc->path.empty();
                }),order.end());
            }
            return order;
        };
        const auto order = savedGroup(book); const auto it = std::find(order.begin(),order.end(),id);
        p.index = it == order.end() ? -1 : static_cast<int>(it-order.begin());
        if (clones_.count(id)) {
            const auto otherOrder = savedGroup(tabGroups_[1-p.group]);
            const auto other = std::find(otherOrder.begin(),otherOrder.end(),id);
            p.cloneIndex = other == otherOrder.end() ? -1 : static_cast<int>(other-otherOrder.begin());
        }
        for (int n = 0;n < 2;++n) p.selected[n] = IdOf(tabGroups_[n]->GetCurrentPage()) == id;
        return p;
    }

void MainFrame::MovePage(wxWindow *page,wxAuiNotebook *to,int index ) {
        auto *from = BookOf(page); if (!from) return;
        const auto title = from->GetPageText(from->FindPage(page));
        const auto bitmap = from->GetPageBitmap(from->FindPage(page));
        from->RemovePage(from->FindPage(page)); page->Reparent(to);
        to->InsertPage(index < 0 ? to->GetPageCount() : std::min<size_t>(index,to->GetPageCount()),page,title,false,bitmap);
        if (!restoringTabs_) {
            if (auto *views = Views(IdOf(page))) InitializeViewZoom(views,to == tabGroups_[1]);
        }
    }

void MainFrame::CloneInto(int id,wxAuiNotebook *to,int index ) {
        if (clones_.count(id) || !Views(id)) return;
        auto *from = BookOf(Owner(id));
        auto *proxy = new wxPanel(to); auto *row = new wxBoxSizer(wxHORIZONTAL);
        auto *views = Views(id); views->detachSecondary(proxy,dualHorizontal_);
        if (!restoringTabs_) {
            const bool before = syncingGroups_; syncingGroups_ = true;
            views->secondary()->send(SCI_SETZOOM,groupZoom_[to == tabGroups_[1]]);
            syncingGroups_ = before;
        }
        row->Add(views->secondaryPane(),1,wxEXPAND); proxy->SetSizer(row);
        clones_[id] = proxy;
        if (index < 0 && TabPinned(id)) {
            const auto order = GroupOrder(to);
            index = std::find_if(order.begin(),order.end(),[this](int candidate) { return !TabPinned(candidate); })-order.begin();
        }
        to->InsertPage(index < 0 ? to->GetPageCount() : std::min<size_t>(index,to->GetPageCount()),proxy,
            from->GetPageText(from->FindPage(Owner(id))),false,from->GetPageBitmap(from->FindPage(Owner(id))));
        (*tabPins_)[proxy] = tabDecorations_.count(id) && tabDecorations_.at(id).first;
        (*tabColours_)[proxy] = {tabDecorations_.count(id) ? tabDecorations_.at(id).second : -1,tabs_ == to};
        if (const auto title = tabTitles_.find(id);title != tabTitles_.end())
            to->SetPageToolTip(to->FindPage(proxy),title->second);
    }

void MainFrame::RemoveClone(int id) {
        const auto it = clones_.find(id); if (it == clones_.end()) return;
        auto *proxy = it->second;
        Views(id)->attachSecondary();
        for (auto &page : pendingSelection_) if (page == proxy) page = nullptr;
        auto *book = BookOf(proxy); clones_.erase(it);
        if (book) book->DeletePage(book->FindPage(proxy)); else proxy->Destroy();
        tabPins_->erase(proxy);
        tabColours_->erase(proxy);
    }

bool MainFrame::CloseView(int id) {
        if (!clones_.count(id)) return false;
        if (diskDocs_.count(id) && diskDocs_.at(id)->busy()) { setStatus("请等待分页任务完成后关闭视图。"); return true; }
        auto *owner = Owner(id);
        if (SelectedPage() == owner) {
            auto *target = BookOf(clones_.at(id)); const auto index = target->FindPage(clones_.at(id));
            if (diskDocs_.count(id)) {
                auto state = diskDocs_.at(id)->sessionState(); state.views[0] = state.views[1];
                state.dual = false; state.secondary = false;
                RemoveClone(id); MovePage(owner,target,index); diskDocs_.at(id)->restoreSession(state);
            } else {
                const auto state = Views(id)->sessionState().views[1];
                RemoveClone(id); MovePage(owner,target,index);
                restoreSessionView([&](unsigned m,uintptr_t w,intptr_t l) { return Views(id)->primary()->send(m,w,l); },state);
            }
            tabs_ = target; target->SetSelection(target->FindPage(owner));
        } else {
            if (diskDocs_.count(id)) {
                auto state = diskDocs_.at(id)->sessionState(); state.dual = false; state.secondary = false;
                RemoveClone(id); diskDocs_.at(id)->restoreSession(state);
            } else RemoveClone(id);
        }
        UpdateSplit(); SyncTabOrder(); ActivateSelected(); return true;
    }

void MainFrame::TransferView(bool clone) {
        const int id = SelectedId(); if (!id) return;
        if (diskDocs_.count(id) && diskDocs_.at(id)->busy()) { setStatus("请等待分页任务完成后移动或克隆。"); return; }
        auto *to = tabGroups_[tabs_ == tabGroups_[0] ? 1 : 0];
        const bool oldRestore = restoringTabs_; restoringTabs_ = true;
        if (clone) CloneInto(id,to);
        else if (clones_.count(id)) { restoringTabs_ = oldRestore; CloseView(id); return; }
        else MovePage(Owner(id),to);
        tabs_ = to; tabs_->SetSelection(tabs_->FindPage(PageInGroup(id,to)));
        restoringTabs_ = oldRestore; UpdateSplit(); SyncTabOrder(); ActivateSelected();
    }

void MainFrame::RestorePlacement(int id,const TabPlacement &p,bool dual,bool horizontal) {
        const bool wasRestoring = restoringTabs_; restoringTabs_ = true;
        if (p.present) {
            dualHorizontal_ = horizontal;
            MovePage(Owner(id),tabGroups_[p.group],p.index);
            if (p.cloneIndex >= 0) CloneInto(id,tabGroups_[1-p.group],p.cloneIndex);
            pendingActiveGroup_ = p.activeGroup;
            for (int n = 0;n < 2;++n) if (p.selected[n]) pendingSelection_[n] = PageInGroup(id,tabGroups_[n]);
        } else if (dual) CloneInto(id,tabGroups_[1],-1);
        restoringTabs_ = wasRestoring;
    }

wxWindow *MainFrame::SelectedPage() const {
        return tabs_ && tabs_->GetSelection() != wxNOT_FOUND ? tabs_->GetPage(tabs_->GetSelection()) : nullptr;
    }

DiskEditorFrame *MainFrame::ActiveDisk() const {
        const int id = IdOf(SelectedPage()); return diskDocs_.count(id) ? diskDocs_.at(id) : nullptr;
    }

std::vector<int> MainFrame::TabOrder() const {
        auto order = GroupOrder(tabGroups_[0]);
        for (int id : GroupOrder(tabGroups_[1])) if (std::find(order.begin(),order.end(),id) == order.end()) order.push_back(id);
        return order;
    }

int MainFrame::SelectedId() const {
        return IdOf(SelectedPage());
    }

void MainFrame::SelectDocument(int id) {
        if (diskDocs_.count(id)) {
            auto *page = PageInGroup(id,tabs_);
            if (!page) { page = Owner(id); tabs_ = BookOf(page); }
            tabs_->SetSelection(tabs_->FindPage(page)); ActivateSelected();
        } else app_.onTabChanged(id);
    }

void MainFrame::ActivateSelected() {
        if (restoringTabs_) return;
        ++tabChangeSerial_;
        if (tabs_->GetSelection() == wxNOT_FOUND && tabs_->GetPageCount()) tabs_->SetSelection(0);
        if (auto *disk = ActiveDisk()) {
            app_.onTabChanged(0);
            SetEditorTitle(W(disk->windowTitle())); SetStatusText(disk->statusText());
            if (!disk->busy()) {
                routingViewFocus_ = true; disk->activatePane(SelectedPage() != disk); routingViewFocus_ = false;
                disk->activateExternalReload();
            }
            if (!disk->busy() && disk->views()->activeView() == (SelectedPage() == disk ? disk->views()->primary() : disk->views()->secondary()))
                disk->focusEditor();
            dualView_ = viewSplitter_->IsSplit();
            documentMap_ = disk->mapShown();
            UpdateViewMenu();
        } else if (docs_.count(SelectedId())) app_.onTabChanged(SelectedId());
        if (navigationDoc_ != SelectedId()) {
            navigationDirty_ = true; workspace_->invalidateSymbols();
        }
        RememberActiveTab();
    }

void MainFrame::RemoveDisk(DiskEditorFrame *disk) {
        const int id = IdOf(disk); RemoveClone(id);
        auto *book = BookOf(disk);
        for (auto it = diskDocs_.begin();it != diskDocs_.end();++it) if (it->second == disk) {
            diskDocs_.erase(it); break;
        }
        const int page = book ? book->FindPage(disk) : wxNOT_FOUND;
        if (page != wxNOT_FOUND) book->DeletePage(page);
        else disk->Destroy();
        tabPins_->erase(disk); tabColours_->erase(disk); tabTitles_.erase(id); tabDecorations_.erase(id);
        UpdateSplit();
        ActivateSelected();
    }

void MainFrame::CloseTabs(std::vector<int> ids,size_t index ,wxAuiNotebook *group ,bool unchangedOnly ) {
        if (!index && !ids.empty() && app_.macroRecording() && !tabMacroCapture_) {
            if (ids.size() == 1) {
                app_.recordApplicationCommand(CmdClose);
                tabMacroCapture_ = std::make_unique<App::MacroCaptureGuard>(app_,true);
            }
        }
        if (index == ids.size()) {
            tabGroupBusy_ = false;
            if (TabOrder().empty()) {
                app_.onCommand(CmdNew);
                if (app_.settings().quitOnEmpty) quit();
            }
            ActivateSelected(); app_.checkpoint(); tabMacroCapture_.reset(); return;
        }
        const int id = ids[index]; tabGroupBusy_ = true;
        auto *closingBook = group ? group : BookOf(Owner(id));
        int next = 0;
        if (closingBook) {
            if (app_.settings().switcherMru) {
                const int view = closingBook == tabGroups_[0] ? 0 : 1;
                for (const auto &entry : documentMru_) if (entry.second == view && entry.first != id &&
                    PageInGroup(entry.first,closingBook)) { next = entry.first; break; }
            }
            if (!next) {
                const auto order = GroupOrder(closingBook);
                const auto current = std::find(order.begin(),order.end(),id);
                if (current != order.end() && order.size() > 1)
                    next = current+1 != order.end() ? *(current+1) : *(current-1);
            }
        }
        const auto selectNext = [this,closingBook,next] {
            if (closingBook && next && PageInGroup(next,closingBook)) { tabs_ = closingBook; SelectDocument(next); }
        };
        if (group && PageInGroup(id,group)) {
            tabs_ = group; tabs_->SetSelection(tabs_->FindPage(PageInGroup(id,group)));
            if (CloseView(id)) { selectNext(); CloseTabs(std::move(ids),index+1,group,unchangedOnly); return; }
        }
        if (diskDocs_.count(id)) {
            auto *disk = diskDocs_.at(id); SelectDocument(id);
            disk->prepareShutdown([this,disk,ids,index,group,unchangedOnly,selectNext](bool accepted) {
                if (!accepted) { tabGroupBusy_ = false; tabMacroCapture_.reset(); return; }
                // Deletion must occur outside the page's poll callback.
                CallAfter([this,disk,ids,index,group,unchangedOnly,selectNext] {
                    disk->finishShutdown(); RemoveDisk(disk); selectNext(); CloseTabs(ids,index+1,group,unchangedOnly);
                });
            });
        } else {
            if (docs_.count(id)) {
                SelectDocument(id);
                if (unchangedOnly) app_.closeUnchangedDocument(id);
                else app_.onCommand(CmdClose);
                if (docs_.count(id)) { tabGroupBusy_ = false; tabMacroCapture_.reset(); return; }
                selectNext();
            }
            CloseTabs(std::move(ids),index+1,group,unchangedOnly);
        }
    }

void MainFrame::SaveDiskTabs(std::vector<int> ids,size_t index ,bool allSaved ) {
        if (index == ids.size()) {
            tabGroupBusy_ = false;
            if (!allSaved) setStatus("部分文件未保存；请检查仍有修改标记的标签。");
            return;
        }
        if (!diskDocs_.count(ids[index])) { SaveDiskTabs(std::move(ids),index+1,allSaved); return; }
        auto *disk = diskDocs_.at(ids[index]);
        if (!disk->hasUnsavedChanges() && !disk->busy()) { SaveDiskTabs(std::move(ids),index+1,allSaved); return; }
        tabGroupBusy_ = true;
        disk->save(false,[this,ids,index,allSaved](bool saved) {
            SaveDiskTabs(ids,index+1,allSaved && saved);
        });
    }

void MainFrame::SaveSelectedTabs(std::vector<int> ids,size_t index ,int previous ) {
        if (!previous) previous = SelectedId();
        if (index == ids.size()) {
            tabGroupBusy_ = false;
            if (Owner(previous)) SelectDocument(previous);
            return;
        }
        const int id = ids[index]; tabGroupBusy_ = true;
        if (const auto found = diskDocs_.find(id);found != diskDocs_.end()) {
            auto *disk = found->second;
            if (!disk->hasUnsavedChanges() && !disk->busy()) { SaveSelectedTabs(std::move(ids),index+1,previous); return; }
            disk->save(false,[this,ids,index,previous](bool saved) {
                if (!saved) { tabGroupBusy_ = false; setStatus("所选文档保存已停止。"); return; }
                SaveSelectedTabs(ids,index+1,previous);
            });
        } else {
            if (docs_.count(id)) {
                SelectDocument(id); app_.onCommand(CmdSave);
                const auto documents = app_.documents();
                if (std::any_of(documents.begin(),documents.end(),[id](const auto &d) { return d.id == id && d.modified; })) {
                    tabGroupBusy_ = false; setStatus("所选文档保存已停止。"); return;
                }
            }
            SaveSelectedTabs(std::move(ids),index+1,previous);
        }
    }

void MainFrame::OnTabContext(wxAuiNotebookEvent &event) {
        tabs_ = EventBook(event);
        const auto page=event.GetSelection();
        if(page<0||page>=static_cast<int>(tabs_->GetPageCount())) return;
        SyncTabOrder();
        tabs_->SetSelection(page);
        ActivateSelected();
        wxMenu menu;
        if (BuildContextMenu(menu,true)) { PopupMenu(&menu); return; }
        for (const auto &entry : std::vector<ExtraCommand>{
            {CmdSave,"保存"},{CmdSaveAs,"另存为..."},{CmdReload,"重新载入"},{CmdReadOnly,"编辑器只读"},
            {CmdSystemReadOnly,"文件系统只读"},{CmdOpenTerminal,"在终端中打开所在目录"},{CmdOpenPowerShell,"在 PowerShell 中打开所在目录"},
            {CmdPinTab,"固定 / 取消固定"},{CmdTabColor,"标签颜色..."},{CmdRenameFile,"重命名文件..."},{CmdDeleteFile,"移入回收站..."},
            {CmdCopyFullPath,"复制完整路径"},{CmdCopyFileName,"复制文件名"},{CmdCopyDirectory,"复制目录"},
            {CmdMoveOtherView,"移动到另一视图"},{CmdCloneOtherView,"克隆到另一视图"},
            {CmdClose,"关闭"},{CmdCloseOthers,"关闭其他"},{CmdCloseLeft,"关闭左侧"},{CmdCloseRight,"关闭右侧"}})
            Add(&menu,entry.command,W(entry.label));
        auto *colours = new wxMenu;
        for (int n = 0;n < 5;++n) Add(colours,static_cast<Command>(CmdTabColor1+n),wxString::Format("颜色 %d",n+1));
        Add(colours,CmdTabColorNone,"去除颜色"); menu.AppendSubMenu(colours,"原版标签颜色");
        Add(&menu,CmdTabMoveFirst,"移到首位"); Add(&menu,CmdTabMoveLast,"移到末位");
        PopupMenu(&menu);
    }

void MainFrame::CreateMenus() {
        auto *bar=new wxMenuBar();
        auto *file=new wxMenu();
        Add(file,CmdNew,"新建\tCtrl+N"); Add(file,CmdOpen,"打开...\tCtrl+O"); Add(file,CmdSave,"保存\tCtrl+S");
        Add(file,CmdSaveAs,"另存为...\tCtrl+Alt+S"); Add(file,CmdSaveAll,"全部保存\tCtrl+Shift+S");
        file->AppendCheckItem(CmdCycleSave,"每 3 分钟保存已修改的普通文件（本次运行）");
        Add(file,CmdRenameFile,"重命名文件..."); Add(file,CmdDeleteFile,"移入回收站...");
        recentMenu_=new wxMenu(); file->AppendSubMenu(recentMenu_,"最近文件"); file->AppendSeparator();
        Add(file,CmdPageSetup,"页面设置..."); Add(file,CmdPrintSettings,"打印设置…"); Add(file,CmdPrintPreview,"打印预览...");
        Add(file,CmdPrint,"打印...\tCtrl+P"); file->AppendCheckItem(CmdPrintColours,"彩色语法打印"); file->AppendSeparator();
        Add(file,CmdRevealCurrentFile,"在文件管理器中定位当前文件");
        Add(file,CmdOpenTerminal,"在终端中打开所在目录"); Add(file,CmdOpenPowerShell,"在 PowerShell 中打开所在目录");
        Add(file,CmdCurrentFolderWorkspace,"将当前文件所在目录加入工作区");
        Add(file,CmdDefaultViewer,"用默认程序打开当前文件");
        Add(file,CmdMoveNewInstance,"移到新实例"); Add(file,CmdLoadNewInstance,"载入新实例");
        file->AppendSeparator();
        Add(file,CmdClose,"关闭\tCtrl+W"); Add(file,CmdCloseAll,"全部关闭"); Add(file,CmdExit,"退出");
        auto *edit=new wxMenu(); Add(edit,CmdUndo,"撤销\tCtrl+Z"); Add(edit,CmdRedo,"重做\tCtrl+Y"); edit->AppendSeparator();
        Add(edit,CmdCut,"剪切\tCtrl+X"); Add(edit,CmdCopy,"复制\tCtrl+C"); Add(edit,CmdPaste,"粘贴\tCtrl+V"); Add(edit,CmdDelete,"删除\tDel"); Add(edit,CmdSelectAll,"全选\tCtrl+A");
        Add(edit,CmdPasteHtml,"粘贴 HTML 源码"); Add(edit,CmdPasteRtf,"粘贴 RTF 源码");
        auto *binary = new wxMenu;
        Add(binary,CmdCopyBinary,"复制二进制内容"); Add(binary,CmdCutBinary,"剪切二进制内容");
        Add(binary,CmdPasteBinary,"粘贴二进制内容"); edit->AppendSubMenu(binary,"二进制内容");
        Add(edit,CmdRedact,"遮盖选区为 █（按住 Shift 使用 ●）"); Add(edit,CmdRedactBullet,"遮盖选区为 ●");
        Add(edit,CmdCopyAllNames,"复制全部文件名"); Add(edit,CmdCopyAllPaths,"复制全部文件路径");
        Add(edit,CmdOpenSelectedFile,"打开选区或光标处的文件");
        Add(edit,CmdRevealSelectedPath,"在文件管理器中定位选区路径");
        edit->AppendCheckItem(CmdSystemReadOnly,"文件系统只读属性");
        auto *search=new wxMenu(); Add(search,CmdFind,"查找...\tCtrl+F"); Add(search,CmdReplace,"替换...\tCtrl+H"); Add(search,CmdFindNext,"查找下一个\tF3"); Add(search,CmdFindPrev,"查找上一个\tShift+F3"); Add(search,CmdGoto,"转到行...\tCtrl+G");
        Add(search,CmdSetFindNext,"选中文字查找下一处\tCtrl+F3"); Add(search,CmdSetFindPrevious,"选中文字查找上一处\tCtrl+Shift+F3");
        Add(search,CmdVolatileFindNext,"临时查找下一处\tCtrl+Alt+F3"); Add(search,CmdVolatileFindPrevious,"临时查找上一处\tCtrl+Alt+Shift+F3");
        Add(search,CmdFindCharacterRange,"查找字符范围...");
        Add(search,CmdIncrementalFind,"增量搜索\tCtrl+Alt+I");
        auto *selectionMenu = new wxMenu();
        auto *markMenu = new wxMenu();
        for (const auto &entry : extraCommands) {
            if (occurrenceCommandId(entry.command) || beginEndCommandId(entry.command)) Add(selectionMenu,entry.command,W(entry.label));
            if (markCommandId(entry.command)) Add(markMenu,entry.command,W(entry.label));
        }
        edit->AppendSubMenu(selectionMenu,"多选与范围选择");
        search->AppendSubMenu(markMenu,"五组标记");
        auto *changes = new wxMenu();
        Add(changes,CmdNextChange,"下一个修改块"); Add(changes,CmdPrevChange,"上一个修改块");
        Add(changes,CmdClearChangeHistory,"清除修改轨迹"); search->AppendSubMenu(changes,"修改轨迹");
        auto *view=new wxMenu(); Add(view,CmdWrap,"自动换行"); Add(view,CmdLineNumbers,"行号"); Add(view,CmdWhitespace,"空白字符"); Add(view,CmdEol,"换行符"); Add(view,CmdZoomIn,"放大\tCtrl++"); Add(view,CmdZoomOut,"缩小\tCtrl+-"); Add(view,CmdZoomReset,"重置缩放\tCtrl+0");
        auto *foldLevels = new wxMenu(),*unfoldLevels = new wxMenu();
        for (int n = 0;n < 8;++n) {
            Add(foldLevels,static_cast<Command>(CmdFoldLevel1+n),wxString::Format("第 %d 层",n+1));
            Add(unfoldLevels,static_cast<Command>(CmdUnfoldLevel1+n),wxString::Format("第 %d 层",n+1));
        }
        view->AppendSubMenu(foldLevels,"按层折叠"); view->AppendSubMenu(unfoldLevels,"按层展开");
        view->AppendCheckItem(CmdNonPrinting,"显示不可打印字符");
        view->AppendCheckItem(CmdControlCharacters,"显示控制字符与 Unicode 换行");
        Add(view,CmdTextRTL,"文字从右到左"); Add(view,CmdTextLTR,"文字从左到右");
        view->AppendCheckItem(CmdPostIt,"便签模式");
        Add(view,CmdPinTab,"固定 / 取消固定当前标签"); Add(view,CmdTabColor,"标签颜色...");
        auto *tabColours = new wxMenu;
        for (int n = 0;n < 5;++n) Add(tabColours,static_cast<Command>(CmdTabColor1+n),wxString::Format("颜色 %d",n+1));
        Add(tabColours,CmdTabColorNone,"去除颜色"); view->AppendSubMenu(tabColours,"原版标签颜色");
        view->AppendSeparator();
        Add(view,CmdWorkspace,"打开文件夹工作区...");
        Add(view,CmdWorkspaceRefresh,"刷新工作区");
        auto *projects = new wxMenu();
        Add(projects,CmdProjectNew,"新建项目…"); Add(projects,CmdProjectRename,"重命名项目…");
        Add(projects,CmdProjectRemove,"移除项目"); Add(projects,CmdProjectAddFolder,"添加虚拟文件夹…");
        Add(projects,CmdProjectAddFile,"添加文件…"); Add(projects,CmdProjectRenameNode,"重命名项目节点…");
        Add(projects,CmdProjectAddDirectory,"递归添加目录中的文件…"); Add(projects,CmdProjectModifyFilePath,"修改文件引用路径…");
        Add(projects,CmdProjectRemoveNode,"移除节点"); Add(projects,CmdProjectMoveUp,"上移"); Add(projects,CmdProjectMoveDown,"下移"); projects->AppendSeparator();
        Add(projects,CmdWorkspaceNew,"新建工作区"); Add(projects,CmdWorkspaceImport,"打开工作区…");
        Add(projects,CmdWorkspaceReload,"重新载入工作区"); Add(projects,CmdWorkspaceSave,"保存工作区");
        Add(projects,CmdWorkspaceSaveAs,"工作区另存为…"); Add(projects,CmdWorkspaceSaveCopy,"保存工作区副本…");
        Add(projects,CmdFindInProject,"搜索项目…"); view->AppendSubMenu(projects,"项目管理");
        view->AppendCheckItem(CmdProjectPanel1,"项目面板 1"); view->AppendCheckItem(CmdProjectPanel2,"项目面板 2");
        view->AppendCheckItem(CmdProjectPanel3,"项目面板 3");
        view->AppendCheckItem(CmdDocumentList,"文档列表");
        view->AppendCheckItem(CmdFunctionList,"函数 / 标题导航");
        view->AppendCheckItem(CmdSidebar,"工作区侧栏");
        auto *focusPanels = new wxMenu;
        for (int index = 0;index < 3;++index)
            Add(focusPanels,static_cast<Command>(CmdFocusProjectPanel1+index),wxString::Format("切换到项目面板 %d",index+1));
        Add(focusPanels,CmdFocusSidebar,"切换到文件工作区");
        Add(focusPanels,CmdFocusFunctionList,"切换到函数列表");
        Add(focusPanels,CmdFocusDocumentList,"切换到文档列表");
        view->AppendSubMenu(focusPanels,"切换到面板");
        view->AppendCheckItem(CmdDocumentMap,"文档地图");
        view->AppendCheckItem(CmdDualView,"双视图");
        view->AppendCheckItem(CmdDualHorizontal,"上下分割");
        Add(view,CmdMoveOtherView,"移动到另一视图"); Add(view,CmdCloneOtherView,"克隆到另一视图");
        Add(view,CmdSwitchView,"切换到另一视图\tF8");
        view->AppendCheckItem(CmdSyncScroll,"同步纵向滚动");
        view->AppendCheckItem(CmdSyncHorizontal,"同步横向滚动");
        view->AppendCheckItem(CmdSyncZoom,"同步缩放");
        view->AppendCheckItem(CmdSearchResults,"搜索结果面板");
        view->AppendCheckItem(CmdCharacterPanel,"字符面板");
        view->AppendCheckItem(CmdClipboardHistory,"剪贴板历史");
        view->AppendCheckItem(CmdDistractionFree,"专注模式");
        view->AppendCheckItem(CmdIndentGuides,"显示缩进参考线");
        view->AppendCheckItem(CmdWrapSymbols,"显示自动换行符号");
        view->AppendCheckItem(CmdToolbar,"显示工具栏"); view->AppendCheckItem(CmdStatusbar,"显示状态栏");
        view->AppendCheckItem(CmdTabbar,"显示标签栏"); Add(view,CmdAllSymbols,"显示全部空白与换行符");
#if defined(__WXMSW__) && wxUSE_TASKBARICON
        view->AppendCheckItem(CmdMinimizeToTray,"最小化到系统托盘（本次运行）");
#endif
        auto *tools=new wxMenu();
        Add(tools,CmdSettings,"设置...");
#ifdef _WIN32
        Add(tools,CmdFileAssociations,"文件关联…");
#endif
        Add(tools,CmdImportNppConfiguration,"导入 Notepad++ 配置...");
        Add(tools,CmdCompletePath,"补全文件路径\tCtrl+Alt+Space");
        Add(tools,CmdOpenUrl,"打开光标处链接"); Add(tools,CmdCopyLink,"复制光标处链接"); Add(tools,CmdInternetSearch,"选区联网搜索");
        Add(tools,CmdSearchEngine,"搜索引擎设置…"); Add(tools,CmdBrowserChoose,"选择预览浏览器…");
        Add(tools,CmdBrowserPreview,"在指定浏览器中预览当前文件");
        auto *browsers = new wxMenu;
        Add(browsers,CmdBrowserFirefox,"Firefox"); Add(browsers,CmdBrowserChrome,"Chrome");
        Add(browsers,CmdBrowserEdge,"Edge"); Add(browsers,CmdBrowserIE,"Internet Explorer");
        tools->AppendSubMenu(browsers,"在浏览器中预览");
        Add(tools,CmdManageExternalTools,"外部工具...");
        Add(tools,CmdBatchRules,"多规则查找与替换…");
        Add(tools,CmdBatchRename,"目录批量重命名…");
        Add(tools,CmdBatchEncoding,"目录批量转码…");
        Add(tools,CmdScriptPlugins,"Lua 脚本插件...");
        Add(tools,CmdCompareFiles,"比较两个文件...");
        Add(tools,CmdCompareCurrent,"当前文档与文件比较...");
        Add(tools,CmdCompareFolders,"比较两个目录...");
        Add(tools,CmdOpenPaged,"磁盘分页打开文件...");
        Add(tools,CmdOpenHex,"十六进制打开文件...");
        Add(tools,CmdRecoverPaged,"恢复未保存的分页文件...");
        Add(tools,CmdMarkdownPreview,"Markdown 预览");
        Add(tools,CmdHashFile,"计算磁盘文件哈希...");
        for (const auto &item : std::vector<std::tuple<const char *,Command,Command,Command>>{
            {"MD5",CmdGenerateMd5,CmdFileMd5,CmdCopyMd5Hash},{"SHA-256",CmdGenerateSha256,CmdFileSha256,CmdCopySha256Hash},
            {"SHA-1",CmdGenerateSha1,CmdFileSha1,CmdCopySha1Hash},{"SHA-512",CmdGenerateSha512,CmdFileSha512,CmdCopySha512Hash}}) {
            auto *hash = new wxMenu();
            Add(hash,std::get<1>(item),"生成文本哈希…");
            Add(hash,std::get<2>(item),"从文件生成…");
            Add(hash,std::get<3>(item),"选区哈希到剪贴板");
            tools->AppendSubMenu(hash,std::get<0>(item));
        }
        auto *convert = new wxMenu();
        for (const auto &entry : std::vector<std::pair<Command,const char *>>{
            {CmdFormatJson,"格式化 JSON"},{CmdFormatXml,"格式化 XML"},{CmdFormatJavascript,"格式化 JavaScript / JSX"},
            {CmdBase64Encode,"Base64 编码"},{CmdBase64Decode,"Base64 解码"},
            {CmdUrlEncode,"URL 百分号编码"},{CmdUrlDecode,"URL 百分号解码"},{CmdSha256,"计算 SHA-256"},
            {CmdMd5,"计算 MD5"},{CmdSha1,"计算 SHA-1"},{CmdSha3,"计算 SHA3-256"},{CmdCrc32,"计算 CRC32"},
            {CmdSha512,"计算 SHA-512"}})
            Add(convert,entry.first,W(entry.second));
        tools->AppendSubMenu(convert,"格式化与转换（选区或全文）");
        tools->AppendSeparator();
        for(const char *group:{"会话与文件","编码","搜索结果","文本处理","书签与折叠","宏","代码补全","视图"}) {
            auto *sub=new wxMenu(); for(const auto &entry:extraCommands)
                if (entry.command != CmdCopyLink && entry.command != CmdBatchRules &&
                    entry.command != CmdBatchRename && entry.command != CmdBatchEncoding &&
                    std::string(extraCommandGroup(entry.command))==group) Add(sub,entry.command,W(entry.label));
            tools->Append(wxID_ANY,W(group),sub);
        }
        auto *languages=new wxMenu();
        for(int i=0;i<20;++i) Add(languages,static_cast<Command>(CmdLanguageBase+i),W(languageChoices[i].label));
        auto *moreLanguages = new wxMenu();
        wxMenu *group = nullptr; int groupNumber = 0;
        for(int i=20;i<languageChoiceCount;++i) {
            if ((i-20)%20 == 0) {
                group = new wxMenu();
                ++groupNumber;
                moreLanguages->AppendSubMenu(group,wxString::Format("语言 %d–%d",groupNumber*20-19,std::min(groupNumber*20,languageChoiceCount-20)));
            }
            Add(group,static_cast<Command>(CmdLanguageBase+i),W(languageChoices[i].label));
        }
        languages->AppendSubMenu(moreLanguages,"更多语言");
        languages->AppendSeparator(); Add(languages,CmdCustomLanguages,"定义自定义语言..."); Add(languages,CmdChooseCustomLanguage,"使用自定义语言...");
        Add(languages,CmdDefaultCustomLanguage,"User Defined（临时模板）");
        Add(languages,CmdOpenUdlDirectory,"打开自定义语言目录");
        Add(languages,CmdUdlCollection,"获取更多自定义语言...");
        auto *font=new wxMenu(); auto *sizes=new wxMenu(); for(int s=6;s<=72;++s) Add(sizes,static_cast<Command>(CmdFontSizeBase+s),wxString::Format("%d pt",s)); font->Append(wxID_ANY,"字号",sizes);
        for(int i=0;i<8;++i) Add(font,static_cast<Command>(CmdFontWeightBase+i),wxString::Format("Weight %d",(i+1)*100)); Add(font,CmdFontItalic,"切换斜体");
        windowMenu_=new wxMenu();
        AddWindowActions(windowMenu_);
        runMenu_=new wxMenu(); RefreshRunMenu();
        bar->Append(file,"文件"); bar->Append(edit,"编辑"); bar->Append(search,"搜索"); bar->Append(view,"视图"); bar->Append(tools,"代码工具"); bar->Append(runMenu_,"运行"); bar->Append(languages,"语言"); bar->Append(font,"字体"); bar->Append(windowMenu_,"窗口");
        bar = arrangeOriginalMenus(bar,recentMenu_,menuIdentities_,submenuKeys_,nppMenuCommand);
        for (size_t n = 0;n < menuIdentities_.size();++n) {
            if (menuIdentities_[n] == nppMenuIdentity("Window")) windowMenu_ = bar->GetMenu(n);
            if (menuIdentities_[n] == nppMenuIdentity("run")) runMenu_ = bar->GetMenu(n);
            if (menuIdentities_[n] == nppMenuIdentity("macro")) macroMenu_ = bar->GetMenu(n);
        }
        SetMenuBar(bar);
        recentParent_ = recentMenu_->GetParent();
        if (recentParent_) for (size_t n = 0;n < recentParent_->GetMenuItemCount();++n) {
            auto *item = recentParent_->FindItemByPosition(n);
            if (item->GetSubMenu() == recentMenu_) { recentEntry_ = item; recentPosition_ = n; break; }
        }
        RefreshRecentFiles();
        CollectShortcuts();
    }

void MainFrame::RefreshRecentFiles() {
        if (!recentParent_ || !recentEntry_) return;
        for (auto *item : recentItems_) item->GetMenu()->Destroy(item);
        recentItems_.clear();
        const auto &settings = app_.settings();
        const auto &files = app_.recentFiles();
        if (const auto text = settings.submenuTranslations.find("file-recentFiles");text != settings.submenuTranslations.end())
            recentEntry_->SetItemLabel(W(text->second));
        const bool submenu = settings.recentFilesInSubMenu && !files.empty();
        if (!submenu && !detachedRecentEntry_)
            detachedRecentEntry_.reset(recentParent_->Remove(recentEntry_));
        else if (submenu && detachedRecentEntry_) {
            recentEntry_->SetMenu(recentParent_);
            recentParent_->Insert(std::min(recentPosition_,recentParent_->GetMenuItemCount()),detachedRecentEntry_.release());
        }
        auto *menu = submenu ? recentMenu_ : recentParent_;
        size_t position = submenu ? 0 : std::min(recentPosition_,menu->GetMenuItemCount());
        if (!submenu && files.empty()) return;
        const auto append = [&](int id,const wxString &label) {
            auto *item = menu->Insert(position++,id,label); recentItems_.push_back(item); return item;
        };
        const auto action = [&](Command command,const char *fallback) {
            const auto text = settings.commandTranslations.find(command);
            return text == settings.commandTranslations.end() ? W(fallback) : W(text->second);
        };
        append(CmdOpenAllRecentFiles,action(CmdOpenAllRecentFiles,"打开全部最近文件"));
        append(CmdClearRecentFiles,action(CmdClearRecentFiles,"清空最近文件列表"));
        recentItems_.push_back(menu->InsertSeparator(position++));
        for (size_t n = 0;n < files.size() && n < recentFileMaximum;++n)
            append(CmdRecentBase+static_cast<int>(n),recentFileMenuLabel(files[n],n,settings));
        if (!submenu) recentItems_.push_back(menu->InsertSeparator(position++));
    }

 void MainFrame::Add(wxMenu *menu,Command command,const wxString &label) { menu->Append(static_cast<int>(command),label); }

 void MainFrame::AddWindowActions(wxMenu *menu) {
        Add(menu,CmdWindowManager,"窗口管理…");
        auto *sorting = new wxMenu();
        int command = CmdWindowNameAsc;
        for (const auto &label : {"文件名升序","文件名降序","路径升序","路径降序","类型升序","类型降序",
            "字节数升序","字节数降序","修改时间升序","修改时间降序"})
            Add(sorting,static_cast<Command>(command++),W(label));
        menu->AppendSubMenu(sorting,"排序标签");
        Add(menu,CmdDocumentSwitcher,"切换文档\tCtrl+Tab");
        Add(menu,CmdPreviousDocumentSwitcher,"反向切换文档\tCtrl+Shift+Tab");
        Add(menu,CmdTabDropdown,"当前视图标签列表…");
        Add(menu,CmdNextTab,"下一个标签"); Add(menu,CmdPrevTab,"上一个标签");
        Add(menu,CmdFirstTab,"第一个标签"); Add(menu,CmdLastTab,"最后一个标签");
        auto *tabs = new wxMenu();
        for (int n = 0;n < 9;++n) Add(tabs,static_cast<Command>(CmdTab1+n),wxString::Format("标签 %d",n+1));
        menu->AppendSubMenu(tabs,"选择标签");
        Add(menu,CmdTabForward,"向右移动标签"); Add(menu,CmdTabBackward,"向左移动标签");
        Add(menu,CmdTabMoveFirst,"移到首位"); Add(menu,CmdTabMoveLast,"移到末位");
    }

#if defined(__WXMSW__) && wxUSE_TASKBARICON
bool MainFrame::TryTray(int reason) {
    if (!(trayMode_ & reason) || automaticRun_ || !CanAcceptForwardedFiles()) return false;
    if (!tray_) SetTrayMode(true);
    else if (!tray_->ensureInstalled()) SetTrayMode(false);
    if (!tray_) return false;
    Hide();
    return true;
}

void MainFrame::SetTrayMode(bool enabled) {
    if (!enabled) {
        trayMode_ = 0;
        tray_.reset();
    } else if (!tray_) {
        auto icon = std::make_unique<TrayIcon>([this](TrayIcon::Action action) {
            // The shell popup must have finished dispatching before removing its icon.
            CallAfter([this,action] {
                if (!tray_ || closing_ || IsBeingDeleted()) return;
                if (!IsShown()) Show();
                if (IsIconized()) Iconize(false);
                Raise();
                if (action == TrayIcon::Action::Disable) { SetTrayMode(false); return; }
                if (action == TrayIcon::Action::Exit) { quit(); return; }
                if (action == TrayIcon::Action::Restore || !CanAcceptForwardedFiles()) return;
                wxCommandEvent event(wxEVT_MENU,action == TrayIcon::Action::Open ? CmdOpen : CmdNew);
                OnMenu(event);
                if (action == TrayIcon::Action::NewAndPaste && !ActiveDisk()) {
                    wxCommandEvent paste(wxEVT_MENU,CmdPaste);
                    OnMenu(paste);
                }
            });
        });
        if (icon->ensureInstalled()) tray_ = std::move(icon);
        else { trayMode_ = 0; setStatus("无法创建系统托盘图标，保留普通窗口操作。"); }
    }
    MenuBar()->Check(CmdMinimizeToTray,(trayMode_ & 1) != 0);
}
#endif

void MainFrame::OnMenu(wxCommandEvent &event) {
        if (app_.macroPlaying() && !macroHostDispatch_) return;
        if (event.GetId() == CmdRedact && wxGetKeyState(WXK_SHIFT)) event.SetId(CmdRedactBullet);
        if (event.GetId() == CmdIncrementalFind) { showIncrementalFind(); return; }
        if (sessionIOBusy_ || tabGroupBusy_) return;
        if(event.GetId()==CmdExit || event.GetId()==wxID_EXIT){quit();return;}
        const int command = event.GetId();
        const bool sidebarProject = event.GetEventObject() == workspace_;
#ifdef _WIN32
        if (command == CmdFileAssociations) {
            FileAssociationDialog dialog(this); dialog.ShowModal(); return;
        }
#endif
#if defined(__WXMSW__) && wxUSE_TASKBARICON
        if (command == CmdMinimizeToTray) {
            trayMode_ ^= 1; SetTrayMode(trayMode_ != 0); return;
        }
#endif
        if (command >= NppMenuMessageBase && command < NppMenuMessageBase+100) {
            ImportedShortcut binding; binding.message = nppEditorMessage(command-NppMenuMessageBase+42000);
            if (binding.message) PerformImported(binding);
            return;
        }
        App::MacroCaptureGuard macroCapture(app_,app_.recordApplicationCommand(static_cast<Command>(command)));
        switch (command) {
        case CmdCycleSave:
            if (cycleSave_.IsRunning()) cycleSave_.Stop();
            else if (!app_.savingForbidden()) cycleSave_.Start(3*60*1000);
            MenuBar()->Check(CmdCycleSave,cycleSave_.IsRunning());
            setStatus(cycleSave_.IsRunning() ? "已开启定时保存，跳过新建、只读、分页和外部已修改文件。" :
                app_.savingForbidden() ? "当前实例禁止保存。" : "已关闭定时保存。");
            return;
        case CmdBatchRules: {
            NddRulesDialog dialog(this,[this](const auto &rules,auto action,uint64_t &count,std::string &error) {
                return RunBatchRules(rules,action,count,error);
            },app_.settings());
            dialog.ShowModal(); return;
        }
        case CmdBatchRename: case CmdBatchEncoding: {
            if (app_.savingForbidden()) { alert("此实例启动时禁止写入文件，目录批处理未执行。"); return; }
            NddDirectoryDialog dialog(this,command == CmdBatchEncoding,BatchBlockedFiles(),app_.settings());
            dialog.ShowModal(); return;
        }
        case CmdCheckUpdate: CheckUpdates(0); return;
        case CmdUpdateProxy: {
            const auto settingsPath = (std::filesystem::u8path(stateDirectory())/"updater.ini").u8string();
            wxFileConfig config({}, {},W(settingsPath),{},wxCONFIG_USE_LOCAL_FILE);
            config.DisableAutoSave();
            const auto proxy = U(config.Read("proxy",""));
            UpdateProxyDialog dialog(this,proxy,app_.settings());
            if (dialog.ShowModal() == wxID_OK) {
                if (!app_.canWriteState()) { alert("当前配置目录不可写，代理设置未保存。"); return; }
                config.Write("proxy",W(dialog.value()));
                wxStringOutputStream stream; std::string failure;
                if (!config.Save(stream) || !writeFileAtomic(settingsPath,U(stream.GetString()),failure))
                    alert("更新代理设置写入失败。\n"+failure);
            }
            return;
        }
        case CmdValidateCommands: {
            std::string error; if (!ApproveCommands(error) && !error.empty()) alert(error); return;
        }
        case CmdOpenUdlDirectory: {
            const auto folder = std::filesystem::u8path(stateDirectory())/"userDefineLangs";
            std::error_code ec; std::filesystem::create_directories(folder,ec);
            if (ec) { alert("无法创建自定义语言目录："+ec.message()); return; }
            std::string error; if (!FileLaunch(false,folder.u8string(),error)) alert(error);
            return;
        }
        case CmdUdlCollection: {
            std::string error;
            if (!openWebAddress("https://github.com/notepad-plus-plus/userDefinedLanguages",{},error)) alert(error);
            return;
        }
        case CmdEditContextMenu: {
            std::string error; if (!EditContextMenu(error)) alert(error); return;
        }
        case CmdCommandLineHelp: case CmdDebugInfo: case CmdAbout: {
            const std::string text = command == CmdCommandLineHelp ? startupHelpText() :
                command == CmdDebugInfo ? DebugInformation() :
                std::string("NotepadSharp " NOTEPADSHARP_VERSION "\n\n")+
                "跨平台文本与代码编辑器\n\n"
                "基于 Scintilla、Lexilla 和 wxWidgets。\n"
                "本应用使用 GNU GPL version 3（GPL-3.0-only）。\n"
                "批处理工具移植自 cxasm 及贡献者的 Notepad--。\n"
                "来源：https://github.com/cxasm/notepad--\n"
                "本应用源码：https://github.com/Wenbo-Zhong/notepadSharp\n"
                "Notepad++ 兼容词库、工具栏资源及行为参考来自 Notepad++ 项目。\n"
                "完整许可证和来源说明随应用放在 licenses 目录；源码中见 COPYING、LICENSE.txt 与 third_party。\n\n"
                "帮助菜单提供原版 Notepad++ 文档与社区入口。\n"
                "本应用支持的启动参数请查看「命令行参数」。";
            InformationDialog dialog(this,command == CmdCommandLineHelp ? "命令行参数" :
                command == CmdDebugInfo ? "调试信息" : "关于 NotepadSharp",W(text),app_.settings(),
                command == CmdDebugInfo ? "DebugInfo" : "");
            dialog.ShowModal(); return;
        }
        case CmdNppHome: case CmdNppProject: case CmdNppManual: case CmdNppCommunity: {
            const char *url = command == CmdNppHome ? "https://notepad-plus-plus.org/" :
                command == CmdNppProject ? "https://github.com/notepad-plus-plus/notepad-plus-plus/" :
                command == CmdNppManual ? "https://npp-user-manual.org/" : "https://community.notepad-plus-plus.org/";
            std::string error; if (!openWebAddress(url,{},error)) alert(error); return;
        }
        default: break;
        }
        if (command == CmdMacroStart || command == CmdMacroStop || command == CmdMacroPlay ||
            command == CmdMacroRepeat || command == CmdMacroToEnd || command == CmdMacroSave ||
            command == CmdMacroLoad || command == CmdMacroName || command == CmdMacroLibrary || command == CmdMacroDelete) {
            app_.onCommand(static_cast<Command>(command)); return;
        }
        if (command == CmdPinTab) {
            if (auto *disk = ActiveDisk(); disk && disk->busy()) { setStatus("请等待分页任务完成后调整标签。"); return; }
            windowCommand(TabPinned(SelectedId()) ? CmdTabMoveLast : CmdTabMoveFirst);
            if (auto *disk = ActiveDisk()) disk->dispatchCommand(command);
            else app_.onCommand(CmdPinTab);
            RefreshVerticalTabs(); return;
        }
        if (BrowserCommand(static_cast<Command>(command))) return;
        if ((command >= CmdOpenSelectedFile && command <= CmdLoadNewInstance) ||
            command == CmdOpenTerminal || command == CmdOpenPowerShell) {
            app_.onCommand(static_cast<Command>(command)); return;
        }
        if ((command >= CmdFocusProjectPanel1 && command <= CmdFocusDocumentList) ||
            (command >= CmdTab1 && command <= CmdPreviousDocumentSwitcher) || command == CmdTabDropdown ||
            (command >= CmdTabMoveFirst && command <= CmdTabMoveLast) ||
            (command >= CmdOriginalWindowTabBase && command < CmdOriginalWindowTabBase+40)) {
            app_.onCommand(static_cast<Command>(command)); return;
        }
        if (command == CmdToolbar || command == CmdStatusbar || command == CmdTabbar) {
            auto s = app_.settings();
            bool &value = command == CmdToolbar ? s.toolbarVisible : command == CmdStatusbar ? s.statusbarVisible : s.tabbarVisible;
            value = command == CmdTabbar && startupHideTabbar_ ? true : !value;
            if (command == CmdTabbar) startupHideTabbar_ = false;
            app_.setSettings(s); return;
        }
        if (distractionFree_ && (command == CmdFullScreen || command == CmdMoveOtherView ||
            command == CmdCloneOtherView || command == CmdDualHorizontal || command == CmdDualView ||
            command == CmdSwitchView)) toggleDistractionFree();
        if (command == CmdReadOnlyAll || command == CmdClearReadOnlyAll) {
            app_.onCommand(static_cast<Command>(command));
            for (const auto &[id,disk] : diskDocs_) disk->setUserReadOnly(command == CmdReadOnlyAll);
            return;
        }
        if (command == CmdMoveOtherView || command == CmdCloneOtherView) { TransferView(command == CmdCloneOtherView); return; }
        if (command == CmdDualHorizontal) {
            dualHorizontal_ = !dualHorizontal_;
            auto s = app_.settings(); s.splitHorizontal = dualHorizontal_; app_.setSettings(s);
            if (!viewSplitter_->IsSplit()) TransferView(true);
            ApplyViews(); return;
        }
        if (command == CmdSwitchView) {
            auto *other = tabGroups_[tabs_ == tabGroups_[0] ? 1 : 0];
            if (other->GetPageCount()) { tabs_ = other; ActivateSelected(); }
            return;
        }
        if (const auto found = runCommands_.find(command); found != runCommands_.end()) { RunTool(found->second); return; }
        if (const auto found = macroCommands_.find(command); found != macroCommands_.end()) {
            const auto name = found->second; app_.runNamedMacro(name); return;
        }
        if (const auto found = importedCommands_.find(command); found != importedCommands_.end()) { PerformImported(found->second); return; }
        if (const auto found = windowCommands_.find(command); found != windowCommands_.end()) { SelectDocument(found->second); return; }
        if (command == CmdEncodingAll) {
            const auto current = ActiveDisk() ? ActiveDisk()->document() : nullptr;
            const auto encoding = promptEncoding(current ? current->encoding() : app_.documentEncoding(app_.activeDocument()),false);
            std::string error;
            if (!encoding.empty() && !ConvertAllEncoding(encoding,error)) alert(error);
            return;
        }
        if (command == CmdNextTab || command == CmdPrevTab) {
            app_.onCommand(static_cast<Command>(command)); return;
        }
        if (command == CmdClose || command == CmdCloseAll || command == CmdCloseOthers ||
            command == CmdCloseLeft || command == CmdCloseRight || command == CmdCloseUnchanged || command == CmdCloseButPinned) {
            const bool allViews = command == CmdCloseAll || command == CmdCloseButPinned;
            const auto ids = allViews ? TabOrder() : GroupOrder(tabs_); std::vector<int> close;
            const auto selected = std::find(ids.begin(),ids.end(),SelectedId());
            const auto documents = app_.documents();
            for (auto it = ids.begin();it != ids.end();++it) {
                const auto doc = std::find_if(documents.begin(),documents.end(),[&](const auto &d) { return d.id == *it; });
                const bool pinned = diskDocs_.count(*it) ? diskDocs_.at(*it)->pinned() : doc != documents.end() && doc->pinned;
                if (pinned && command == CmdCloseButPinned) continue;
                const bool unchanged = diskDocs_.count(*it) ? !diskDocs_.at(*it)->hasUnsavedChanges() :
                    doc != documents.end() && (!doc->modified || (doc->path.empty() && !app_.documentLength(*it)));
                if ((command == CmdClose && it == selected) || allViews || (command == CmdCloseUnchanged && unchanged) ||
                    (command == CmdCloseOthers && it != selected) ||
                    (command == CmdCloseLeft && it < selected) || (command == CmdCloseRight && it > selected)) close.push_back(*it);
            }
            if (app_.macroRecording())
                tabMacroCapture_ = std::make_unique<App::MacroCaptureGuard>(app_,true);
            CloseTabs(std::move(close),0,allViews ? nullptr : tabs_,command == CmdCloseUnchanged); return;
        }
        if (command == CmdSaveAll) {
            app_.onCommand(CmdSaveAll); return;
        }
        if ((command >= CmdFontSizeBase+6 && command <= CmdFontSizeBase+72) ||
            (command >= CmdFontWeightBase && command < CmdFontWeightBase+8) || command == CmdFontItalic) {
            app_.onCommand(static_cast<Command>(command));
            for (const auto &[id,frame] : diskDocs_) frame->refreshAppearance();
            return;
        }
        if (auto *disk = ActiveDisk()) {
            if (command == CmdCopyFullPath || command == CmdCopyFileName || command == CmdCopyDirectory) {
                const auto path = std::filesystem::u8path(disk->path().empty() ? disk->bufferName() : disk->path());
                const auto text = command == CmdCopyFullPath ? path.u8string() :
                    command == CmdCopyFileName ? path.filename().u8string() : path.parent_path().u8string();
                if (wxTheClipboard->Open()) { wxTheClipboard->SetData(new wxTextDataObject(W(text))); wxTheClipboard->Close(); }
                return;
            }
            if ((command == CmdFind || command == CmdReplace) && !disk->binaryMode()) {
                disk->prepareSearchSeed([this,disk,command](const FindRequest &seed) {
                    if (ActiveDisk() != disk) return;
                    search_->ShowFor(seed,command == CmdReplace,[this](const FindRequest &request) {
                        PerformDocumentSearch(request);
                    });
                });
                return;
            }
            // Only application/workspace commands may bypass the selected document.
            switch (command) {
            case CmdNew: case CmdOpen: case CmdOpenPaged: case CmdOpenHex: case CmdRecoverPaged:
            case CmdSaveSession: case CmdLoadSession: case CmdReopenClosed:
            case CmdOpenAllRecentFiles: case CmdClearRecentFiles:
            case CmdFindInFolder: case CmdReplaceInFolder: case CmdFindInProject: case CmdFindAllOpen:
            case CmdNextResult: case CmdPrevResult: case CmdCancelSearch: case CmdSearchResults:
            case CmdSettings: case CmdStyleSettings: case CmdShortcutSettings: case CmdPrintNow:
            case CmdFocusSearchResults: case CmdColumnModeTip:
            case CmdImportNppConfiguration: case CmdPageSetup: case CmdPrintSettings: case CmdPrintColours: case CmdHashFile:
            case CmdGenerateMd5: case CmdGenerateSha256: case CmdGenerateSha1: case CmdGenerateSha512:
            case CmdFileMd5: case CmdFileSha256: case CmdFileSha1: case CmdFileSha512:
            case CmdWorkspace: case CmdWorkspaceRefresh: case CmdDocumentList: case CmdFunctionList:
            case CmdCopyAllNames: case CmdCopyAllPaths:
            case CmdDocumentMap: case CmdDualView: case CmdDualHorizontal:
            case CmdSyncScroll: case CmdSyncHorizontal: case CmdSyncZoom: case CmdSidebar:
            case CmdProjectNew: case CmdProjectRename: case CmdProjectRemove: case CmdProjectAddRoot: case CmdProjectRemoveRoot:
            case CmdProjectPanel1: case CmdProjectPanel2: case CmdProjectPanel3:
            case CmdProjectAddFolder: case CmdProjectAddFile: case CmdProjectRenameNode: case CmdProjectRemoveNode:
            case CmdProjectAddDirectory: case CmdProjectModifyFilePath:
            case CmdProjectMoveUp: case CmdProjectMoveDown:
            case CmdWorkspaceSave: case CmdWorkspaceImport: case CmdCompareFiles: case CmdCompareFolders: case CmdCompareCurrent:
            case CmdWorkspaceNew: case CmdWorkspaceReload: case CmdWorkspaceSaveAs: case CmdWorkspaceSaveCopy:
            case CmdHistory: case CmdMarkdownPreview: case CmdExternalTools: case CmdManageExternalTools:
            case CmdFullScreen: case CmdAlwaysOnTop: case CmdCustomLanguages: case CmdScriptPlugins:
            case CmdCharacterPanel: case CmdClipboardHistory: case CmdDistractionFree: case CmdPostIt: case CmdIndentGuides: case CmdWrapSymbols:
            case CmdToolbar: case CmdStatusbar: case CmdTabbar:
                break;
            default:
                if (command >= CmdRecentBase && command < CmdRecentBase+recentFileMaximum) break;
                if (!disk->dispatchCommand(command)) setStatus("此命令暂不适用于分页文档，可使用分页菜单中的全文操作。");
                return;
            }
        }
        switch (event.GetId()) {
        case CmdGenerateMd5: case CmdGenerateSha256: case CmdGenerateSha1: case CmdGenerateSha512: {
            const auto algorithm = command == CmdGenerateMd5 ? StreamArtifacts::Hash::Md5 :
                command == CmdGenerateSha1 ? StreamArtifacts::Hash::Sha1 :
                command == CmdGenerateSha512 ? StreamArtifacts::Hash::Sha512 : StreamArtifacts::Hash::Sha256;
            showTextHashGenerator(this,algorithm,app_.settings().resources,app_.settings()); return;
        }
        case CmdFileMd5: case CmdFileSha256: case CmdFileSha1: case CmdFileSha512: {
            const auto algorithm = command == CmdFileMd5 ? StreamArtifacts::Hash::Md5 :
                command == CmdFileSha1 ? StreamArtifacts::Hash::Sha1 :
                command == CmdFileSha512 ? StreamArtifacts::Hash::Sha512 : StreamArtifacts::Hash::Sha256;
            showFileHashDialog(this,algorithm,app_.settings()); return;
        }
        case CmdTabColor: {
            const int action = chooseItem("标签颜色",{"选择颜色","清除颜色"});
            if (action == 1) app_.setTabColor(-1);
            else if (action == 0) {
                wxColourDialog dialog(this);
                if (dialog.ShowModal() == wxID_OK) {
                    const auto c = dialog.GetColourData().GetColour(); app_.setTabColor((c.Red()<<16)|(c.Green()<<8)|c.Blue());
                }
            }
            return;
        }
        case CmdOpenPaged: case CmdOpenHex: {
            wxFileDialog d(this,"选择分页编辑的文件",{},{},"所有文件|*",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
            if (d.ShowModal() == wxID_OK) OpenDiskEditor(U(d.GetPath()),event.GetId() == CmdOpenHex);
            return;
        }
        case CmdRecoverPaged: {
            const auto files = DiskDocument::recoveryFiles(DiskCacheRoot());
            if (files.empty()) { alert("没有未保存的分页恢复文件。"); return; }
            const int choice = chooseItem("选择分页恢复索引",files);
            if (choice >= 0) OpenDiskEditor(files[choice],false,true);
            return;
        }
        case CmdPageSetup: {
            wxPageSetupDialog dialog(this,&pageSetup_);
            if (dialog.ShowModal() == wxID_OK) {
                const auto setup = dialog.GetPageSetupDialogData();
                auto settings = tools_;
                settings.print.paper = setup.GetPrintData().GetPaperId();
                settings.print.landscape = setup.GetPrintData().GetOrientation() == wxLANDSCAPE;
                settings.print.left = setup.GetMarginTopLeft().x; settings.print.top = setup.GetMarginTopLeft().y;
                settings.print.right = setup.GetMarginBottomRight().x; settings.print.bottom = setup.GetMarginBottomRight().y;
                if (PersistTools(settings)) pageSetup_ = setup;
            }
            return;
        }
        case CmdPrintSettings: {
            PrintSettingsDialog dialog(this,tools_.print,app_.settings());
            if (dialog.ShowModal() == wxID_OK) {
                auto settings = tools_; settings.print = dialog.settings(); PersistTools(settings);
                MenuBar()->Check(CmdPrintColours,tools_.print.syntaxColours);
            }
            return;
        }
        case CmdPrint: PrintDocument(false); return;
        case CmdPrintNow: QuickPrint(SelectedId()); return;
        case CmdPrintPreview: PrintDocument(true); return;
        case CmdHashFile: {
            wxFileDialog dialog(this,"选择要计算原始字节哈希的文件（包括二进制和大文件）",{},{},"所有文件|*",
                wxFD_OPEN|wxFD_FILE_MUST_EXIST);
            if (dialog.ShowModal() != wxID_OK) return;
            bool accepted = false; const auto algorithm = chooseHash(this,accepted);
            if (!accepted) return;
            std::string value,error; const auto path = U(dialog.GetPath());
            if (computeFileHash(this,path,algorithm,value,error)) showHash(this,algorithm,path+"（磁盘原始字节）",value);
            else alert(error);
            return;
        }
        case CmdPrintColours: {
            auto settings = tools_; settings.print.syntaxColours = !settings.print.syntaxColours;
            if (settings.print.syntaxColours && settings.print.colourMode == 2) settings.print.colourMode = 3;
            PersistTools(settings); MenuBar()->Check(CmdPrintColours,tools_.print.syntaxColours); return;
        }
        case CmdCustomLanguages: {
            customLanguages_->synchronize();
            auto &pane = projectManager_.GetPane(customLanguages_); pane.Show();
            projectManager_.Update(); customLanguages_->SetFocus();
            if (pane.IsFloating() && pane.frame) pane.frame->Raise();
            navigationDirty_ = true; return;
        }
        case CmdChooseCustomLanguage: {
            std::vector<std::string> names; for (const auto &l : app_.customLanguages()) names.push_back(l.name);
            const int i = chooseItem("选择自定义语言",names);
            if (i >= 0) app_.chooseCustomLanguage(names[i]); navigationDirty_ = true; return;
        }
        case CmdScriptPlugins: { ScriptPluginsDialog dialog(this,app_); dialog.ShowModal(); return; }
        case CmdCompareFolders: {
            LanguageWindow<wxDirDialog> a(this,"选择左侧目录"); if (a.ShowModal() != wxID_OK) return;
            LanguageWindow<wxDirDialog> b(this,"选择右侧目录"); if (b.ShowModal() != wxID_OK) return;
            (new DirectoryComparisonFrame(this,U(a.GetPath()),U(b.GetPath()),app_.settings().resources,
                app_.canWriteState() ? stateDirectory() : std::string()))->Show(); return;
        }
        case CmdCompareFiles: case CmdCompareCurrent: {
            CompareFile a,b; std::string error;
            const auto limits = app_.settings().resources;
            const bool current = event.GetId() == CmdCompareCurrent; const auto id = app_.activeDocument();
            if (current && ActiveDisk()) {
                auto *frame = ActiveDisk();
                FolderSnapshot snapshot;
                if (!frame->captureFolderSnapshot(snapshot,error)) { alert(error); return; }
                wxFileDialog d(this,"选择右侧文件",{},{},"所有文件|*",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
                if (d.ShowModal() != wxID_OK) return;
                const auto diskId = SelectedId();
                const auto version = snapshot.diskVersion;
                auto expected = std::make_shared<std::string>(version);
                (new DiskComparisonFrame(this,"当前文档",U(d.GetPath()),DiskCacheRoot(),{}, {},limits,snapshot.disk,
                    [this,diskId,expected](const DiskDocument &output,std::string &failure) {
                        if (!diskDocs_.count(diskId)) { failure = "源分页文档已关闭。"; return false; }
                        auto *source = diskDocs_.at(diskId);
                        if (!source->replaceSnapshot(*expected,output,failure)) return false;
                        // Publication loads the view asynchronously; capture the new
                        // revision from the fixed version string returned by the owner.
                        *expected = source->publishedVersion();
                        return true;
                    }))->Show(); return;
            }
            if (current) {
                if (!SnapshotDocument(id,a.text,error,ResourceLimits::mib(limits.printInputMiB))) { alert(error); return; }
                a.path = "当前文档"; a.exists = true; a.encoding = "UTF-8";
            } else {
                wxFileDialog d(this,"选择左侧文件",{},{},"所有文件|*",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
                if (d.ShowModal() != wxID_OK) return;
                a.path = U(d.GetPath());
            }
            wxFileDialog d(this,"选择右侧文件",{},{},"所有文件|*",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
            if (d.ShowModal() != wxID_OK) return;
            if (!current && (largeComparisonFile(a.path,limits) || largeComparisonFile(U(d.GetPath()),limits))) {
                (new DiskComparisonFrame(this,a.path,U(d.GetPath()),DiskCacheRoot(),{}, {},limits))->Show(); return;
            }
            if (current && (a.text.size() > ResourceLimits::mib(limits.toolInputMiB) || largeComparisonFile(U(d.GetPath()),limits))) {
                (new DiskComparisonFrame(this,"当前文档",U(d.GetPath()),DiskCacheRoot(),
                    [this,id](const std::string &expected,const std::string &text,std::string &failure) {
                        return app_.replaceSnapshot(id,expected,text,failure);
                    },a.text,limits))->Show(); return;
            }
            if (!current && !readCompareFile(a.path,a,error,limits)) { alert(error); return; }
            if (!readCompareFile(U(d.GetPath()),b,error,limits)) { alert(error); return; }
            ComparisonDialog dialog(this,std::move(a),std::move(b),current ?
                std::function<bool(const std::string &,const std::string &,std::string &)>([this,id](const std::string &expected,const std::string &text,std::string &error) { return app_.replaceSnapshot(id,expected,text,error); }) :
                std::function<bool(const std::string &,const std::string &,std::string &)>{},limits);
            dialog.ShowModal(); return;
        }
        case CmdExternalTools: ShowRunDialog(); return;
        case CmdManageExternalTools: {
            std::string error;
            const auto context = CurrentToolContext(error);
            if (!error.empty()) { alert(error); return; }
            ToolsDialog dialog(this,tools_,context,
                [this](const ToolSettings &settings) { return PersistTools(settings); },app_.settings().resources,
                [this] { return VerifyTools(); },app_.settings());
            dialog.ShowModal(); return;
        }
        case CmdMarkdownPreview: {
            const auto id = SelectedId();
            if (!id) return;
            std::string name,directory;
            if (diskDocs_.count(id)) {
                const auto path = std::filesystem::u8path(diskDocs_.at(id)->path());
                name = diskDocs_.at(id)->bufferName(); directory = path.parent_path().u8string();
            }
            for (const auto &doc : app_.documents()) if (doc.id == id) {
                name = doc.name; directory = std::filesystem::u8path(doc.path).parent_path().u8string();
            }
            (new MarkdownPreview(this,W(name),[this,id](std::string &text,std::string &error) {
                return SnapshotDocument(id,text,error,ResourceLimits::mib(app_.settings().resources.markdownInputMiB));
            },directory,[this] { return app_.settings().resources; },app_.settings()))->Show();
            return;
        }
        case CmdHistory: {
            if (ActiveDisk()) {
                FolderSnapshot snapshot; std::string error;
                if (!ActiveDisk()->captureFolderSnapshot(snapshot,error) ||
                    !sessionIO("保存当前分页历史版本",[&](DiskDocument::Progress &progress,std::string &failure) {
                        return app_.captureDiskVersion(*snapshot.disk,progress,failure);
                    },error)) { alert(error); return; }
            }
            HistoryDialog dialog(this,app_); dialog.ShowModal(); return;
        }
        case CmdSearchResults: ShowResults(!resultsSplitter_->IsSplit()); return;
        case CmdFocusSearchResults:
            ++tabChangeSerial_; ShowResults(true); results_->focusResults(); return;
        case CmdColumnModeTip:
            alertMessage(nativeMessage(app_.settings(),"ColumnModeTip","列选模式",
                "可以用以下三种方式选择矩形区域：\n\n"
                "1. 按住 Alt，用鼠标左键拖动。\n\n"
                "2. 按住 Alt+Shift，使用方向键。\n\n"
                "3. 把光标放到矩形起点，点击“编辑 → 开始/结束 按列选取”；"
                "移动到矩形终点，再执行一次同一命令。"));
            return;
        case CmdSettings: case CmdStyleSettings: case CmdShortcutSettings: {
            SettingsDialog dialog(this,app_.settings(),shortcutCommands_,
                command == CmdStyleSettings ? "语言样式" : command == CmdShortcutSettings ? "快捷键" : "");
            if (dialog.ShowModal()==wxID_OK) {
                if (app_.setSettings(dialog.result())) {
                    InstallShortcuts();
                    workspace_->setResourceLimits(app_.settings().resources);
                    for (const auto &[id,frame] : diskDocs_)
                        { frame->setResourceLimits(app_.settings().resources); frame->refreshAppearance(); }
                }
                else alert("设置无效，请选择 6–72 pt 字体并检查样式配置。");
            }
            return;
        }
        case CmdImportNppConfiguration: {
            wxFileDialog dialog(this,"导入 Notepad++ 配置（config / langs / shortcuts / contextMenu / stylers）","","","XML (*.xml)|*.xml",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
            if (dialog.ShowModal() != wxID_OK) return;
            std::string error;
            NppImportReport report;
            if (!importNppConfiguration(U(dialog.GetPath()),report,error)) { alert(error); return; }
            setStatus(report.preferences ? "原版配置已导入，迁移 "+std::to_string(report.preferences)+" 项偏好。" : "原版配置已导入。");
            if (!report.omitted.empty()) showInterfaceMessage(this,W(report.text()),"配置迁移结果",wxOK|wxICON_INFORMATION);
            return;
        }
        case CmdWorkspace: {
            const auto path = chooseNativeDirectory(this,app_.settings(),dialogAttribute(app_.settings(),
                "Panels/FolderAsWorkspace/SelectFolderFromBrowserString","name","打开文件夹工作区"));
            if (!path.empty()) { workspace_->setFolder(path); ShowWorkspace(true); ApplyViews(); Layout(); }
            return;
        }
        case CmdWorkspaceRefresh: workspace_->refreshFolder(); return;
        case CmdProjectPanel1: case CmdProjectPanel2: case CmdProjectPanel3: {
            const size_t panel=event.GetId()-CmdProjectPanel1;
            ShowProjectPanel(panel,!projectManager_.GetPane(projectPanels_[panel]).IsShown()); return;
        }
        case CmdProjectNew: {
            auto *panel=ActiveProjectPanel(); std::string error;
            LanguageWindow<wxTextEntryDialog> dialog(this,W(dialogAttribute(app_.settings(),
                "Panels/ProjectManager/NewProjectName","name","项目名称")),W(panel->commandLabel(command,"新建项目")));
            dialog.SetLayoutDirection(GetLayoutDirection());
            const auto name = dialog.ShowModal() == wxID_OK ? U(dialog.GetValue()) : std::string{};
            if (!name.empty()) {
                if (sidebarProject) { if (workspace_->addProject(name)) ShowWorkspace(true); }
                else { const bool ok=panel->model().addProject(name,error); panel->updated(ok,error); if (ok) ShowProjectPanel(activeProjectPanel_); }
            }
            return;
        }
        case CmdProjectRename: {
            const auto project = sidebarProject ? ChooseWorkspaceProject() : ChooseProject(); if (project == SIZE_MAX) return;
            auto *panel=ActiveProjectPanel(); std::string error;
            const auto &model = sidebarProject ? workspace_->workspace() : panel->workspace();
            const auto name = promptText(panel->commandLabel(command,"重命名项目"),model.projects()[project].name);
            if (!name.empty()) {
                if (sidebarProject) workspace_->renameProject(project,name);
                else { const auto ok=panel->model().renameProject(project,name,error); panel->updated(ok,error); }
            }
            return;
        }
        case CmdProjectRemove: {
            const auto project = sidebarProject ? ChooseWorkspaceProject() : ChooseProject();
            if (project != SIZE_MAX && ConfirmProjectRemoval(project,SIZE_MAX,sidebarProject ? &workspace_->workspace() : nullptr)) {
                if (sidebarProject) workspace_->removeProject(project);
                else { auto *panel=ActiveProjectPanel(); panel->updated(panel->model().removeProject(project)); }
            }
            return;
        }
        case CmdProjectAddFolder: case CmdProjectAddFile: case CmdProjectAddDirectory: {
            const auto project=ChooseProject(); if (project==SIZE_MAX) return;
            auto *panel=ActiveProjectPanel(); std::string error;
            const auto parent=panel->selectedProject()==project ? panel->selectedFolder() : SIZE_MAX;
            if (event.GetId()==CmdProjectAddFolder) {
                LanguageWindow<wxTextEntryDialog> dialog(this,W(dialogAttribute(app_.settings(),
                    "Panels/ProjectManager/NewFolderName","name","文件夹名称")),
                    W(panel->commandLabel(command,"添加虚拟文件夹")));
                dialog.SetLayoutDirection(GetLayoutDirection());
                const auto name = dialog.ShowModal() == wxID_OK ? U(dialog.GetValue()) : std::string{};
                if (!name.empty()) { const auto ok=panel->model().addFolder(project,parent,name,error); panel->updated(ok,error); }
            } else if (command == CmdProjectAddDirectory) {
                const auto directory = chooseNativeDirectory(this,app_.settings(),
                    panel->commandLabel(command,"递归添加目录中的文件"));
                if (!directory.empty()) {
                    const auto ok=panel->model().addDirectory(project,parent,directory,error); panel->updated(ok,error);
                }
            } else {
                LanguageWindow<wxFileDialog> dialog(this,W(panel->commandLabel(command,"添加项目文件")),
                    {},{},"所有文件|*",wxFD_OPEN|wxFD_FILE_MUST_EXIST|wxFD_MULTIPLE);
                dialog.SetLayoutDirection(GetLayoutDirection());
                if (dialog.ShowModal()==wxID_OK) {
                    wxArrayString paths; dialog.GetPaths(paths);
                    for (const auto &path:paths) if (!panel->model().addFile(project,parent,U(path),error)) break;
                    panel->updated(true); if (!error.empty()) alert(error);
                }
            }
            return;
        }
        case CmdProjectRenameNode: case CmdProjectModifyFilePath: case CmdProjectRemoveNode: case CmdProjectMoveUp: case CmdProjectMoveDown: {
            auto *panel=ActiveProjectPanel(); const auto p=panel->selectedProject(),n=panel->selectedNode();
            const bool move=command==CmdProjectMoveUp || command==CmdProjectMoveDown;
            if (p>=panel->workspace().projects().size() || (!move && n==SIZE_MAX)) { setStatus("请先选择项目树中的节点。"); return; }
            if (move) {
                const int direction=command==CmdProjectMoveUp ? -1 : 1;
                const auto selected=n==SIZE_MAX ? SIZE_MAX : panel->workspace().siblingNode(p,n,direction);
                const auto recreated=panel->recreatedByMove(p,n,direction);
                const bool ok=n==SIZE_MAX ? panel->model().moveProject(p,direction) : panel->model().moveNode(p,n,direction);
                panel->updated(ok,{},n==SIZE_MAX && ok ? (direction < 0 ? p-1 : p+1) : p,selected,recreated);
                return;
            }
            std::string error; bool ok=false;
            if (command == CmdProjectRenameNode || command == CmdProjectModifyFilePath) {
                const auto &node = panel->workspace().projects()[p].nodes[n];
                if (command == CmdProjectModifyFilePath && node.path.empty()) { setStatus("请先选择项目文件。"); return; }
                const auto name=promptText(panel->commandLabel(command,command == CmdProjectModifyFilePath ?
                    "修改文件引用路径" : "重命名节点"),command == CmdProjectModifyFilePath ? node.path : node.name);
                if (name.empty()) return;
                ok=command == CmdProjectModifyFilePath ? panel->model().setFilePath(p,n,name,error) :
                    panel->model().renameNode(p,n,name,error);
            } else if (event.GetId()==CmdProjectRemoveNode) {
                if (!ConfirmProjectRemoval(p,n)) return;
                ok=panel->model().removeNode(p,n);
            }
            panel->updated(ok,error); return;
        }
        case CmdProjectAddRoot: {
            const auto project = ChooseWorkspaceProject(); if (project == SIZE_MAX) return;
            const auto directory = chooseNativeDirectory(this,app_.settings(),"添加项目目录");
            if (!directory.empty()) workspace_->addRoot(project,directory);
            return;
        }
        case CmdProjectRemoveRoot: {
            const auto project = ChooseWorkspaceProject(); if (project == SIZE_MAX) return;
            auto root = workspace_->selectedRoot();
            if (root >= workspace_->workspace().projects()[project].roots.size()) {
                const auto &roots = workspace_->workspace().projects()[project].roots;
                if (roots.empty()) return;
                const int index = chooseItem("移除目录（磁盘文件保留）",roots); if (index < 0) return; root = index;
            }
            workspace_->removeRoot(project,root); return;
        }
        case CmdWorkspaceNew:
            if (ApproveProjectWorkspaceReplacement(true)) ActiveProjectPanel()->newWorkspace();
            return;
        case CmdWorkspaceReload: {
            auto *panel = ActiveProjectPanel();
            if (panel->dirty() && showNativeMessage(this,nativeMessage(app_.settings(),"ProjectPanelReloadDirty",
                "重新载入工作区","重新载入将丢弃当前工作区的全部修改，是否继续？"),
                wxYES_NO|wxICON_QUESTION) != wxID_YES) return;
            std::error_code ec;
            if (panel->source().empty() || !std::filesystem::exists(std::filesystem::u8path(panel->source()),ec)) {
                showNativeMessage(this,nativeMessage(app_.settings(),"ProjectPanelReloadError",
                    "重新载入工作区","找不到要重新载入的工作区文件。"));
            } else if (panel->loadWorkspace(panel->source())) PersistProjectPanel(activeProjectPanel_);
            else showNativeMessage(this,nativeMessage(app_.settings(),"ProjectPanelOpenFailed",
                "打开工作区","工作区无法打开，请检查文件格式；详细原因见状态栏。"));
            return;
        }
        case CmdWorkspaceSaveAs: case CmdWorkspaceSaveCopy:
            SaveProjectWorkspace(true,command == CmdWorkspaceSaveCopy); return;
        case CmdWorkspaceSave: {
            if (!sidebarProject) { SaveProjectWorkspace(); return; }
            auto *panel=ActiveProjectPanel();
            const auto extension = app_.settings().workspaceExtension;
            const auto result = FileDialog({panel->commandLabel(command,"保存项目工作区"),{}, "workspace"+workflowExtension(extension,".xml"),
                workflowFilter("项目工作区",extension,".xml"),true});
            if (result.accepted && !result.paths.empty()) {
                const auto path = workflowSavePath(result.paths.front(),extension,".xml");
                std::string error;
                if (!workspace_->workspace().save(path,error)) alert(error);
            }
            return;
        }
        case CmdWorkspaceImport: {
            if (!sidebarProject && !ApproveProjectWorkspaceReplacement(false)) return;
            const auto result = FileDialog({ActiveProjectPanel()->commandLabel(command,"导入工作区"),{}, {},
                workflowFilter("项目工作区",app_.settings().workspaceExtension,".xml")+"|NotepadSharp 工作区|*.nsw"});
            if (result.accepted && !result.paths.empty()) {
                if (sidebarProject) { if (workspace_->loadWorkspace(result.paths.front())) ShowWorkspace(true); }
                else {
                    if (ActiveProjectPanel()->loadWorkspace(result.paths.front())) {
                        PersistProjectPanel(activeProjectPanel_); ShowProjectPanel(activeProjectPanel_);
                    } else showNativeMessage(this,nativeMessage(app_.settings(),"ProjectPanelOpenFailed",
                        "打开工作区","工作区无法打开，请检查文件格式；详细原因见状态栏。"));
                }
            }
            return;
        }
        case CmdFindInProject:
            if (sidebarProject) search_->ShowFolder(app_.searchRequest(),false,false,SIZE_MAX,SIZE_MAX,workspace_->selectedDirectory());
            else search_->ShowFolder(app_.searchRequest(),false,true,ActiveProjectPanel()->selectedProject(),activeProjectPanel_);
            return;
        case CmdDocumentList: ToggleUtilityPane(workspace_->documentPanel()); return;
        case CmdFunctionList: ToggleUtilityPane(workspace_->functionPanel()); navigationDirty_ = true; return;
        case CmdSidebar: ShowWorkspace(!projectManager_.GetPane(workspace_).IsShown()); return;
        case CmdDocumentMap: documentMap_ = !documentMap_; break;
        case CmdDualView:
            if (!viewSplitter_->IsSplit()) TransferView(true);
            else {
                auto ids = GroupOrder(tabGroups_[1]);
                for (int id : ids) {
                    if (clones_.count(id)) {
                        if (diskDocs_.count(id)) {
                            if (diskDocs_.at(id)->busy()) { setStatus("请等待分页任务完成后收起视图。"); return; }
                            auto state = diskDocs_.at(id)->sessionState(); state.dual = false; state.secondary = false;
                            RemoveClone(id); diskDocs_.at(id)->restoreSession(state);
                        } else RemoveClone(id);
                        if (BookOf(Owner(id)) == tabGroups_[1]) MovePage(Owner(id),tabGroups_[0]);
                    }
                    else MovePage(Owner(id),tabGroups_[0]);
                }
                tabs_ = tabGroups_[0]; UpdateSplit(); SyncTabOrder(); ActivateSelected();
            }
            return;
        case CmdSyncScroll:
            sync_.vertical = !sync_.vertical;
            if (sync_.vertical) CaptureGroupOffset(true);
            break;
        case CmdSyncHorizontal:
            sync_.horizontal = !sync_.horizontal;
            if (sync_.horizontal) CaptureGroupOffset(false);
            break;
        case CmdSyncZoom:
            sync_.zoom = !sync_.zoom;
            if (sync_.zoom) {
                if (auto *view = GroupEditor(tabs_ == tabGroups_[1])) SyncGroupZoom(view);
            }
            break;
        default:
            app_.onCommand(static_cast<Command>(event.GetId()));
            if (event.GetId() >= CmdLanguageBase && event.GetId() < CmdLanguageBase+languageChoiceCount) navigationDirty_ = true;
            return;
        }
        ApplyViews();
    }

void MainFrame::OnMenuOpen(wxMenuEvent &event) {
        wxMenu *menu=event.GetMenu();
        if(menu==recentMenu_ || menu==recentParent_) {
            RefreshRecentFiles();
        } else if(menu==windowMenu_) {
            for (int id : windowIds_) if (auto *item = windowMenu_->FindItem(id)) windowMenu_->Destroy(item);
            if (windowListSeparator_) { windowMenu_->Destroy(windowListSeparator_); windowListSeparator_ = nullptr; }
            windowCommands_.clear(); windowIds_.clear();
            std::vector<std::string> names;
            for (int id : GroupOrder(tabs_)) {
                auto *page = diskDocs_.count(id) ? static_cast<wxWindow *>(diskDocs_.at(id)) : docs_.at(id);
                auto *book = BookOf(page); names.push_back(U(book->GetPageText(book->FindPage(page))));
            }
            if (!names.empty()) windowListSeparator_ = windowMenu_->AppendSeparator();
            const auto ids = GroupOrder(tabs_);
            for(size_t i=0;i<names.size();++i) {
                windowIds_.push_back(wxWindow::NewControlId()); const int command = windowIds_.back();
                windowCommands_[command] = ids[i]; windowMenu_->Append(command,W(names[i]));
            }
        }
        event.Skip();
    }

wxString MainFrame::TabToolTip(int id,const wxString &title) const {
        const auto found = docs_.find(id);
        if (found == docs_.end() || closing_ || restoringTabs_) return title;
        const auto path = app_.documentPath(id);
        const wxString header = path.empty() ? title : W(path);
        if (!docPeekOnTab_) return header;
        for (auto *book : tabGroups_)
            if (book && IdOf(book->GetCurrentPage()) == id) return header;
        const auto preview = tabPreviewText(*found->second->activeView());
        return preview.empty() ? header : header+"\n\n"+preview;
    }

void MainFrame::PreviewTabMap(int id) {
        if (!mapPreviewOwner_ && (!id || !docPeekOnMap_)) return;
        int owner = 0;
        if (id && docPeekOnMap_ && !closing_ && !restoringTabs_ && docs_.count(id) && tabs_) {
            bool visible = false;
            for (auto *book : tabGroups_)
                if (book && IdOf(book->GetCurrentPage()) == id) visible = true;
            const auto active = docs_.find(SelectedId());
            if (!visible && active != docs_.end() && active->second->mapShown() && active->second->IsShown())
                owner = active->first;
        }
        if (mapPreviewOwner_ && mapPreviewOwner_ != owner && docs_.count(mapPreviewOwner_))
            docs_.at(mapPreviewOwner_)->previewMap(nullptr);
        mapPreviewOwner_ = owner;
        if (owner) docs_.at(owner)->previewMap(docs_.at(id));
    }

void MainFrame::OnTabHover(wxMouseEvent &event) {
        // AUI reads its local page tooltip in the stock motion handler after this event.
        event.Skip();
        auto *control = dynamic_cast<wxAuiTabCtrl *>(event.GetEventObject());
        if (!control || closing_) return;
        if (!event.Moving() || control->ButtonHitTest(event.GetPosition())) {
            PreviewTabMap();
            if (control->GetToolTip()) control->UnsetToolTip();
            return;
        }
        const auto hit = control->TabHitTest(event.GetPosition());
        if (!hit) { PreviewTabMap(); return; }
        const auto id = IdOf(hit.window);
        PreviewTabMap(id);
        auto &page = control->GetPage(hit.pos);
        if (page.hover && control->GetToolTip() && control->GetToolTipText() == page.tooltip) return;
        const auto title = tabTitles_.find(id);
        page.tooltip = TabToolTip(id,title == tabTitles_.end() ? page.caption : title->second);
    }

void MainFrame::OnTabDoubleClick(wxMouseEvent &event) {
        if (app_.macroPlaying()) return;
        if (!app_.settings().tabDoubleClickClose) { event.Skip(); return; }
        auto *control = dynamic_cast<wxAuiTabCtrl *>(event.GetEventObject());
        wxWindow *page = nullptr;
        if (!control || !control->TabHitTest(event.GetX(),event.GetY(),&page)) { event.Skip(); return; }
        const int id = IdOf(page); auto *book = BookOf(page);
        CallAfter([this,id,book] { if (book && PageInGroup(id,book)) CloseTabs({id},0,book); });
    }

void MainFrame::OnPageChanged(wxAuiNotebookEvent &event) {
        PreviewTabMap();
        if (auto *book = dynamic_cast<wxAuiNotebook *>(event.GetEventObject()))
            if (auto *control = book->GetActiveTabCtrl()) {
                control->UnsetToolTip();
                control->Unbind(wxEVT_MOTION,&MainFrame::OnTabHover,this);
                control->Bind(wxEVT_MOTION,&MainFrame::OnTabHover,this);
                control->Unbind(wxEVT_LEAVE_WINDOW,&MainFrame::OnTabHover,this);
                control->Bind(wxEVT_LEAVE_WINDOW,&MainFrame::OnTabHover,this);
                control->Unbind(wxEVT_LEFT_DCLICK,&MainFrame::OnTabDoubleClick,this);
                control->Bind(wxEVT_LEFT_DCLICK,&MainFrame::OnTabDoubleClick,this);
            }
        // AUI can emit this while DeletePage still owns the previous selection.
        // Resolve the selected page after the notebook completes its mutation.
        auto *book = EventBook(event);
        if (!restoringTabs_) {
            tabs_ = book;
            const auto serial = ++tabChangeSerial_;
            CallAfter([this,book,serial] {
                if (!closing_ && !restoringTabs_ && tabs_ == book && serial == tabChangeSerial_) {
                    ActivateSelected(); RefreshVerticalTabs();
                }
            });
        }
        event.Skip();
    }

void MainFrame::OnPageClose(wxAuiNotebookEvent &event) {
        if (sessionIOBusy_ || tabGroupBusy_ || app_.macroPlaying()) { event.Veto(); return; }
        const int page=event.GetSelection();
        tabs_ = EventBook(event);
        if(page>=0 && page<static_cast<int>(tabs_->GetPageCount())) {
            tabs_->SetSelection(static_cast<size_t>(page));
            ActivateSelected();
            CloseTabs({SelectedId()},0,tabs_);
        }
        event.Veto();
    }

void MainFrame::CheckUpdates(int phase) {
        const auto prefs = app_.settings();
        const auto now = wxDateTime::Today();
        const int today = now.GetYear()*10000+(int(now.GetMonth())+1)*100+now.GetDay();
        if (phase && (automaticRun_ || !app_.canWriteState() || app_.savingForbidden() ||
            !UpdateSchedule::due(prefs.updateMode,phase,prefs.nextUpdateDate,today))) return;
        const auto path = (std::filesystem::u8path(stateDirectory())/"updater.ini").u8string();
        wxFileConfig config({}, {},W(path),{},wxCONFIG_USE_LOCAL_FILE);
        config.DisableAutoSave();
        const auto proxy = U(config.Read("proxy",""));
        UpdateClient client(updateTransport_); UpdateRelease release; std::string error;
        if (!sessionIO("检查 NotepadSharp 更新",[&](DiskDocument::Progress &progress,std::string &failure) {
            return client.check(UpdateClient::Manifest,proxy,NOTEPADSHARP_VERSION,release,progress,failure);
        },error)) {
            if (!error.empty()) {
                if (phase) setStatus(error);
                else alert(error);
            }
            return;
        }
        if (prefs.updateMode && app_.canWriteState() &&
            !app_.recordUpdateDate(UpdateSchedule::nextDate(today,prefs.updateIntervalDays)))
            setStatus("无法保存下次更新检查日期。");
        if (!release.available) {
            if (!phase) showInterfaceMessage(this,"当前已是最新发布版本。","NotepadSharp 更新");
            return;
        }
        if (showInterfaceMessage(this,W("发现新版本 "+release.version+"。下载并打开安装包？"),
            "NotepadSharp 更新",wxYES_NO|wxICON_QUESTION) != wxID_YES) return;
        const auto target = std::filesystem::u8path(stateDirectory())/"updates"/
            ("NotepadSharp-"+release.version+release.extension);
        std::error_code ec; std::filesystem::create_directories(target.parent_path(),ec);
        if (ec) { alert("无法创建更新下载目录："+ec.message()); return; }
        if (!sessionIO("下载 NotepadSharp 更新",[&](DiskDocument::Progress &progress,std::string &failure) {
            return client.download(release,proxy,target.u8string(),progress,failure);
        },error)) { if (!error.empty()) alert(error); return; }
        if (!FileLaunch(false,target.u8string(),error)) alert(error);
        else showInterfaceMessage(this,W("安装包已校验并打开：\n"+target.u8string()+
            "\n保存文档后退出当前程序，再按安装包提示安装新版本。"),"NotepadSharp 更新");
    }

void MainFrame::OnTimer(wxTimerEvent &event) {
        if (sessionIOBusy_) return;
        if (event.GetId() == cycleSave_.GetId()) {
            if (cycleSave_.IsRunning() && IsEnabled() && !closing_ && !preparingClose_ && !tabGroupBusy_)
                app_.saveModifiedFilesOnTimer();
            return;
        }
        if(event.GetId()==wxID_HIGHEST+26) {
            ApplyPendingStartup();
            PollStartupAutomation();
            if (startupCheckPending_ && CanAcceptForwardedFiles() && IsShown() && !IsIconized()) {
                startupCheckPending_ = false;
                CheckUpdates(UpdateSchedule::Startup);
            }
            app_.pollBackground(); clipboardPanel_->capture();
            if (projectManager_.GetPane(characterPanel_).IsShown()) characterPanel_->refresh();
            if (distractionFree_) UpdateDistractionPadding();
        }
        else if(event.GetId()==wxID_HIGHEST+24) app_.checkpoint();
        else if(event.GetId()==wxID_HIGHEST+25) {
            workspace_->pollSymbols();
            if (!projectManager_.GetPane(workspace_->documentPanel()).IsShown() &&
                !projectManager_.GetPane(workspace_->functionPanel()).IsShown()) return;
            auto docs = app_.documents();
            for (const auto &[id,frame] : diskDocs_) docs.push_back({id,frame->title(),frame->path(),frame->symbolLanguage(),
                frame->hasUnsavedChanges(),frame->pinned(),frame->tabColor()});
            const auto order = TabOrder();
            std::stable_sort(docs.begin(),docs.end(),[&](const auto &a,const auto &b) {
                return std::find(order.begin(),order.end(),a.id) < std::find(order.begin(),order.end(),b.id);
            });
            const auto selected = SelectedId();
            workspace_->updateDocuments(docs,selected);
            if (!projectManager_.GetPane(workspace_->functionPanel()).IsShown()) return;
            if (navigationDirty_) {
                if (auto *disk = ActiveDisk()) {
                    if (disk->busy()) return;
                    navigationDoc_ = selected; navigationDirty_ = false;
                    disk->captureNavigation([this,disk,selected](auto snapshot,const auto &language,const auto &error) {
                        if (ActiveDisk() != disk || SelectedId() != selected) return;
                        if (snapshot) workspace_->requestSymbols(std::move(snapshot),language,app_.settings().resources);
                        else if (!error.empty()) setStatus(error);
                    });
                    return;
                }
                for (const auto &doc : docs) if (doc.id == selected) {
                    workspace_->requestSymbols(app_.activeText(),doc.language,app_.settings().resources);
                    break;
                }
                navigationDoc_ = selected; navigationDirty_ = false;
            }
        } else {
            app_.pollFiles();
            const auto visible = visibleDocumentIDs();
            std::vector<int> diskIds;
            for (const auto &entry : diskDocs_) diskIds.push_back(entry.first);
            for (int id : diskIds) if (diskDocs_.count(id)) {
                EditorBridge *reloadView = nullptr;
                for (int group = 0;group < 2;++group) {
                    if (!viewSplitter_->IsSplit() && viewSplitter_->GetWindow1() != tabContainers_[group]) continue;
                    if (IdOf(tabGroups_[group]->GetCurrentPage()) == id) { reloadView = GroupEditor(group); break; }
                }
                diskDocs_.at(id)->pollExternalChanges(
                    std::find(visible.begin(),visible.end(),id) != visible.end(),reloadView);
            }
        }
    }

void MainFrame::OnClose(wxCloseEvent &event) {
        PreviewTabMap();
#if defined(__WXMSW__) && wxUSE_TASKBARICON
        const bool explicitExit = exiting_;
        exiting_ = false;
        if (!explicitExit && !closing_ && event.CanVeto() && TryTray(2)) { event.Veto(); return; }
#endif
        if (app_.macroPlaying()) { if (event.CanVeto()) event.Veto(); return; }
        if (sessionIOBusy_ && event.CanVeto()) { event.Veto(); return; }
        if (!closing_ && event.CanVeto() && !customLanguages_->flush()) {
            projectManager_.GetPane(customLanguages_).Show(); projectManager_.Update();
            event.Veto(); return;
        }
        if (!closing_ && event.CanVeto()) {
            event.Veto();
            if (preparingClose_) return;
            preparingClose_ = true; closeSelection_ = SelectedPage();
            if (!PrepareProjectClose()) { CancelDiskClose(); return; }
            PrepareDiskClose();
            return;
        }
        if (!windowSettingsSavedOnClose_ && !SaveWindowSettings() && event.CanVeto()) {
            closing_ = false; CancelDiskClose(); event.Veto(); return;
        }
        app_.cancelBackground(); app_.waitBackground();
        closing_=true; cycleSave_.Stop(); timer_.Stop(); checkpoint_.Stop(); navigationTimer_.Stop(); backgroundTimer_.Stop(); event.Skip();
    }

void MainFrame::PrepareDiskClose() {
        // Keep every window alive until all save/discard decisions succeed.
        // Session serialization therefore sees the actual post-save paths and view state.
        for (const auto &[id,frame] : diskDocs_) {
            if (frame->IsBeingDeleted() || preparedDiskClose_.count(frame)) continue;
            frame->prepareShutdown([this,frame=frame](bool accepted) {
                if (accepted) { preparedDiskClose_.insert(frame); PrepareDiskClose(); }
                else CancelDiskClose();
            });
            return;
        }
        if (!app_.onCloseRequested()) { CancelDiskClose(); return; }
        if (!SaveWindowSettings()) { CancelDiskClose(); return; }
        windowSettingsSavedOnClose_ = true;
        CheckUpdates(UpdateSchedule::Exit);
        for (const auto &[id,frame] : diskDocs_)
            frame->finishShutdown();
        closing_ = true; preparingClose_ = false; Close();
    }

void MainFrame::CancelDiskClose() {
        for (const auto &[id,frame] : diskDocs_)
            frame->cancelShutdown();
        preparedDiskClose_.clear(); preparingClose_ = false;
        std::fill(std::begin(discardProjectOnClose_),std::end(discardProjectOnClose_),false);
    }


FindRequest MainFrame::promptFind(const FindRequest &seed,bool replaceMode) {
    const auto settings = app_.settings();
    return promptFindRequest(this,seed,replaceMode,&settings);
}

bool MainFrame::selectionProgress(uint64_t units,bool finished) {
        if (finished) { selectionProgress_.reset(); selectionStarted_ = {}; return true; }
        const auto now = std::chrono::steady_clock::now();
        if (selectionStarted_ == std::chrono::steady_clock::time_point{}) selectionStarted_ = now;
        if (now-selectionStarted_ < std::chrono::milliseconds(150)) return true;
        if (!selectionProgress_) selectionProgress_ = std::make_unique<wxProgressDialog>(
            "分隔符选择","正在查找分隔符，可取消…",100,this,wxPD_CAN_ABORT|wxPD_APP_MODAL|wxPD_ELAPSED_TIME);
        return selectionProgress_->Pulse(wxString::Format("已检查约 %llu 个字符",static_cast<unsigned long long>(units)));
    }

} // namespace notepadsharp::wxui
