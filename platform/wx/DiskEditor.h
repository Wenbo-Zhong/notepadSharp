#pragma once
#include "BackupPath.h"
#include "ViewPreferences.h"
#include "AutomaticIndent.h"
#include "NppPreferences.h"
#include "DiskDocument.h"
#include "DiskEncoding.h"
#include "EditorBridge.h"
#include "EditorViews.h"
#include "Printing.h"
#include "HashDialog.h"
#include "DiskSearchDialog.h"
#include "DocumentTitle.h"
#include "RenameTabDialog.h"
#include "CharacterRangeDialog.h"
#include "FoldCommands.h"
#include "DiskByteDialog.h"
#include "SearchOptions.h"
#include "SearchPreferences.h"
#include "SearchSnippet.h"
#include "FolderSearch.h"
#include "DiskTransforms.h"
#include "DiskBookmarks.h"
#include "DiskNavigation.h"
#include "DiskNativeSearch.h"
#include "DiskBrace.h"
#include "DiskLayout.h"
#include "DiskSelections.h"
#include "DiskNativeBuffer.h"
#include "SelectionCommands.h"
#include "MarkCommands.h"
#include "NativePaste.h"
#include "BinaryClipboard.h"
#include "BinaryEditing.h"
#include "TabColours.h"
#include "Navigator.h"
#include "DiskOverviewPanel.h"
#include "FileFollower.h"
#include "FileReadOnly.h"
#include "FileStamp.h"
#include <set>
#include <deque>
#include <wx/wx.h>
#include <wx/filedlg.h>
#include <wx/textdlg.h>
#include <wx/choice.h>
#include <atomic>
#include <functional>
#include <limits>
#include <thread>
#include <cstdio>
#include <stdexcept>
#include <chrono>
#include <wx/colordlg.h>
#include "CodeIntelligence.h"
#include "TextStatistics.h"
#include "DocumentSummary.h"
#include "SummarySelections.h"
#include "NativeMessageDialog.h"
#include "EncodingChoiceDialog.h"
#include "GoToDialog.h"
#include "PathCompletion.h"
#include "WorkflowDialog.h"
#include "WorkflowFiles.h"
#include "FileWorkflow.h"
#include "WxStrings.h"
#include <wx/confbase.h>

namespace DiskEditorUI {
inline std::string utf8(const wxString &s) { return notepadsharp::wxui::U(s); }
inline wxString wide(const std::string &s) { return notepadsharp::wxui::W(s); }
inline bool parseHex(const std::string &text,std::string &bytes,std::string &error) {
    bytes.clear(); int high = -1;
    for (unsigned char c : text) {
        if (c == ' ' || c == '\r' || c == '\n' || c == '\t') {
            if (high >= 0) { error = "每个字节需要两个相邻的十六进制数字。"; return false; }
            continue;
        }
        const int n = c >= '0' && c <= '9' ? c-'0' : c >= 'a' && c <= 'f' ? c-'a'+10 : c >= 'A' && c <= 'F' ? c-'A'+10 : -1;
        if (n < 0) { error = "只接受十六进制数字和空白分隔符。"; return false; }
        if (high < 0) high = n;
        else { bytes += static_cast<char>((high<<4)|n); high = -1; }
    }
    if (high >= 0) { error = "十六进制数字数量必须是偶数。"; return false; }
    return true;
}
inline std::string hexText(const std::string &bytes) {
    const char *digits = "0123456789ABCDEF";
    std::string text;
    for (size_t i = 0;i < bytes.size();++i) {
        const auto b = static_cast<unsigned char>(bytes[i]);
        text += digits[b>>4]; text += digits[b&15];
        if (i+1 < bytes.size()) text += (i+1)%16 ? ' ' : '\n';
    }
    return text;
}
}

// A notebook page. The historical name is kept for source compatibility with the
// paged-control regression fixtures; this is never a top-level window.
class DiskEditorFrame final : public wxPanel {
public:
    DiskEditorFrame(wxWindow *parent,const std::string &path,const std::string &cacheRoot,
                    bool forceHex = false,bool recovery = false,uint64_t line = 0,uint64_t column = 1,App *application = nullptr,
                    const PrintSettings &print = {})
        : wxPanel(parent,wxID_ANY,wxDefaultPosition,wxSize(1000,730)), input_(path), cacheRoot_(cacheRoot), hex_(forceHex),
          recoveryInput_(recovery), timer_(this), application_(application) {
        setPrintSettings(print);
        if (application_) {
            limits_ = application_->settings().resources; autoComplete_ = application_->autoComplete();
            historyDisplay_ = application_->settings().changeHistory;
        }
        bookmarks_.setRangeLimit(limits_.bookmarkRanges);
        auto *root = new wxBoxSizer(wxVERTICAL);
        auto *row = new wxBoxSizer(wxHORIZONTAL);
        auto button = [&](const char *title,const std::function<void()> &action) {
            auto *b = new wxButton(this,wxID_ANY,DiskEditorUI::wide(title));
            row->Add(b,0,wxALL,3); b->Bind(wxEVT_BUTTON,[action](wxCommandEvent &) { action(); });
            controls_.push_back(b);
        };
        button("上一页",[this] { navigate(page_.begin > pageSize() ? page_.begin-pageSize() : 0); });
        button("下一页",[this] { if (document_ && page_.end < document_->size()) navigate(page_.end); });
        button("字节跳转",[this] {
            if (busy_ || !document_) return;
            LanguageWindow<wxTextEntryDialog> d(this,"输入从 0 开始的字节偏移（十进制或 0x 十六进制）","跳转",std::to_string(page_.begin));
            if (d.ShowModal() != wxID_OK) return;
            const auto text = DiskEditorUI::utf8(d.GetValue());
            try {
                size_t end = 0;
                if (text.empty() || text[0] == '-') throw std::invalid_argument("offset");
                const auto pos = std::stoull(text,&end,text.compare(0,2,"0x") == 0 || text.compare(0,2,"0X") == 0 ? 16 : 10);
                if (end != text.size() || pos > document_->size()) throw std::out_of_range("offset");
                navigate(pos);
            } catch (...) { showError("偏移无效或超出文件。"); }
        });
        mode_ = new wxChoice(this,wxID_ANY);
        mode_->Append("文本（64 KiB 页）"); mode_->Append("十六进制（4 KiB 页）"); mode_->SetSelection(hex_ ? 1 : 0);
        row->Add(mode_,0,wxALL|wxALIGN_CENTER_VERTICAL,3); controls_.push_back(mode_);
        mode_->Bind(wxEVT_CHOICE,[this](wxCommandEvent &) {
            const bool target = mode_->GetSelection() == 1;
            mode_->SetSelection(hex_ ? 1 : 0);
            applyPage([this,target] {
                hex_ = target; mode_->SetSelection(hex_ ? 1 : 0);
                loadPage(page_.begin,[this] {
                    if (!hex_ && !syntaxCurrent() && (syntaxConfiguration_.lexer != "null" || syntax_)) {
                        if (syntaxActive_) {
                            if (!pendingThemeSyntax_) pendingThemeSyntax_ = std::make_unique<SyntaxConfiguration>(syntaxConfiguration_);
                        } else rebuildSyntax(syntaxConfiguration_);
                    }
                });
            });
        });
        button("应用当前页",[this] { applyPage([this] { loadPage(page_.begin); }); });
        button("撤销整页",[this] { history(false); });
        button("重做整页",[this] { history(true); });
        button("分页菜单",[this] { PopupMenu(commands_.get()); });
        root->Add(row,0,wxEXPAND);
        auto *actions = new wxBoxSizer(wxHORIZONTAL);
        auto add = [&](const char *title,const std::function<void()> &action) {
            auto *b = new wxButton(this,wxID_ANY,DiskEditorUI::wide(title)); actions->Add(b,0,wxALL,3);
            b->Bind(wxEVT_BUTTON,[action](wxCommandEvent &) { action(); }); controls_.push_back(b);
        };
        add("查找 / 下一个",[this] {
            if (busy_ || !document_) return;
            if (!hex_) { showSearch(); return; }
            showByteSearch();
        });
        add("保存",[this] { saveTo(false); });
        add("另存为新文件",[this] { saveTo(true); });
        cancel_ = new wxButton(this,wxID_ANY,"取消后台任务");
        actions->Add(cancel_,0,wxALL,3); cancel_->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            pendingInput_.clear(); pendingInputBytes_ = 0; progress_.cancel = true; syntaxProgress_.cancel = true;
            if (completionJob_) completionJob_->progress.cancel = true;
            if (pathCompletionJob_) pathCompletionJob_->cancel = true;
        });
        root->Add(actions,0,wxEXPAND);
        auto *workflow = new wxBoxSizer(wxHORIZONTAL);
        auto command = [&](const char *title,const std::function<void()> &action) {
            auto *b = new wxButton(this,wxID_ANY,DiskEditorUI::wide(title));
            workflow->Add(b,0,wxALL,3); controls_.push_back(b);
            b->Bind(wxEVT_BUTTON,[action](wxCommandEvent &) { action(); });
            return b;
        };
        command("转到…",[this] { promptGoto(); })->SetName("goto_position_button");
        command("全文正则替换",[this] {
            if (hex_) { showError("正则替换需要文本模式。"); return; }
            searchRequest_.options.regex = true; showSearch();
        });
        command("按编码重读",[this] {
            dispatchCommand(CmdReopenEncoding);
        });
        command("双视图",[this] { setDual(!views_->dual()); });
        command("录制宏",[this] { startMacro(); });
        command("停止录制",[this] { stopMacro(); });
        command("回放宏",[this] { macroUiCommand(CmdMacroPlay); });
        root->Add(workflow,0,wxEXPAND);
        auto *utilities = new wxBoxSizer(wxHORIZONTAL);
        auto utility = [&](const char *title,const std::function<void()> &action) {
            auto *b = new wxButton(this,wxID_ANY,DiskEditorUI::wide(title));
            utilities->Add(b,0,wxALL,3); controls_.push_back(b);
            b->Bind(wxEVT_BUTTON,[action](wxCommandEvent &) { action(); });
        };
        utility("全文文件哈希",[this] {
            if (busy_ || !document_) return;
            bool accepted = false; const auto algorithm = chooseHash(this,accepted);
            if (accepted) computeHash(algorithm,[this,algorithm](const std::string &value,const std::string &error) {
                if (!error.empty()) { showError(error); return; }
                showHash(this,algorithm,document_->path()+"（当前完整文档，含未保存修改）",value);
            });
        });
        utility("页面设置",[this] {
            wxPageSetupDialog dialog(this,&pageSetup_);
            if (dialog.ShowModal() == wxID_OK) pageSetup_ = dialog.GetPageSetupDialogData();
        });
        utility("全文编码转换",[this] {
            if (busy_ || !document_ || hex_) { if (hex_) showError("请先切换到文本模式并确认源编码。"); return; }
            wxArrayString names; for (const auto &name : TextEncoding::choices()) names.Add(DiskEditorUI::wide(name));
            LanguageWindow<wxSingleChoiceDialog> dialog(this,"选择完整文档的输出编码；成功后可整次撤销，保存时写入原文件。","全文编码转换",names);
            if (dialog.ShowModal() == wxID_OK) convertEncoding(TextEncoding::choices()[dialog.GetSelection()]);
        });
        utility("打印当前页",[this] { printPage(); });
        utility("全文打印预览",[this] { printFull(true); });
        utility("打印全文",[this] { printFull(false); });
        root->Add(utilities,0,wxEXPAND);
        auto *options = new wxBoxSizer(wxHORIZONTAL);
        autosave_ = new wxCheckBox(this,wxID_ANY,"输入停顿 1 秒自动写入恢复区"); autosave_->SetValue(true);
        continuous_ = new wxCheckBox(this,wxID_ANY,"滚动到边界后自动翻页"); continuous_->SetValue(true);
        options->Add(autosave_,0,wxALL,6); options->Add(continuous_,0,wxALL,6); root->Add(options,0);
        backup_ = new wxCheckBox(this,wxID_ANY,"保存前备份原始文件（使用设置中的备份方式与目录）");
        backup_->SetValue(application_ ? application_->settings().backupOnSave : true);
        controls_.push_back(backup_); root->Add(backup_,0,wxALL,6);
        root->Add(new wxStaticText(this,wxID_ANY,"文本显示全局行号；超长行按页浏览。宏支持跨页定位、全文搜索与编辑，可在宏菜单管理命名宏。"),0,wxALL,6);
        views_ = new EditorViews(this,[this](const SCNotification &n) { notify(n); },false); editor_ = views_->primary();
        for (auto *view : {views_->primary(),views_->secondary()})
            view->setColumnSelectionKeyRouter([this](int key) { return convertColumnSelection(key); });
        if (application_) {
            const auto settings = application_->settings();
            views_->primary()->send(SCI_SETZOOM,settings.zoom);
            views_->secondary()->send(SCI_SETZOOM,settings.zoomSync ? settings.zoom : settings.zoom2);
        }
        views_->setActivationRouter([this](EditorBridge *view) { activatePane(view == views_->secondary()); });
        views_->send(SCI_SETCODEPAGE,SC_CP_UTF8);
        views_->send(SCI_SETMULTIPLESELECTION,1);
        views_->send(SCI_SETADDITIONALSELECTIONTYPING,1);
        for (auto *view : {views_->primary(),views_->secondary()})
            view->StyleSetFont(wxSTC_STYLE_DEFAULT,wxFontInfo(12).Family(wxFONTFAMILY_TELETYPE));
        views_->send(SCI_STYLECLEARALL);
        views_->send(SCI_SETWRAPMODE,SC_WRAP_CHAR);
        views_->send(SCI_SETMARGINTYPEN,0,SC_MARGIN_TEXT); views_->send(SCI_SETMARGINWIDTHN,0,140);
        views_->send(SCI_SETMARGINTYPEN,1,SC_MARGIN_SYMBOL); views_->send(SCI_SETMARGINWIDTHN,1,18);
        views_->send(SCI_SETMARGINMASKN,1,1); views_->send(SCI_SETMARGINSENSITIVEN,1,1);
        applyViewPreferences();
        root->Add(views_,1,wxEXPAND|wxALL,4);
        overview_ = new DiskOverviewPanel(views_,[this](double fraction) {
            const auto total = virtualTotal_;
            scrollTo(static_cast<uint64_t>(fraction*std::max<uint64_t>(1,total-1)));
        });
        overview_->Hide(); views_->attachOverview(overview_);
        bindVirtualScroll();
        for (auto *view : {views_->primary(),views_->secondary()}) {
            view->setCommandRouter([this,view](unsigned m,uintptr_t w,intptr_t l) {
                return routeSelectionCommand(view,m,w,l);
            });
            // Scintilla's built-in clipboard and drag commands only know the visible projection.
            view->UsePopUp(SC_POPUP_NEVER);
            view->Bind(wxEVT_STC_START_DRAG,[](wxStyledTextEvent &e) { e.SetDragResult(wxDragNone); });
            const auto down = [this,view](wxMouseEvent &e) { if (!globalMouseDown(view,e)) e.Skip(); };
            view->Bind(wxEVT_LEFT_DOWN,down);
            view->Bind(wxEVT_LEFT_DCLICK,down);
            view->Bind(wxEVT_MOTION,[this,view](wxMouseEvent &e) {
                if (!mouseSelecting_ || view != editor_) { e.Skip(); return; }
                if (e.LeftIsDown() && !busy_ && !mouseInside_)
                    updateMouseSelection(rawPosition(view->send(SCI_POSITIONFROMPOINTCLOSE,e.GetX(),e.GetY())));
            });
            view->Bind(wxEVT_LEFT_UP,[this,view](wxMouseEvent &e) {
                if (!mouseSelecting_) { e.Skip(); return; }
                if (mouseType_ == 0) {
                    const auto p = rawPosition(view->send(SCI_POSITIONFROMPOINTCLOSE,e.GetX(),e.GetY()));
                    auto next = multiSelections_;
                    if (mouseInside_) { next.ranges = {{p,p}}; next.main = 0; }
                    else {
                        const auto anchor = next.ranges.size() > 1 ? next.ranges.back().anchor : next.ranges[next.main].anchor;
                        next = replaceDiskMainSelection(std::move(next),{anchor,p},false);
                    }
                    multiSelections_ = std::move(next); renderSelection();
                }
                mouseLastClick_ = std::chrono::steady_clock::now(); mouseLastPoint_ = e.GetPosition();
                mouseSelecting_ = false; mouseSelections_ = {};
                if (view->HasCapture()) view->ReleaseMouse();
            });
            view->Bind(wxEVT_MOUSE_CAPTURE_LOST,[this](wxMouseCaptureLostEvent &) {
                mouseSelecting_ = false; mouseSelections_ = {};
            });
            view->Bind(wxEVT_CONTEXT_MENU,[this,view](wxContextMenuEvent &) {
                if (busy()) return;
                if (view != editor_) { activatePane(view == views_->secondary()); return; }
                wxMenu menu;
                menu.Append(wxID_SELECTALL,"全文全选"); menu.Append(wxID_COPY,"复制选区");
                menu.Append(wxID_CUT,"剪切选区"); menu.Append(wxID_PASTE,"粘贴"); menu.Append(wxID_DELETE,"删除选区");
                menu.Bind(wxEVT_MENU,[this](wxCommandEvent &e) {
                    if (busy()) return;
                    if (busy_) return;
                    switch (e.GetId()) {
                    case wxID_SELECTALL: selectAll(); break;
                    case wxID_COPY: copySelection(); break;
                    case wxID_CUT: copySelection(true); break;
                    case wxID_PASTE: pasteSelection(); break;
                    case wxID_DELETE: replaceSelectionText({}); break;
                    }
                });
                view->PopupMenu(&menu);
            });
            view->Bind(wxEVT_MOUSEWHEEL,[this,view](wxMouseEvent &e) {
                if (continuous_->GetValue() && e.GetWheelAxis() == wxMOUSE_WHEEL_VERTICAL && edgePage(view,e.GetWheelRotation() < 0)) return;
                e.Skip();
            });
            view->Bind(wxEVT_KEY_DOWN,[this,view](wxKeyEvent &e) {
                if (view->send(SCI_CALLTIPACTIVE) && e.AltDown() &&
                    (e.GetKeyCode() == WXK_UP || e.GetKeyCode() == WXK_DOWN)) {
                    cycleCallTip(e.GetKeyCode() == WXK_UP ? -1 : 1); return;
                }
                if (view->send(SCI_AUTOCACTIVE) && (e.GetKeyCode() == WXK_RETURN ||
                    e.GetKeyCode() == WXK_NUMPAD_ENTER || e.GetKeyCode() == WXK_TAB)) {
                    const auto c = application_ ? application_->settings().completion : CompletionSettings{};
                    if (e.GetKeyCode() == WXK_TAB ? c.acceptTab : c.acceptEnter) { view->send(SCI_AUTOCCOMPLETE); return; }
                    view->send(SCI_AUTOCCANCEL);
                }
                if (selectionKey(e)) return;
                if (e.CmdDown() && (e.GetKeyCode() == 'F' || e.GetKeyCode() == 'H')) {
                    if (!busy()) { if (hex_) showByteSearch(); else showSearch(); } return;
                }
                if (e.GetKeyCode() == WXK_F3) {
                    if (!busy()) {
                        if (hex_) {
                            if (byteRequest_.pattern.empty()) showByteSearch();
                            else {
                                auto request = byteRequest_;
                                request.action = e.ShiftDown() ? DiskSearchRequest::Action::Previous : DiskSearchRequest::Action::Next;
                                searchBytes(request);
                            }
                        } else if (searchRequest_.pattern.empty()) showSearch();
                        else {
                            auto request = searchRequest_;
                            request.action = e.ShiftDown() ? DiskSearchRequest::Action::Previous : DiskSearchRequest::Action::Next;
                            search(request);
                        }
                    }
                    return;
                }
                if (continuous_->GetValue() && (e.GetKeyCode() == WXK_PAGEDOWN || e.GetKeyCode() == WXK_PAGEUP) &&
                    edgePage(view,e.GetKeyCode() == WXK_PAGEDOWN)) return;
                e.Skip();
            });
            view->Bind(wxEVT_CHAR,[this](wxKeyEvent &e) {
                const auto character = editorCharacter(e);
                const auto selected = selectionRange();
                const bool remoteSelection = selectionValid_ &&
                    (selected.begin < page_.begin || selected.end > page_.end);
                if ((!multiSelections_.empty() || remoteSelection) && !hex_ && !e.CmdDown() && !e.ControlDown() &&
                    character != WXK_NONE) {
                    const wxString text{wxUniChar(static_cast<unsigned>(character))};
                    if (busy_ || !pendingInput_.empty()) {
                        MacroStep step; step.message = SCI_REPLACESEL; step.w = 1; step.text = DiskEditorUI::utf8(text);
                        queueInput(std::move(step)); return;
                    }
                    MacroStep step; step.message = SCI_REPLACESEL; step.w = 1; step.text = DiskEditorUI::utf8(text);
                    nativeTextEdit(step); return;
                }
                if (busy_) return;
                e.Skip();
            });
        }
        localStatus_ = new wxStaticText(this,wxID_ANY,"");
        root->Add(localStatus_,0,wxEXPAND|wxALL,4);
        SetSizer(root); Layout();
        createMacroMenu();
        Bind(wxEVT_TIMER,[this](wxTimerEvent &) { poll(); }); timer_.Start(50);
        const auto openSettings = application_ ? application_->settings() : EditorSettings{};
        for (auto *editor : {views_->primary(),views_->secondary()}) if (editor)
            editor->send(SCI_SETBIDIRECTIONAL,nativeEditorRightToLeft(openSettings) ? SC_BIDIRECTIONAL_R2L : SC_BIDIRECTIONAL_DISABLED);
        start([this,path,cacheRoot,recovery,openSettings] {
            document_ = recovery ? DiskDocument::recover(path,error_,&progress_) : DiskDocument::open(path,cacheRoot,progress_,error_);
            if (document_ && !recovery && !hex_ && !applyDiskOpeningEncoding(*document_,openSettings,progress_,error_)) {
                document_.reset(); return;
            }
            if (document_) {
                document_->changeHistoryEnabled(openSettings.changeHistory != 0);
                hex_ = hex_ || document_->binary();
                if (!hex_ && !document_->buildLineIndex(progress_,error_)) document_.reset();
            }
        },[this,line,column] {
            if (!document_) return;
            observeExternalSource();
            refreshFileReadOnly();
            document_->historyMemoryBudget(static_cast<size_t>(ResourceLimits::mib(limits_.historyMemoryMiB)));
            initializeLineEnding();
            mode_->SetSelection(hex_ ? 1 : 0);
            syntaxConfiguration_ = application_ ? application_->syntaxForPath(document_->path()) : SyntaxConfiguration{};
            if (!application_) {
                syntaxConfiguration_.lexer = App::lexerForPath(document_->path());
                const auto words = lexerKeywordDefaults(syntaxConfiguration_.lexer);
                for (size_t n = 0;n < words.size() && n < syntaxConfiguration_.keywords.size();++n)
                    syntaxConfiguration_.keywords[n] = words[n];
            }
            applyViewPreferences();
            const auto complete = [this] {
                if ((!pendingSession_ || !pendingSession_->hasSyntax) && !hex_ && syntaxConfiguration_.lexer != "null")
                    rebuildSyntax(syntaxConfiguration_);
            };
            if (line && !hex_) gotoLine(line,column,complete);
            else loadPage(0,complete);
        });
    }
    ~DiskEditorFrame() override {
        markupJob_.reset();
        completionJob_.reset();
        pathCompletionJob_.reset();
        progress_.cancel = true; syntaxProgress_.cancel = true;
        if (worker_.joinable()) worker_.join();
        if (syntaxWorker_.joinable()) syntaxWorker_.join();
    }
    void connectHost(std::function<void()> changed,std::function<void(const wxString &)> status,
        std::function<void(int)> command = {},std::function<void()> deleted = {}) {
        changed_ = std::move(changed); status_ = std::move(status); hostCommand_ = std::move(command);
        deleted_ = std::move(deleted);
    }
    const wxString &statusText() const { return statusText_; }
    std::string path() const { return busy_ ? stableSession_.path : document_ ? document_->path() : input_; }
    std::string bufferName() const {
        const auto source = path();
        return source.empty() ? busy_ ? stableSession_.bufferName : bufferName_ :
            std::filesystem::u8path(source).filename().u8string();
    }
    std::string title() const {
        const auto name = bufferName();
        return (pinned_ ? "[固定] " : "")+name + ((busy_ ? stableSession_.modified : hasUnsavedChanges()) ? " *" : "") + " [分页]";
    }
    std::string windowTitle() const {
        return documentWindowTitle(path(),bufferName(),busy_ ? stableSession_.modified : hasUnsavedChanges(),
            application_ && application_->settings().shortTitleBar,true);
    }
    bool pinned() const { return pinned_; }
    int tabColor() const { return tabColor_; }
    void focusEditor() { editor_->SetFocus(); }
    void setFileDialogHandler(notepadsharp::wxui::FileDialogHandler handler) {
        fileDialogHandler_ = std::move(handler);
    }
    std::string navigationKey() const {
        return (document() ? document()->version() : std::string())+":"+symbolLanguage()+":"+std::to_string(navigationRevision_);
    }
    void save(bool copy = false,const std::function<void(bool)> &finish = {}) { saveTo(copy,finish); }
    bool dispatchCommand(int command);
    void performFind(const FindRequest &query) {
        DiskSearchRequest request; std::string error;
        if (query.cancelled) return;
        if (macroSearch(query,request,error)) search(request);
        else SetStatusText(DiskEditorUI::wide(error));
    }
    bool binaryMode() const { return hex_; }
    const SyntaxConfiguration &syntaxConfiguration() const { return syntaxConfiguration_; }
    void prepareSearchSeed(const std::function<void(const FindRequest &)> &finish,bool fill = true);
    void findSelection(bool backwards,bool temporary);
    void findCharacterRange(const CharacterRangeRequest &request);
    bool busy() const { return busy_ || syntaxActive_ || playing_ || refreshingViews_ || scrolling_ ||
        pendingSync_ != nullptr || pendingResult_ != nullptr || !pendingInput_.empty() ||
        pendingScroll_ != nullptr || pendingThemeSyntax_ != nullptr; }
    bool analysingSyntax() const { return syntaxActive_; }
    bool backgroundDone() const { return busy_ && done_.load(); }
    const std::string &input() const { return input_; }
    EditorBridge *editor() const { return editor_; }
    void setDual(bool enabled,bool horizontal = false);
    void setMap(bool enabled) { if (mapShown() != enabled) { overview_->Show(enabled); views_->Layout(); overviewAttempt_.clear(); } }
    bool mapShown() const { return overview_->IsShown(); }
    void setSyncScroll(bool enabled) { setSynchronization(enabled,enabled,sync_.zoom); }
    void setSynchronization(bool vertical,bool horizontal,bool zoom);
    bool syncScroll() const { return sync_.vertical; }
    const ViewSync &synchronization() const { return sync_; }
    intptr_t visibleViewportLine(EditorBridge *view) const;
    void synchronizeViewport(EditorBridge *view,intptr_t line,intptr_t x);
    void setFollowing(bool enabled,bool moveToEnd = true);
    bool following() const { return following_; }
    void setUserReadOnly(bool value) {
        if (!value && application_ && application_->savingForbidden()) return;
        readOnly_ = value; enable(!busy());
    }
    bool userReadOnly() const { return readOnly_; }
    bool systemReadOnly() const { return fileReadOnly_; }
    void refreshFileReadOnly() {
        bool value = false; std::string error;
        if ((path().empty() || ::fileReadOnly(path(),value,error)) && fileReadOnly_ != value) {
            fileReadOnly_ = value; enable(!busy_);
        }
    }
    void printImmediately() { printFull(false,false); }
    bool markupReady() const { return !markupJob_ && markupKey() == markupRenderedKey_; }
    void applyViewPreferences(bool includeInput = true) {
        auto settings = application_ ? application_->settings() : EditorSettings{};
        settings.changeHistory = historyDisplay_;
        if (application_) {
            views_->send(SCI_SETVIEWWS,settings.whitespace ? SCWS_VISIBLEALWAYS : SCWS_INVISIBLE);
            views_->send(SCI_SETVIEWEOL,settings.eolVisible);
        }
        views_->send(SCI_SETINDENTATIONGUIDES,indentationGuideMode(
            syntaxThemeLanguage(syntaxConfiguration_.properties,syntaxConfiguration_.lexer),settings.indentGuides));
        views_->send(SCI_SETWRAPVISUALFLAGS,settings.wrapSymbols ? SC_WRAPVISUALFLAG_END : SC_WRAPVISUALFLAG_NONE);
        views_->send(SCI_SETMARGINLEFT,0,settings.paddingLeft);
        views_->send(SCI_SETMARGINRIGHT,0,settings.paddingRight);
        applyPortableViewPreferences([&](unsigned m,uintptr_t w,intptr_t l) { return views_->send(m,w,l); },settings,includeInput,false);
        // Theme refreshes preserve restored pane input state; explicit preference changes apply the entire group.
        if (includeInput) applySyntaxIndent([&](unsigned m,uintptr_t w,intptr_t l) { return views_->send(m,w,l); },
            syntaxConfiguration_,settings);
        else {
            const auto indent = effectiveLanguageIndent(settings,apiLanguage());
            bool backspace = indent.backspaceUnindent;
            for (const auto &p : syntaxConfiguration_.properties)
                if (p.first == "notepadsharp.indent.backspaceUnindent") backspace = p.second == "1";
            views_->send(SCI_SETBACKSPACEUNINDENTS,backspace);
        }
    }
    void pollFollowing(bool force = false);
    DiskOverviewPanel *overview() const { return overview_; }
    void scrollTo(uint64_t row);
    uint64_t viewportRow() const;
    const std::shared_ptr<DiskLayout> &screenLayout() const { return layout_; }
    void activatePane(bool secondary);
    PagedSession sessionState(bool snapshot = true) const;
    void restoreSession(const PagedSession &state);
    void occurrenceCommand(Command command);
    void beginEndSelection(Command command);
    void markCommand(Command command);
    void incrementalFind(const FindRequest &query,uint64_t origin,bool highlight,bool count = true);
    void clearIncrementalMarks() { ++incrementalEpoch_; incrementalMarks_.clear(); if (!busy_) renderMarks(); }
    DiskSelections globalSelections() const;
    void prepareShutdown(const std::function<void(bool)> &finish);
    void cancelShutdown() { shutdownPrepared_ = false; enable(!busy_); }
    void finishShutdown() { syntaxProgress_.cancel = true; if (document_) document_->discard(); timer_.Stop(); }
    void discardAndClose() {
        if (shutdownPrepared_) return;
        shutdownPrepared_ = true;
        CallAfter([this] {
            finishShutdown();
            if (deleted_) deleted_();
            else Close();
        });
    }
    void trashSource() {
        if (busy() || !document_ || following_) return;
        applyPage([this] {
            start([this] { document_->deleteSource(progress_,error_); },[this] {
                if (!error_.empty() || !document_->sourceMissing()) return;
                // poll() still needs this object after its completion callback.
                discardAndClose();
            });
        });
    }
    void detachSession(bool retain) {
        if (document_) { if (retain) document_->retainRecovery(); else document_->discard(); document_.reset(); }
        timer_.Stop(); pageReady_ = false;
    }
    EditorViews *views() const { return views_; }
    const DiskDocument *document() const { return busy_ ? nullptr : document_.get(); }
    std::string publishedVersion() const { return document_ ? document_->version() : std::string(); }
    std::string symbolLanguage() const {
        for (const auto &[key,value] : syntaxConfiguration_.properties)
            if (key == "notepadsharp.navigation.language") return value;
        return navigationLanguage(path(),syntaxConfiguration_.lexer,
            syntaxConfiguration_.custom ? syntaxConfiguration_.custom->name : "");
    }
    std::string windowLanguage() const {
        // WindowsDlg queries the built-in Lang table; L_USER has no entry.
        return syntaxConfiguration_.custom ? std::string() :
            windowLanguageIdentity(syntaxThemeLanguage(syntaxConfiguration_.properties,syntaxConfiguration_.lexer));
    }
    std::string apiLanguage() const {
        return syntaxThemeLanguage(syntaxConfiguration_.properties,syntaxConfiguration_.lexer);
    }
    // Applies a bounded page draft before pinning immutable extents for a background
    // function scan. The navigation worker never reads the mutable editing document.
    void captureNavigation(const std::function<void(std::unique_ptr<DiskDocument>,const std::string &,const std::string &)> &finish) {
        if (busy() || !document_ || hex_) { finish({},{},"当前分页文档暂不能解析函数列表。"); return; }
        applyPage([this,finish] {
            std::string error;
            auto snapshot = document_->snapshot(error);
            finish(std::move(snapshot),symbolLanguage(),error);
        },[finish] { finish({},{},"无法应用当前页，函数列表保留为空。"); });
    }
    const DiskDocument::Page &page() const { return page_; }
    bool hasUnsavedChanges() const {
        return busy_ ? stableSession_.modified : document_ && (document_->modified() || pageDirty());
    }
    void pollExternalChanges(bool visible,EditorBridge *postReloadView = nullptr);
    void activateExternalReload();
    bool captureFolderSnapshot(FolderSnapshot &snapshot,std::string &error) {
        const bool changingSource = busy_ || playing_ || !pendingInput_.empty() || pendingSession_;
        if ((changingSource && !externalMacroAccess()) || !document_) {
            error = "分页窗口正在写入，请完成或取消任务后搜索。"; return false;
        }
        // Only a bounded page is persisted on the UI thread. Capturing the full document uses hard links.
        if (pageDirty()) {
            const auto length = static_cast<size_t>(editor_->send(SCI_GETLENGTH));
            if (length > draftBudget()) { error = "当前页草稿超过设置中的分页编辑内存预算。"; return false; }
            std::string text(length+1,'\0'),bytes;
            editor_->send(SCI_GETTEXT,text.size(),reinterpret_cast<intptr_t>(text.data())); text.resize(length);
            if (!(hex_ ? DiskEditorUI::parseHex(text,bytes,error) : encodeDiskFragment(text,document_->encoding(),bytes,error)))
                return false;
            const auto range = pageCommitRange();
            if ((bytes != page_.bytes || expandedEdit()) &&
                !document_->replace(range.begin,range.end-range.begin,bytes,error,false)) return false;
            committedPage(std::move(bytes),range.begin); updateTitle();
        }
        snapshot.path = document_->path(); snapshot.diskVersion = document_->version();
        snapshot.readOnly = editor_->send(SCI_GETREADONLY) != 0;
        snapshot.disk = document_->snapshot(error);
        return snapshot.disk != nullptr;
    }
    bool validateFolderSnapshot(const FolderReplacement &file,std::string &error) const {
        if ((busy() && !externalMacroAccess()) || !document_ || pageDirty() || editor_->send(SCI_GETREADONLY) ||
            (file.diskVersion.empty() ? (document_->modified() || !file.spool ||
                document_->sourceHash() != file.spool->document->sourceHash()) : file.diskVersion != document_->version())) {
            error = "分页文档已变化、只读或正在处理，请重新预览：\n"+file.path; return false;
        }
        return true;
    }
    std::unique_ptr<DiskDocument::Adoption> prepareFolderSnapshot(const FolderReplacement &file,std::string &error) {
        if (!validateFolderSnapshot(file,error) || !file.spool) return {};
        DiskDocument::Progress progress;
        return document_->prepareAdoption(*file.spool->document,progress,error);
    }
    bool applyFolderSnapshot(DiskDocument::Adoption &prepared,std::string &error,bool refresh = true) {
        if (!document_->adopt(prepared,error)) return false;
        if (refresh) refreshAdoptedPage(); return true;
    }
    void refreshAdoptedPage() { loadPage(page_.begin); }
    bool replaceSnapshot(const std::string &version,const DiskDocument &output,std::string &error) {
        if (busy() || !document_ || pageDirty() || readOnly_ || fileReadOnly_ || following_ || document_->version() != version) {
            error = "当前分页文档已变化、只读或正在处理，请重新比较。"; return false;
        }
        DiskDocument::Progress progress;
        auto prepared = document_->prepareAdoption(output,progress,error);
        return prepared && applyFolderSnapshot(*prepared,error);
    }
    ToolContext toolContext(const std::string &workspace,std::string &error) {
        ToolContext result; result.file = path(); result.bufferName = bufferName(); result.workspace = workspace;
        const auto selection = globalSelections();
        const auto caret = selectionCaret();
        FolderSnapshot snapshot;
        if (!captureFolderSnapshot(snapshot,error)) return result;
        result.selectionUnsupported = selection.rectangular() || selection.ranges.size() > 1 || selection.virtualSpace();
        DiskDocument::Progress progress; DiskDocument::Location location;
        if (!snapshot.disk->location(caret,location,progress,error)) return result;
        result.line = static_cast<size_t>(location.line); result.column = static_cast<size_t>(location.column);
        DiskDocument::Location start,next;
        if (!snapshot.disk->linePosition(location.line,1,start,progress,error) ||
            !snapshot.disk->linePosition(location.line+1,1,next,progress,error)) return result;
        if (location.line == snapshot.disk->lineCount()) next.byte = snapshot.disk->size();
        std::string line,prefix;
        if (!snapshot.disk->readText(start.byte,next.byte,ResourceLimits::mib(limits_.toolInputMiB),line,progress,error)) {
            result.lineTooLarge = result.wordTooLarge = true; error.clear();
        } else {
            if (!snapshot.disk->readText(start.byte,caret,ResourceLimits::mib(limits_.toolInputMiB),prefix,progress,error)) return result;
            toolContextText(line,prefix.size(),result,limits_);
        }
        if (!result.selectionUnsupported && !readDiskSelectionText(*snapshot.disk,selection.ranges[selection.main],
            ResourceLimits::mib(limits_.toolInputMiB),result.selection,progress,error)) {
            result.selectionTooLarge = true; error.clear();
        }
        return result;
    }
    bool selectedPathWord(std::string &word,std::string &error) {
        const auto selection = globalSelections();
        if (selection.rectangular() || selection.ranges.size() > 1 || selection.virtualSpace()) {
            error = "打开路径需要一个普通选区或一个光标。"; return false;
        }
        FolderSnapshot snapshot;
        if (!captureFolderSnapshot(snapshot,error)) return false;
        DiskDocument::Progress progress;
        const auto range = selectionRange();
        const auto caret = selectionCaret();
        const auto maximum = ResourceLimits::mib(limits_.toolInputMiB);
        std::string selected;
        if (!snapshot.disk->readText(range.begin,range.end,maximum,selected,progress,error)) return false;
        if (selected.find_first_of("\\/") != std::string::npos) { word = std::move(selected); return true; }
        return diskFilenameAtCaret(*snapshot.disk,caret,maximum,word,progress,error);
    }
    void gotoResult(const SearchResult &hit) {
        if (busy_ || !document_) { pendingResult_ = std::make_unique<SearchResult>(hit); return; }
        if (pageDirty() || (hit.diskVersion.empty() ? (document_->modified() ||
                document_->sourceHash() != hit.sourceHash) : document_->version() != hit.diskVersion)) {
            showError("源内容已变化，请重新搜索。"); return;
        }
        const auto select = [this,hit] {
            hex_ = false; mode_->SetSelection(0);
            selectMatch({static_cast<uint64_t>(hit.start),static_cast<uint64_t>(hit.end)});
        };
        if (document_->encoding() == hit.encoding) select();
        else start([this,hit] { document_->reinterpretEncoding(hit.encoding,progress_,error_); },
            [this,select] { if (error_.empty()) select(); });
    }
    bool saveNamedMacro(const std::string &name);
    bool runNamedMacro(const std::string &name,int repetitions = 1);
    bool setMacro(const std::vector<MacroStep> &steps);
    bool playMacroSteps(const std::vector<MacroStep> &steps,int repetitions = 1,bool untilEnd = false);
    const std::vector<MacroStep> &macroSteps() const { return macro_; }
    const std::string &macroError() const { return macroError_; }
    void readMacroLines(const std::function<void(uint64_t,uint64_t,const std::string &)> &finish) {
        if (busy_ || !document_ || hex_) { finish(0,0,"宏的全文行位置需要已就绪的文本视图。"); return; }
        applyPage([this,finish] {
            const auto caret = selectionCaret();
            auto position = std::make_shared<DiskDocument::Location>();
            start([this,caret,position] { document_->location(caret,*position,progress_,error_); },
                [this,position,finish] { finish(position->line-1,document_->lineCount(),error_); });
        },[finish] { finish(0,0,"宏开始前无法应用当前页草稿。"); });
    }
    void rebuildSyntax(const SyntaxConfiguration &configuration,const std::function<void(bool)> &finish = {});
    bool syntaxCurrent() const {
        return syntax_ && document_ && syntaxVersion_ == document_->version() &&
            (syntaxDraft_ ? pageDirty() && syntaxDraftRevision_ == navigationRevision_ && editor_ == syntaxDraftEditor_ : !pageDirty());
    }
    const std::shared_ptr<DiskSyntax> &syntax() const { return syntax_; }
    void toggleSyntaxFold();
    void gotoSyntaxHeader(bool backwards);
    void braceCommand(int command);
    void setPrintSettings(const PrintSettings &settings) { printSettings_ = settings; pageSetup_ = printSetup(settings); printColours_ = settings.syntaxColours; }
    void setResourceLimits(const ResourceLimits &limits) {
        if (validateResourceLimits(limits)) {
            if (limits.layoutLineMiB != limits_.layoutLineMiB || limits.layoutDiskMiB != limits_.layoutDiskMiB) {
                layout_.reset(); otherPane_.layout.reset();
            }
            if (completionJob_) completionJob_->progress.cancel = true;
            limits_ = limits; displayPreference_ = {}; otherPane_.displayPreference = {};
            if (!busy_) bookmarks_.setRangeLimit(limits.bookmarkRanges);
            if (document_) document_->historyMemoryBudget(static_cast<size_t>(ResourceLimits::mib(limits.historyMemoryMiB)));
        }
    }
    void reassignCustomLanguage(const std::string &previousName,const std::string &newName) {
        const auto reassign = [&](SyntaxConfiguration &configuration) {
            if (!configuration.custom || configuration.custom->name != previousName) return;
            auto language = std::make_shared<CustomLanguage>(*configuration.custom);
            language->name = newName; configuration.custom = std::move(language);
            for (auto &[key,value] : configuration.properties)
                if (key=="notepadsharp.language.automatic") value="0";
            if (newName == customLanguageTemplateKey)
                configuration.properties.emplace_back("notepadsharp.udl.template","1");
        };
        reassign(syntaxConfiguration_);
        if (pendingThemeSyntax_) reassign(*pendingThemeSyntax_);
    }
    void refreshAppearance() {
        if (application_) {
            const auto settings = application_->settings();
            views_->send(SCI_SETWRAPMODE,hex_ ? SC_WRAP_NONE : settings.wrap ? SC_WRAP_WORD : SC_WRAP_NONE);
            updateMargins();
        }
        if (completionJob_) completionJob_->progress.cancel = true;
        if (application_) {
            auto config = preferredSyntax();
            if (config.tabWidth != syntaxConfiguration_.tabWidth ||
                config.keywords != syntaxConfiguration_.keywords || config.properties != syntaxConfiguration_.properties ||
                config.lexer != syntaxConfiguration_.lexer) {
                if (!busy() && document_) { pendingThemeSyntax_.reset(); rebuildSyntax(config); }
                else pendingThemeSyntax_ = std::make_unique<SyntaxConfiguration>(std::move(config));
            } else pendingThemeSyntax_.reset();
        }
        applyViewPreferences();
        themeSyntax(); views_->Refresh();
        if (views_->dual() && otherPane_.ready) { swapPane(); themeSyntax(); swapPane(); }
    }
    bool macroRecording() const { return recording_; }
    void setSharedMacroRecording(bool enabled) {
        sharedMacroRecording_ = enabled; recording_ = enabled; recordingLimits_ = limits_;
        views_->send(enabled ? SCI_STARTRECORD : SCI_STOPRECORD);
    }
    void requestMacroGroup() { hostMacroGroupRequested_ = true; }
    void finishMacroGroup() {
        if (hostMacroGroup_ && document_) document_->endUndoAction();
        hostMacroGroup_ = hostMacroGroupRequested_ = false;
    }
    void cancelMacroWork() { progress_.cancel = true; syntaxProgress_.cancel = true; }
    bool playMacroStep(const MacroStep &step) {
        return playMacroSteps({step});
    }
    void playMacro(int repetitions = 1,bool untilEnd = false);
    // Public for real control tests and shared command dispatch.
    void poll() {
        pollCompletion();
        pollSyntax();
        pollMarkup();
        if (!busy_ && std::chrono::steady_clock::now()-lastAttributePoll_ >= std::chrono::seconds(1)) {
            lastAttributePoll_ = std::chrono::steady_clock::now(); refreshFileReadOnly();
        }
        if (!busy_) {
            if (pendingSession_ && document_) {
                const auto state = *pendingSession_; pendingSession_.reset(); restoreSession(state); return;
            }
            if (pendingResult_ && document_) {
                const auto hit = *pendingResult_; pendingResult_.reset(); gotoResult(hit); return;
            }
            if (playing_) { advanceMacro(); return; }
            if (pendingSync_ && document_) {
                const auto request = *pendingSync_; pendingSync_.reset();
                synchronizeViewport(request.view,request.line,request.x); return;
            }
            if (pendingScroll_) {
                const auto row = *pendingScroll_; pendingScroll_.reset(); scrollTo(row); return;
            }
            if (!pendingInput_.empty()) {
                const auto step = pendingInput_.front(); pendingInput_.pop_front();
                pendingInputBytes_ -= sizeof(MacroStep)+step.text.size();
                if (step.message == SCI_UNDO || step.message == SCI_REDO) nativeHistory(step.message == SCI_REDO);
                else if (diskTextEditMessage(step.message)) nativeTextEdit(step);
                else if (diskNavigationMessage(step.message) || diskNativeEditMessage(step.message)) nativeNavigation(step.message,step.w);
                else displayNavigation(step.message);
                return;
            }
            if (pendingThemeSyntax_ && !syntaxActive_ && document_) {
                const auto config = *pendingThemeSyntax_; pendingThemeSyntax_.reset(); rebuildSyntax(config); return;
            }
            if (document_ && pageDirty() && autosave_->GetValue() && !recording_ &&
                dirtySince_ != std::chrono::steady_clock::time_point{} &&
                std::chrono::steady_clock::now()-dirtySince_ >= std::chrono::seconds(1)) {
                dirtySince_ = {};
                applyPage([this] { updateTitle(); updateMargins(); SetStatusText("当前页修改已自动写入恢复区。"); });
            }
            refreshOtherPane();
            if (!busy_) refreshVirtualViews();
            if (!busy_) pollFollowing();
            if (!busy_ && document_ && pageDirty() && !hex_ && !recording_ &&
                (syntaxConfiguration_.lexer != "null" || syntax_) &&
                dirtySince_ != std::chrono::steady_clock::time_point{} &&
                std::chrono::steady_clock::now()-dirtySince_ >= std::chrono::milliseconds(400) &&
                liveSyntaxAttempt_ != navigationRevision_) rebuildLiveSyntax();
            if (!busy_ && document_ && !hex_ && !pageDirty() && !syntaxCurrent() &&
                syntaxAttempt_ != document_->version() && !following_ && !recording_ &&
                (syntaxConfiguration_.lexer != "null" || syntax_)) {
                rebuildSyntax(syntaxConfiguration_);
            }
            if (!busy_ && autoComplete_ && pageReady_ && !recording_ &&
                (completionCaret_ != editor_->send(SCI_GETCURRENTPOS) ||
                 completionVersion_ != std::to_string(navigationRevision_))) {
                completionCaret_ = editor_->send(SCI_GETCURRENTPOS);
                completionVersion_ = std::to_string(navigationRevision_);
                completion(true,true);
                if (!editor_->send(SCI_CALLTIPACTIVE)) completion(false,true);
            }
            return;
        }
        if (!done_) { SetStatusText("后台处理："+std::to_string(progress_.bytes.load())+" 字节"); return; }
        worker_.join(); busy_ = false;
        bookmarks_.setRangeLimit(limits_.bookmarkRanges);
        // Cancellation can arrive after beginFollow or a tail load has finished
        // but before its UI callback. Stop the reader before that callback can
        // schedule more work and clear the cancellation flag.
        if (progress_.cancel && document_ && document_->following()) {
            document_->stopFollow(); following_ = followPending_ = false;
        }
        enable(true);
        if (!error_.empty() || progress_.cancel) { pendingInput_.clear(); pendingInputBytes_ = 0; }
        auto finish = std::move(finish_);
        const bool finishOnError = finishOnError_; finishOnError_ = false;
        if (playing_ && (!error_.empty() || progress_.cancel)) {
            // A completed atomic mutation remains published even if cancellation arrived
            // immediately afterwards. Its callback must retire the old page draft once.
            if ((error_.empty() || finishOnError) && finish) {
                macroError_ = error_.empty() ? "宏已取消；已执行修改可撤销。" : error_;
                macroReady_ = false;
                if (finish) finish();
                if (busy_) return;
            }
            finishMacro(error_.empty() ? "宏已取消；已执行修改可撤销。" : error_);
            return;
        }
        if (!error_.empty()) SetStatusText(DiskEditorUI::wide(error_));
        if (finish) finish();
        if (pendingSession_ && !busy_) {
            const auto state = *pendingSession_; pendingSession_.reset(); restoreSession(state);
        }
        if (playing_ && !busy_ && !macroReady_ && !macroError_.empty()) finishMacro(macroError_);
        if (playing_ && !busy_) advanceMacro();
        refreshOtherPane();
        if (!busy_) refreshVirtualViews();
    }
    void navigate(uint64_t position,bool extend = false) {
        const auto anchor = selectionAnchor();
        if (!busy_ && document_) applyPage([this,position,extend,anchor] {
            const auto target = std::min(position,document_->size());
            const auto visible = extend && target > anchor ?
                (target > pageSize() ? target-pageSize() : (hex_ ? 0 : document_->contentStart())) : target;
            loadPage(visible,[this,extend,anchor,target] {
                setSelection(extend ? anchor : target,target);
                editor_->send(SCI_SCROLLCARET);
                recordNavigation(pageLocation_.line,pageLocation_.column);
            });
        });
    }
    DiskDocument::Match selectionRange() const;
    uint64_t selectionAnchor() const;
    uint64_t selectionCaret() const;
    void setSelection(uint64_t anchor,uint64_t caret);
    void nativeNavigation(unsigned message,uint64_t position = 0,bool menuIndent = false);
    void displayNavigation(unsigned message);
    void nativeTextEdit(const MacroStep &step);
    void nativeSearch(const MacroStep &step);
    void selectAll();
    void replaceSelectionText(const std::string &text);
    void copySelection(bool cut = false,const std::function<void()> &finish = {});
    void clipboardCommand(unsigned message,const std::function<void()> &finish = {});
    void copyRange(DiskDocument::Match range,bool cut,const std::function<void()> &finish = {});
    void exportSelection(const std::string &path);
    const std::vector<DiskDocument::Match> &marks() const { return marks_; }
    bool setBatchMarks(const std::string &version,std::vector<DiskDocument::Match> marks,std::string &error) {
        if (busy() || !document_ || pageDirty() || document_->version() != version) {
            error = "分页文档已变化，请重新标记。"; return false;
        }
        std::sort(marks.begin(),marks.end(),[](const auto &a,const auto &b) {
            return a.begin < b.begin || (a.begin == b.begin && a.end < b.end);
        });
        marks.erase(std::unique(marks.begin(),marks.end(),[](const auto &a,const auto &b) {
            return a.begin == b.begin && a.end == b.end;
        }),marks.end());
        marks_ = std::move(marks); renderMarks(); updateVirtualViewport(); return true;
    }
    const LineBookmarks &bookmarks() const { return bookmarks_; }
    void bookmarkCommand(Command command,const std::string &paste = {});
    void gotoLine(uint64_t line,uint64_t column = 1,const std::function<void()> &finish = {}) {
        if (busy_ || !document_) { initialLine_ = line; initialColumn_ = column; return; }
        recordNavigation(line,column);
        applyPage([this,line,column,finish] {
            start([this,line,column] { document_->linePosition(line,column,jump_,progress_,error_); },
                [this,finish] {
                    if (error_.empty()) {
                        hex_ = false; mode_->SetSelection(0);
                        const auto byte = jump_.byte;
                        loadPage(byte,[this,byte,finish] {
                            setSelection(byte,byte); editor_->send(SCI_SCROLLCARET);
                            if (finish) finish();
                        });
                    }
                });
        });
    }
    void gotoTextPosition(uint64_t position,bool record = false) {
        if (busy() || !document_ || hex_) return;
        applyPage([this,position,record] {
            auto target = std::make_shared<uint64_t>(0);
            start([this,position,target] {
                const auto source = StreamArtifacts::PrintSnapshot::create(*document_,false,progress_,error_);
                if (!source) return;
                uint64_t normalized = 0;
                if (!normalizeGoToOffset([&](uint64_t begin,size_t count,std::string &bytes,std::string &error) {
                    return source->read(begin,count,bytes,error);
                },source->size(),position,normalized,error_)) return;
                if (source->sourcePosition(normalized,*target,progress_,error_))
                    document_->location(*target,jump_,progress_,error_);
            },[this,target,record] {
                if (error_.empty()) {
                    if (record) recordNavigation(jump_.line,jump_.column);
                    loadPage(*target,[this,target] {
                        setSelection(*target,*target); editor_->send(SCI_SCROLLCARET);
                    });
                }
            });
        });
    }
    void promptGoto() {
        if (busy() || !document_ || hex_) return;
        applyPage([this] {
            const auto caret = selectionCaret();
            auto offset = std::make_shared<uint64_t>(0),length = std::make_shared<uint64_t>(0);
            start([this,caret,offset,length] {
                if (!document_->location(caret,jump_,progress_,error_)) return;
                if (document_->utf8Position(caret,*offset,progress_,error_))
                    document_->utf8Position(document_->size(),*length,progress_,error_);
            },[this,offset,length] {
                const auto settings = application_ ? application_->settings() : EditorSettings{};
                GoToDialog dialog(this,jump_.line,document_->lineCount(),*offset,*length,settings,
                    application_ ? application_->gotoOffsetMode() : gotoOffsetMode_);
                dialog.ShowModal(); gotoOffsetMode_ = dialog.offsetMode();
                if (application_) application_->rememberGotoOffsetMode(gotoOffsetMode_);
                const auto request = dialog.request();
                if (request.cancelled) return;
                if (request.offset) gotoTextPosition(request.position,true);
                else gotoLine(request.position,request.column);
            });
        });
    }
    void replaceRegex(const std::string &pattern,const std::string &replacement) {
        DiskSearchRequest request; request.pattern = pattern; request.replacement = replacement;
        request.options.regex = true; request.options.matchCase = true;
        request.action = DiskSearchRequest::Action::ReplaceAll; search(request,false);
    }
    const DiskDocument::SearchResult &searchResult() const { return searchResult_; }
    void searchBytes(const DiskByteRequest &request,bool presentResults = true);
    void convertEncoding(const std::string &encoding,bool mode = false) {
        if (busy_ || !document_ || hex_ || readOnly_ || fileReadOnly_ || following_) return;
        const bool charset = mode && document_->originalCharset();
        const auto change = [this,encoding,mode,charset] {
            applyPage([this,encoding,mode,charset] {
                start([this,encoding,mode,charset] {
                    if (!document_->location(page_.begin,jump_,progress_,error_) ||
                        !(mode ? document_->changeEncodingMode(encoding,progress_,error_,charset) :
                            document_->convertEncoding(encoding,progress_,error_))) return;
                    if (charset) document_->emptyUndoBuffer();
                    document_->linePosition(jump_.line,jump_.column,jump_,progress_,error_);
                },[this,charset] {
                    searchResult_ = {};
                    if (error_.empty()) {
                        regexMessage_ = charset ? "字符集模式已切换。" : "全文编码转换完成，可撤销。";
                        loadPage(jump_.byte);
                    }
                });
            });
        };
        if (charset) confirmCharsetChange(change);
        else change();
    }
    void confirmCharsetChange(const std::function<void()> &change) {
        if (hasUnsavedChanges()) {
            if (showNativeMessage(this,nativeMessage(application_ ? application_->settings() : EditorSettings{},
                "SaveCurrentModifWarning","保存当前修改",
                "切换原版字符集模式需要先保存当前修改，然后重新读取源文件。继续？"),
                wxYES_NO|wxICON_QUESTION) != wxID_YES) return;
            saveTo(false,[change](bool saved) { if (saved) change(); });
            return;
        }
        if ((document_->undoCount() || editor_->send(SCI_CANUNDO)) &&
            showNativeMessage(this,nativeMessage(application_ ? application_->settings() : EditorSettings{},
                "LoseUndoAbilityWarning","丢失撤销能力","此前保存的修改将无法撤销。\n\n继续？"),
                wxYES_NO|wxICON_QUESTION) != wxID_YES) return;
        change();
    }
    void reinterpretAs(const std::string &encoding,bool originalCharset = false) {
        if (busy_ || !document_) return;
        if (originalCharset) {
            confirmCharsetChange([this,encoding] { reloadSource(false,false,nullptr,encoding,true); });
            return;
        }
        applyPage([this,encoding,originalCharset] {
            start([this,encoding,originalCharset] { document_->reinterpretEncoding(encoding,progress_,error_,originalCharset); },
                [this] {
                    if (error_.empty()) { hex_ = false; mode_->SetSelection(0); loadPage(page_.begin); }
                });
        });
    }
    void search(const DiskSearchRequest &request,bool presentResults = true,bool remember = true) {
        if (busy_ || !document_ || hex_) return;
        if ((request.action == DiskSearchRequest::Action::ReplaceOne ||
             request.action == DiskSearchRequest::Action::ReplaceAll) && editor_->send(SCI_GETREADONLY)) {
            SetStatusText("文档只读，无法替换。"); return;
        }
        if (remember) recordSearch(request);
        const auto same = request.pattern == searchRequest_.pattern &&
            request.options.regex == searchRequest_.options.regex && request.options.matchCase == searchRequest_.options.matchCase &&
            request.options.wholeWord == searchRequest_.options.wholeWord && request.options.dotAll == searchRequest_.options.dotAll &&
            request.options.unicode == searchRequest_.options.unicode && request.options.extended == searchRequest_.options.extended;
        const auto previous = searchResult_;
        const auto selectedRange = selectionRange();
        const bool previousSearch = searchRequest_.action == DiskSearchRequest::Action::Next ||
            searchRequest_.action == DiskSearchRequest::Action::Previous || searchRequest_.action == DiskSearchRequest::Action::All;
        const bool repeat = same && previousSearch && previous.found && !pageDirty() &&
            selectedRange.begin == previous.match.begin && selectedRange.end == previous.match.end &&
            (request.action == DiskSearchRequest::Action::Next || request.action == DiskSearchRequest::Action::Previous);
        if (remember) searchRequest_ = request;
        auto options = request.options; options.backwards = request.action == DiskSearchRequest::Action::Previous;
        options.maxMatches = limits_.searchReplacements;
        options.growthLimit = ResourceLimits::mib(limits_.searchGrowthMiB);
        options.memoryLimit = ResourceLimits::mib(limits_.searchMemoryMiB);
        options.timeLimit = limits_.searchTimeMs;
        const auto resultLimit = static_cast<size_t>(limits_.searchResults);
        if (request.inSelection) {
            const auto range = selectionRange();
            if (range.begin == range.end) { showError("请先选择文本范围。"); return; }
            options.rangeBegin = range.begin; options.rangeEnd = range.end;
        }
        if (request.action == DiskSearchRequest::Action::ClearMarks) {
            if (!request.inSelection) {
                marks_.clear();
                if (request.markLine) { bookmarks_.clear(); resetBookmarkSnapshot(); }
                renderMarks(); return;
            }
            auto next = std::make_shared<LineBookmarks>(bookmarks_);
            applyPage([this,request,options,next] {
                start([this,request,options,next] {
                    if (!request.markLine) return;
                    DiskDocument::Location first,last;
                    if (!document_->location(options.rangeBegin,first,progress_,error_) ||
                        !document_->location(options.rangeEnd-1,last,progress_,error_)) return;
                    if (!next->remove(first.line,last.line)) error_ = "选区书签区间超过资源预算。";
                },[this,request,options,next] {
                    if (!error_.empty()) return;
                    clearMarksRange(options.rangeBegin,options.rangeEnd);
                    if (request.markLine) { bookmarks_ = std::move(*next); resetBookmarkSnapshot(); }
                    renderMarks();
                });
            });
            return;
        }
        uint64_t offset = options.backwards ? selectedRange.begin : selectedRange.end;
        if (repeat) {
            options.skipBegin = previous.match.begin;
            offset = options.backwards ? previous.match.begin : previous.match.end;
        }
        const auto action = request.action;
        const bool replaceStops = application_ && application_->settings().replaceStops;
        auto replacedOne = std::make_shared<bool>(false);
        auto replacementCaret = std::make_shared<uint64_t>(selectedRange.begin);
        auto rows = std::make_shared<std::vector<SearchResult>>();
        auto markedLines = std::make_shared<LineBookmarks>(request.purge && !request.inSelection ? LineBookmarks{} : bookmarks_);
        markedLines->setRangeLimit((playing_ ? macroLimits_ : limits_).bookmarkRanges);
        applyPage([this,request,options,offset,action,presentResults,markedLines,resultLimit,selectedRange,replaceStops,
                   replacedOne,replacementCaret,rows] {
            start([this,request,options,offset,action,markedLines,resultLimit,selectedRange,replaceStops,replacedOne,replacementCaret,rows,presentResults] {
                using Action = DiskSearchRequest::Action;
                searchResult_ = {};
                if (action == Action::ReplaceAll) {
                    document_->replaceText(request.pattern,request.replacement,options,regexMatches_,progress_,error_);
                    return;
                }
                if (action == Action::ReplaceOne) {
                    auto probe = options; probe.skipBegin = UINT64_MAX; probe.backwards = false;
                    if (!document_->searchText(request.pattern,probe,selectedRange.begin,searchResult_,progress_,error_)) return;
                    if (!searchResult_.found || searchResult_.match.begin != selectedRange.begin ||
                        searchResult_.match.end != selectedRange.end) return;
                    const auto match = searchResult_.match;
                    const auto beforeSize = document_->size();
                    if (!document_->replaceText(request.pattern,request.replacement,probe,regexMatches_,progress_,error_,&match)) return;
                    *replacedOne = regexMatches_ != 0;
                    *replacementCaret = match.begin+(document_->size()-(beforeSize-(match.end-match.begin)));
                    searchResult_ = {};
                    if (replaceStops) return;
                    auto next = options;
                    if (match.begin == match.end) next.skipBegin = *replacementCaret;
                    document_->searchText(request.pattern,next,*replacementCaret,searchResult_,progress_,error_);
                    return;
                }
                const bool enumeration = action == Action::All || action == Action::Count || action == Action::Mark;
                if (!document_->searchText(request.pattern,options,std::min(offset,document_->size()),searchResult_,
                        progress_,error_,enumeration,action == Action::Count ? 0 : resultLimit)) return;
                if (action == Action::All && presentResults && application_) {
                    size_t bytes = 0;
                    for (const auto &match : searchResult_.matches) {
                        if (progress_.cancel) return;
                        DiskDocument::Location location;
                        if (!document_->location(match.begin,location,progress_,error_)) return;
                        SearchResult hit; hit.start = match.begin; hit.end = match.end;
                        hit.path = document_->path(); hit.label = hit.path;
                        hit.line = location.line; hit.column = location.column;
                        hit.rawOffsets = true; hit.diskVersion = document_->version(); hit.encoding = document_->encoding();
                        if (!searchSnippet(hit,*document_,match.begin,error_)) return;
                        bytes += sizeof(SearchResult)+hit.path.size()+hit.label.size()+hit.snippet.size()+hit.diskVersion.size();
                        if (bytes > options.memoryLimit) { error_ = "搜索结果超过内存资源预算。"; return; }
                        rows->push_back(std::move(hit));
                    }
                }
                if (action == Action::Mark && searchResult_.limited) {
                    error_ = "搜索标记超过结果条数预算，原有标记保留。"; return;
                }
                if (action == Action::Mark && request.purge && request.markLine && request.inSelection) {
                    DiskDocument::Location first,last;
                    if (!document_->location(options.rangeBegin,first,progress_,error_) ||
                        !document_->location(options.rangeEnd-1,last,progress_,error_)) return;
                    if (!markedLines->remove(first.line,last.line)) { error_ = "选区书签区间超过资源预算。"; return; }
                }
                if (action == Action::Mark && request.markLine) for (const auto &match : searchResult_.matches) {
                    DiskDocument::Location first,last;
                    if (!document_->location(match.begin,first,progress_,error_) ||
                        !document_->location(match.end > match.begin ? match.end-1 : match.begin,last,progress_,error_)) return;
                    if (!markedLines->add(first.line,last.line)) { error_ = "匹配行书签超过资源预算。"; return; }
                }
            },[this,request,options,action,presentResults,markedLines,replacedOne,replacementCaret,rows] {
                using Action = DiskSearchRequest::Action;
                if (!error_.empty()) return;
                if (action == Action::Mark) {
                    if (request.purge) {
                        if (request.inSelection) clearMarksRange(options.rangeBegin,options.rangeEnd);
                        else marks_.clear();
                    }
                    marks_.insert(marks_.end(),searchResult_.matches.begin(),searchResult_.matches.end());
                    std::sort(marks_.begin(),marks_.end(),[](const auto &a,const auto &b) { return a.begin < b.begin || (a.begin == b.begin && a.end < b.end); });
                    marks_.erase(std::unique(marks_.begin(),marks_.end(),[](const auto &a,const auto &b) {
                        return a.begin == b.begin && a.end == b.end;
                    }),marks_.end());
                    if (request.markLine) { bookmarks_ = std::move(*markedLines); resetBookmarkSnapshot(); }
                    renderMarks();
                    SetStatusText("已标记 "+std::to_string(marks_.size())+" 处"+(searchResult_.limited ? "（达到结果上限）" : ""));
                    return;
                }
                if (action == Action::ReplaceOne) {
                    if (*replacedOne) marks_.clear();
                    if (searchResult_.found) { selectMatch(searchResult_.match); return; }
                    if (*replacedOne) {
                        const auto caret = *replacementCaret;
                        loadPage(caret,[this,caret] {
                            setSelection(caret,caret); editor_->send(SCI_SCROLLCARET);
                            SetStatusText("已替换 1 处，可撤销。");
                        });
                    } else {
                        if (playing_) macroError_ = "宏已停止：没有可替换的匹配；已执行修改可整次撤销。";
                        SetStatusText("没有可替换的匹配。");
                    }
                    return;
                }
                if (action == Action::ReplaceAll) {
                    marks_.clear();
                    regexMessage_ = "全文替换 "+std::to_string(regexMatches_)+" 个匹配，可撤销。";
                    searchResult_ = {}; loadPage(page_.begin); return;
                }
                if (action == Action::Count || action == Action::All) {
                    SetStatusText("全文匹配："+std::to_string(searchResult_.count)+(searchResult_.limited ? "（显示结果已达上限）" : ""));
                    if (action == Action::All && presentResults && application_) {
                        application_->publishSearchResults("搜索："+request.pattern+"\n全文匹配："+std::to_string(searchResult_.count)+
                            (searchResult_.limited ? "（显示结果已达上限）" : ""),std::move(*rows)); return;
                    }
                    if (action == Action::All && presentResults && !searchResult_.matches.empty()) {
                        DiskSearchResults dialog(this,searchResult_);
                        if (dialog.ShowModal() == wxID_OK && dialog.selection() >= 0)
                            selectMatch(searchResult_.matches[static_cast<size_t>(dialog.selection())]);
                    }
                    return;
                }
                if (!searchResult_.found) {
                    if (playing_) macroError_ = "宏已停止：全文没有更多匹配；已执行修改可整次撤销。";
                    SetStatusText("全文没有更多匹配。"); return;
                }
                selectMatch(searchResult_.match);
            });
        });
    }
    void selectMatch(DiskDocument::Match match) {
        if (busy_ || !document_) return;
        const auto result = searchResult_;
        loadPage(match.begin,[this,match,result] {
            setSelection(match.begin,match.end);
            views_->activeView()->send(SCI_SCROLLCARET);
            searchResult_ = result; searchResult_.match = match; searchResult_.found = true;
            SetStatusText(DiskEditorUI::wide("匹配字节 "+std::to_string(match.begin)+"–"+std::to_string(match.end)+
                (match.end > page_.end ? "（跨页，当前显示首段）" : "")+(result.wrapped ? " · 已循环查找" : "")));
        });
    }
    void applyPage(const std::function<void()> &finish,const std::function<void()> &failure = {}) {
        if (busy_ || !document_) { if (failure) failure(); return; }
        if (!pageDirty()) { finish(); return; }
        if (editor_->send(SCI_GETLENGTH) > static_cast<intptr_t>(draftBudget())) {
            showError("当前页草稿超过设置中的分页编辑内存预算。"); if (failure) failure(); return;
        }
        const auto length = static_cast<size_t>(editor_->send(SCI_GETLENGTH));
        std::string text(length+1,'\0'),bytes,error;
        editor_->send(SCI_GETTEXT,text.size(),reinterpret_cast<intptr_t>(text.data())); text.resize(length);
        if (!(hex_ ? DiskEditorUI::parseHex(text,bytes,error) : encodeDiskFragment(text,document_->encoding(),bytes,error))) {
            showError(error); if (failure) failure(); return;
        }
        if (bytes == page_.bytes && !expandedEdit()) { committedPage(bytes,page_.begin); finish(); return; }
        const auto range = pageCommitRange();
        const auto begin = range.begin, count = range.end-range.begin;
        if (!draftChangeError_.empty()) { showError(draftChangeError_); if (failure) failure(); return; }
        const auto changes = draftChanges_;
        auto published = std::make_shared<bool>(false);
        start([this,begin,count,bytes,published,changes] {
                  *published = document_->replace(begin,count,bytes,error_,false,&progress_,changes.empty() ? nullptr : &changes);
                  // Freeze native draft marker movement at this exact revision. A later
                  // hidden-range edit must remap from it, even if no page reload intervenes.
                  if (*published) syncBookmarks();
              },
              [this,finish,failure,bytes,begin,published] {
                  if (*published) committedPage(bytes,begin);
                  if (error_.empty()) finish();
                  else if (failure) failure();
              },true);
    }
    void transformText(Command command);
    void insertColumn(const ColumnRequest &request);
    void computeHash(StreamArtifacts::Hash algorithm,
                     const std::function<void(const std::string &,const std::string &)> &finish,bool textSelection = false,
                     bool originalCString = false) {
        if (busy_ || !document_) return;
        if (textSelection && !hex_) {
            if (originalCString && editor_->send(SCI_GETSELECTIONS) == 1 &&
                (editor_->send(SCI_SELECTIONISRECTANGLE) ||
                 editor_->send(SCI_GETSELECTIONNANCHORVIRTUALSPACE,0) ||
                 editor_->send(SCI_GETSELECTIONNCARETVIRTUALSPACE,0))) {
                const auto length = editor_->send(SCI_GETSELTEXT)+1;
                if (length > static_cast<int64_t>(ResourceLimits::mib(limits_.toolInputMiB))+1) {
                    finish({},"文本哈希输入超过资源限额。"); return;
                }
                auto input = std::make_shared<std::string>(std::max<intptr_t>(1,length),'\0');
                editor_->send(SCI_GETSELTEXT,0,reinterpret_cast<intptr_t>(input->data()));
                input->resize(input->find('\0'));
                auto value = std::make_shared<std::string>();
                start([this,input,value,algorithm] {
                    StreamArtifacts::hash([input](uint64_t p,size_t n,std::string &bytes,std::string &) {
                        bytes = input->substr(p,n); return true;
                    },input->size(),algorithm,progress_,*value,error_);
                },[this,value,finish] { finish(*value,error_); });
                return;
            }
            if (multiSelections_.rectangular() || multiSelections_.ranges.size() > 1 ||
                editor_->send(SCI_GETSELECTIONS) != 1 || editor_->send(SCI_SELECTIONISRECTANGLE)) {
                finish({},"文本哈希需要一个普通选区。"); return;
            }
            const auto selected = selectionRange();
            preparePrintSnapshot([this,algorithm,selected,finish,originalCString](auto source,const std::string &error) {
                if (!source || !error.empty()) { finish({},error); return; }
                auto value = std::make_shared<std::string>();
                start([this,algorithm,selected,source,value,originalCString] {
                    uint64_t begin = 0,end = source->size();
                    if (selected.begin != selected.end &&
                        (!source->utf8Position(selected.begin,begin,progress_,error_) ||
                         !source->utf8Position(selected.end,end,progress_,error_))) return;
                    if (originalCString) for (uint64_t at = begin;at < end;) {
                        if (progress_.cancel) { error_ = "已取消哈希计算。"; return; }
                        std::string bytes;
                        const auto count = static_cast<size_t>(std::min<uint64_t>(65536,end-at));
                        if (!source->read(at,count,bytes,error_)) return;
                        const auto zero = bytes.find('\0');
                        if (zero != std::string::npos) { end = at+zero; break; }
                        at += bytes.size();
                    }
                    StreamArtifacts::hash([source,begin](uint64_t p,size_t n,std::string &bytes,std::string &e) {
                        return source->read(begin+p,n,bytes,e);
                    },end-begin,algorithm,progress_,*value,error_);
                },[this,value,finish] { finish(*value,error_); });
            });
            return;
        }
        auto value = std::make_shared<std::string>();
        applyPage([this,algorithm,value,finish] {
            start([this,algorithm,value] {
                StreamArtifacts::hash([this](uint64_t pos,size_t count,std::string &bytes,std::string &e) {
                    return document_->read(pos,count,bytes,e);
                },document_->size(),algorithm,progress_,*value,error_);
            },[this,value,finish] { updateTitle(); finish(*value,error_); });
        });
    }
    void computeStatistics(const std::function<void(const TextStatistics &,uint64_t,const std::string &)> &finish) {
        if (busy_ || !document_ || hex_) return;
        const auto selection = globalSelections();
        uint64_t selectedBytes = 0;
        for (const auto &range : selection.ranges) selectedBytes += range.end()-range.begin();
        preparePrintSnapshot([this,finish,selection,selectedBytes](auto source,const std::string &error) {
            if (!source || !error.empty()) { finish({},selectedBytes,error); return; }
            auto value = std::make_shared<TextStatistics>();
            start([this,source,value,selection] {
                if (!textStatistics([source](uint64_t p,size_t n,std::string &bytes,std::string &e) {
                    return source->read(p,n,bytes,e);
                },source->size(),progress_,*value,error_)) return;
                std::vector<SummarySelection> summarySelections;
                for (const auto &range : selection.ranges) {
                    uint64_t begin = 0,end = 0;
                    if (!source->utf8Position(range.begin(),begin,progress_,error_) ||
                        !source->utf8Position(range.end(),end,progress_,error_)) return;
                    if (range.anchor < range.caret || (range.anchor == range.caret && range.anchorByte <= range.caretByte)) {
                        begin += range.anchorByte; end += range.caretByte;
                    } else { begin += range.caretByte; end += range.anchorByte; }
                    TextStatistics part;
                    if (!textStatistics([source,begin](uint64_t p,size_t n,std::string &bytes,std::string &e) {
                        return source->read(begin+p,n,bytes,e);
                    },end-begin,progress_,part,error_)) return;
                    value->selectedUtf8Bytes += end-begin;
                    value->selectedCharacters += part.charactersWithLineEndings;
                    DiskDocument::Location first,last;
                    if (!document_->location(range.begin(),first,progress_,error_) ||
                        !document_->location(range.end(),last,progress_,error_)) return;
                    value->selectedLineBreaks += last.line-first.line;
                    summarySelections.push_back({begin,end,first.line,last.line});
                }
                value->selectedRanges = selection.ranges.size() == 1 ? (value->selectedUtf8Bytes ? 1 : 0) :
                    selection.rectangular() ? 1 : selection.ranges.size();
                if (originalSummaryUsesUtf8(document_->encoding(),document_->originalCharset())) {
                    if (!summaryUtf8SelectedCharacters([source](uint64_t position,size_t count,std::string &bytes,std::string &error) {
                        return source->read(position,count,bytes,error);
                    },source->size(),summarySelections,progress_,value->summarySelectedCharacters,error_)) return;
                    value->summarySelectedKnown = true;
                }
            },[this,value,finish,selectedBytes] { finish(*value,selectedBytes,error_); });
        });
    }
    void preparePrintSnapshot(const std::function<void(std::shared_ptr<StreamArtifacts::PrintSnapshot>,const std::string &)> &finish) {
        if (busy_ || !document_) return;
        const bool hex = hex_;
        auto value = std::make_shared<std::shared_ptr<StreamArtifacts::PrintSnapshot>>();
        applyPage([this,hex,value,finish] {
            start([this,hex,value] { *value = StreamArtifacts::PrintSnapshot::create(*document_,hex,progress_,error_); },
                [this,value,finish] { updateTitle(); finish(*value,error_); });
        });
    }
    void prepareStyledPrintSnapshot(const std::function<void(std::shared_ptr<StreamArtifacts::PrintSnapshot>,
        std::shared_ptr<DiskSyntax>,const std::string &)> &finish) {
        if (busy_ || !document_) return;
        const auto configuration = syntaxConfiguration_;
        const auto limits = limits_;
        const bool style = !hex_ && printColours_ && (configuration.lexer != "null" || configuration.custom);
        const DiskSyntax::Options options{ResourceLimits::mib(limits.syntaxDiskMiB),uint64_t(limits.syntaxLines),
            static_cast<size_t>(ResourceLimits::kib(limits.syntaxTokenKiB)),
            {static_cast<size_t>(limits.udlNesting),static_cast<size_t>(limits.udlStates)}};
        preparePrintSnapshot([this,configuration,options,style,finish](auto source,const std::string &error) {
            if (!source || !style) { finish(source,{},error); return; }
            auto styled = std::make_shared<std::shared_ptr<DiskSyntax>>();
            start([this,source,configuration,options,styled] {
                *styled = DiskSyntax::create(source,configuration,options,progress_,error_);
            },[this,source,styled,finish] {
                finish(*styled ? source : nullptr,*styled,error_);
            },true);
        });
    }
    void findBytes(const std::string &needle,uint64_t startOffset) {
        if (busy_ || !document_) return;
        applyPage([this,needle,startOffset] {
            start([this,needle,startOffset] {
                DiskBytePattern pattern{needle,std::string(needle.size(),static_cast<char>(0xff))};
                DiskByteOptions options; options.wrap = false;
                searchDiskBytes(*document_,pattern,options,startOffset,false,searchResult_,progress_,error_);
            },
                  [this] {
                      if (!error_.empty()) return;
                      if (!searchResult_.found) { SetStatusText("没有找到匹配。"); return; }
                      selectMatch(searchResult_.match);
                  });
        });
    }
private:
    SyntaxConfiguration preferredSyntax(bool nameChanged = false) const {
        if (!application_) return syntaxConfiguration_;
        const auto identity = path().empty() ? bufferName() : path();
        if (nameChanged && !languageFromMenu_) return application_->syntaxForPath(identity);
        auto config = application_->themedSyntax(application_->languagePreferences(syntaxConfiguration_));
        if (syntaxConfiguration_.custom)
            config = application_->syntaxForPath(identity,-1,syntaxConfiguration_.custom->name);
        for (const auto &[key,value] : syntaxConfiguration_.properties) {
            if (key == "notepadsharp.udl.template" && value == "1")
                config = application_->syntaxForPath(identity,-1,customLanguageTemplateKey);
            if (key == "notepadsharp.language.automatic" && value == "1")
                config = application_->syntaxForPath(identity);
        }
        return config;
    }
    std::unique_ptr<DiskDocument> document_;
    DiskDocument::Page page_;
    DiskDocument::Progress progress_;
    std::thread worker_;
    std::thread syntaxWorker_;
    DiskDocument::Progress syntaxProgress_;
    std::atomic<bool> syntaxDone_{false};
    bool syntaxActive_ = false;
    std::string syntaxError_;
    std::shared_ptr<DiskSyntax> syntaxResult_;
    std::function<void()> syntaxFinish_;
    std::function<void(int)> hostCommand_;
    std::function<void()> deleted_;
    void startSyntax(const std::shared_ptr<const DiskDocument> &source,const SyntaxConfiguration &configuration,
        const DiskSyntax::Options &options,const std::shared_ptr<DiskSyntax> &previous,const std::function<void()> &finish);
    void pollSyntax();
    std::atomic<bool> done_{false};
    std::string input_;
    std::string bufferName_;
    bool tabRenamed_ = false;
    bool languageFromMenu_ = false;
    notepadsharp::wxui::FileDialogHandler fileDialogHandler_;
    std::string cacheRoot_;
    bool busy_ = false, hex_ = false, pageReady_ = false;
    bool recoveryInput_ = false;
    bool readOnly_ = false;
    bool fileReadOnly_ = false;
    std::chrono::steady_clock::time_point lastAttributePoll_{};
    FileStamp observedSource_;
    bool observedSourceKnown_ = false,pollingExternal_ = false,deferredExternalReload_ = false;
    void observeExternalSource() { observedSource_ = FileStamp::read(path()); observedSourceKnown_ = true; }
    void markExternalUnsynchronized() {
        std::string error;
        if (!document_->markUnsynchronized(error)) showError(error);
        updateTitle();
    }
    std::unique_ptr<MarkupJob> markupJob_;
    std::string markupJobKey_,markupRenderedKey_;
    std::string markupKey() const {
        const auto s = application_ ? application_->settings() : EditorSettings{};
        return navigationKey()+":"+std::to_string(selectionCaret())+":"+std::to_string(page_.begin)+":"+
            std::to_string(otherPane_.page.begin)+":"+std::to_string(editor_ == views_->primary())+":"+
            std::to_string(s.tagHighlight)+std::to_string(s.tagAttributes)+std::to_string(s.tagNonHtml);
    }
    void pollMarkup() {
        if (!document_ || busy_ || loadingPage_ || hex_ || !pageReady_) return;
        const auto settings = application_ ? application_->settings() : EditorSettings{};
        const auto key = markupKey();
        if (markupJob_ && markupJobKey_ != key) markupJob_->progress.cancel = true;
        if (markupJob_ && markupJob_->done()) {
            if (markupJobKey_ == key) {
                const auto result = markupJob_->result;
                renderMarkup([this](unsigned m,uintptr_t w,intptr_t l) { return editor_->send(m,w,l); },
                    result,settings.tagAttributes,markupJob_->origins[0]);
                if (views_->dual() && otherPane_.ready && !otherPane_.hex) {
                    auto *other = editor_ == views_->primary() ? views_->secondary() : views_->primary();
                    renderMarkup([other](unsigned m,uintptr_t w,intptr_t l) { return other->send(m,w,l); },
                        result,settings.tagAttributes,markupJob_->origins[1]);
                }
                markupRenderedKey_ = key;
                if (!markupJob_->error.empty()) SetStatusText(DiskEditorUI::wide(markupJob_->error));
            }
            markupJob_.reset();
        }
        if (markupJob_ || key == markupRenderedKey_) return;
        if (!settings.tagHighlight || !markupLanguage(apiLanguage())) {
            renderMarkup([this](unsigned m,uintptr_t w,intptr_t l) { return views_->send(m,w,l); },{},false);
            markupRenderedKey_ = key; return;
        }
        if (!syntaxCurrent()) {
            renderMarkup([this](unsigned m,uintptr_t w,intptr_t l) { return editor_->send(m,w,l); },{},false);
            return;
        }
        markupJobKey_ = key;
        markupJob_ = std::make_unique<MarkupJob>(syntax_->source(),selectionCaret(),page_.begin,otherPane_.page.begin,
            apiLanguage() == "xml" || std::filesystem::u8path(path()).extension() == ".xhtml",settings.tagNonHtml,limits_);
    }
    void setLineEnding(int mode) {
        views_->primary()->send(SCI_SETEOLMODE,mode);
        views_->secondary()->send(SCI_SETEOLMODE,mode);
    }
    void initializeLineEnding() {
        const auto settings = application_ ? application_->settings() : EditorSettings{};
        const auto fallback = settings.defaultEol >= 0 ? settings.defaultEol :
#ifdef _WIN32
            SC_EOL_CRLF;
#else
            SC_EOL_LF;
#endif
        setLineEnding(document_->firstLineEnding() < 0 ? fallback : document_->firstLineEnding());
    }
    bool pinned_ = false, autoComplete_ = true;
    int tabColor_ = -1;
    std::string completionVersion_;
    intptr_t completionCaret_ = -1;
    void completion(bool callTip = false,bool automatic = false,int sourceMode = -1);
    void completePath();
    void pollCompletion();
    std::unique_ptr<CompletionJob> completionJob_;
    std::unique_ptr<PathCompletionJob> pathCompletionJob_;
    CallTip currentCallTip_;
    std::map<EditorBridge *,AutomaticInputState> automaticInputs_;
    void cycleCallTip(int direction);
    uint64_t completionRevision_ = 0;
    EditorBridge *completionEditor_ = nullptr;
    intptr_t completionPosition_ = 0,completionPrefixBytes_ = 0;
    std::string completionDocumentVersion_;
    std::chrono::steady_clock::time_point completionDeadline_;
public:
    bool completionPending() const { return completionJob_ || pathCompletionJob_; }
    const CallTip &activeCallTip() const { return currentCallTip_; }
private:
    void reloadSource(bool external = false,bool goEnd = false,EditorBridge *endView = nullptr,
        const std::string &forcedEncoding = {},bool charsetConfirmed = false);
    void foldAllSyntax(int level = -1,bool expand = false);
    void hideSyntaxLines();
    std::vector<DiskDocument::Match> hiddenSyntax_;
    std::string syntaxAttempt_;
    bool syntaxDraft_ = false;
    uint64_t syntaxDraftRevision_ = 0, liveSyntaxAttempt_ = UINT64_MAX;
    EditorBridge *syntaxDraftEditor_ = nullptr;
    void rebuildLiveSyntax();
    bool following_ = false, followPending_ = false;
    std::chrono::steady_clock::time_point lastFollow_{};
    void followTail(const std::function<void()> &finish = {});
    EditorBridge *editor_ = nullptr;
    EditorViews *views_ = nullptr;
    DiskOverviewPanel *overview_ = nullptr;
    ViewSync sync_;
    bool scrolling_ = false;
    uint64_t virtualTotal_ = 1, syncedByte_ = UINT64_MAX;
    int syncedX_ = -1;
    struct SyncViewportRequest { EditorBridge *view; intptr_t line,x; };
    std::unique_ptr<SyncViewportRequest> pendingSync_;
    intptr_t syncedLine_ = -1;
    std::vector<std::pair<uint64_t,uint64_t>> hiddenLineIntervals(EditorBridge *view) const;
    std::unique_ptr<uint64_t> pendingScroll_;
    std::string overviewAttempt_;
    std::shared_ptr<DiskLayout> layout_;
    std::vector<NSLineLayout> layoutProjection_;
    bool layoutCurrent(EditorBridge *view) const;
    void ensureLayout(const std::function<void()> &finish);
    uint64_t layoutRow(EditorBridge *view) const;
    uint64_t visibleToLayoutRow(EditorBridge *view,uint64_t row) const;
    void bindVirtualScroll();
    void updateVirtualViewport();
    void refreshVirtualViews();
    void scrollToByte(uint64_t byte,const std::function<void()> &finish = {});
    uint64_t viewportByte() const;
    wxChoice *mode_ = nullptr;
    wxButton *cancel_ = nullptr;
    wxCheckBox *backup_ = nullptr;
    wxCheckBox *autosave_ = nullptr, *continuous_ = nullptr;
    wxTimer timer_;
    std::vector<wxWindow *> controls_;
    std::function<void()> finish_;
    std::function<void()> changed_;
    uint64_t navigationRevision_ = 0;
    std::function<void(const wxString &)> status_;
    wxStaticText *localStatus_ = nullptr;
    wxString statusText_;
    std::unique_ptr<wxMenu> commands_;
    void SetStatusText(const wxString &text) {
        statusText_ = text; localStatus_->SetLabel(text);
        if (status_) status_(text);
    }
    std::string error_;
    DiskSearchRequest searchRequest_;
    DiskDocument::SearchResult searchResult_;
    std::unique_ptr<SearchResult> pendingResult_;
    wxPageSetupDialogData pageSetup_ = printSetup({});
    bool printColours_ = true;
    PrintSettings printSettings_;
    std::string regexMessage_;
    uint64_t regexMatches_ = 0, initialLine_ = 0, initialColumn_ = 1;
    DiskDocument::Location pageLocation_,jump_;
    std::chrono::steady_clock::time_point dirtySince_{},lastEdge_{};
    std::vector<MacroStep> macro_;
    std::vector<MacroStep> playbackSteps_;
    App *application_ = nullptr;
    int historyDisplay_ = 1;
    SyntaxConfiguration syntaxConfiguration_;
    std::unique_ptr<SyntaxConfiguration> pendingThemeSyntax_;
    std::shared_ptr<DiskSyntax> syntax_;
    std::string syntaxVersion_;
    struct CollapsedSyntax { uint64_t begin = 0,end = 0; };
    std::map<uint64_t,CollapsedSyntax> collapsedSyntax_;
    struct DisplayPreference {
        std::string text,styles,version;
        size_t position = 0;
        uint64_t caret = UINT64_MAX;
        int width = 0,wrap = 0,zoom = 0;
    } displayPreference_;
    ResourceLimits limits_,macroLimits_;
    ColumnEditorSettings columnEditorSettings_;
    size_t displayBudget() const {
        return static_cast<size_t>(ResourceLimits::mib((playing_ ? macroLimits_ : limits_).displayMiB));
    }
    std::deque<MacroStep> pendingInput_;
    size_t pendingInputBytes_ = 0;
    size_t draftBudget() const {
        return static_cast<size_t>(ResourceLimits::mib((playing_ ? macroLimits_ : limits_).pageDraftMiB));
    }
    void queueInput(MacroStep step) {
        if (playing_ || progress_.cancel) return;
        const bool combine = !pendingInput_.empty() && step.kind == 0 && step.message == SCI_REPLACESEL && step.w == 1 &&
            pendingInput_.back().kind == 0 && pendingInput_.back().message == step.message && pendingInput_.back().w == 1;
        const auto bytes = (combine ? 0 : sizeof(MacroStep))+step.text.size();
        const auto budget = ResourceLimits::mib(limits_.inputQueueMiB);
        if (pendingInputBytes_ <= budget && bytes <= budget-pendingInputBytes_) {
            pendingInputBytes_ += bytes;
            if (combine) pendingInput_.back().text += step.text;
            else pendingInput_.push_back(std::move(step));
        } else SetStatusText("输入队列超过设置中的内存预算，请等待当前操作完成。");
    }
    size_t macroIndex_ = 0, macroActions_ = 0;
    int macroIteration_ = 0, macroRepetitions_ = 1;
    bool macroReady_ = false, macroGlobal_ = false, macroUntilEnd_ = false, macroGroup_ = false, macroFinishing_ = false;
    bool sharedMacroRecording_ = false, hostMacroGroupRequested_ = false, hostMacroGroup_ = false;
    uint64_t macroBefore_ = 0, macroInitialSize_ = 0;
    std::string macroError_;
    std::chrono::steady_clock::time_point macroDeadline_;
    bool loadingPage_ = false;
    bool selectionValid_ = false, renderingSelection_ = false, extendSelection_ = false;
    uint64_t anchor_ = 0, caret_ = 0;
    uint64_t nativeSearchAnchor_ = 0;
    std::shared_ptr<StreamArtifacts::PrintSnapshot> nativeSearchSnapshot_;
    std::string nativeSearchVersion_;
    intptr_t visibleAnchor_ = 0, visibleCaret_ = 0;
    DiskSelections multiSelections_;
    std::string multiVersion_;
    DiskSelections nativeSelectionProjection_;
    DiskSelections mouseSelections_;
    bool mouseSelecting_ = false,mouseAppending_ = false;
    bool mouseInside_ = false;
    int mouseType_ = 0;
    wxPoint mouseLastPoint_;
    std::chrono::steady_clock::time_point mouseLastClick_{};
    uint64_t mouseAnchor_ = 0;
    bool globalMouseDown(EditorBridge *view,wxMouseEvent &event);
    void updateMouseSelection(uint64_t caret) {
        if (!document_ || mouseSelections_.empty()) return;
        auto next = mouseSelections_;
        if (mouseType_) {
            const auto initial = mouseSelections_.ranges[mouseSelections_.main];
            const auto p = localPosition(caret);
            DiskSelection range = initial;
            if (mouseType_ == 1) {
                if (caret < initial.begin()) range = {initial.end(),rawPosition(editor_->send(SCI_WORDSTARTPOSITION,p,0))};
                else if (caret >= initial.end()) range = {initial.begin(),rawPosition(editor_->send(SCI_WORDENDPOSITION,p,0))};
            } else {
                const auto line = editor_->send(SCI_LINEFROMPOSITION,p),nextLine = editor_->send(SCI_POSITIONFROMLINE,line+1);
                range = caret < initial.begin() ?
                    DiskSelection{initial.end(),rawPosition(editor_->send(SCI_POSITIONFROMLINE,line))} :
                    DiskSelection{initial.begin(),rawPosition(nextLine < 0 ? editor_->send(SCI_GETLENGTH) : nextLine)};
            }
            next = replaceDiskMainSelection(std::move(next),range,true);
        } else if (mouseAppending_) next = addDiskSelection(std::move(next),{mouseAnchor_,caret});
        else next.ranges[next.main] = {mouseAnchor_,caret};
        multiSelections_ = std::move(next); multiVersion_ = document_->version();
        const auto &main = multiSelections_.ranges[multiSelections_.main];
        anchor_ = main.anchor; caret_ = main.caret; selectionValid_ = true;
        displayPreference_ = {}; renderSelection();
    }
    void publishSelections(DiskSelections selection,bool scroll = true);
    void multiEdit(const DiskNavigationRequest &request);
    void remapMarks(const std::vector<DiskEditSpan> &edits);
    void nativeMultiple(const MacroStep &step,bool rectangularPaste = false);
    bool routeSelectionCommand(EditorBridge *view,unsigned message,uintptr_t w,intptr_t l);
    void pasteSelection();
    struct ExpandedEdit {
        DiskDocument::Match range;
        uint64_t anchor = 0, caret = 0;
        int64_t depth = 0;
    };
    std::unique_ptr<ExpandedEdit> expanded_;
    struct Pane {
        std::shared_ptr<DiskLayout> layout;
        std::vector<NSLineLayout> layoutProjection;
        DiskDocument::Page page;
        DiskDocument::Location location;
        std::string version;
        bool hex = false, ready = false, selection = false;
        uint64_t anchor = 0, caret = 0;
        uint64_t nativeSearchAnchor = 0;
        intptr_t visibleAnchor = 0, visibleCaret = 0;
        std::unique_ptr<ExpandedEdit> expanded;
        std::map<uint64_t,CollapsedSyntax> collapsedSyntax;
        std::vector<DiskDocument::Match> hiddenSyntax;
        DisplayPreference displayPreference;
        DiskSelections multiSelections;
        std::string multiVersion;
        DiskSelections nativeSelectionProjection;
        bool lastLoadedHex = false;
        std::chrono::steady_clock::time_point dirtySince;
        std::vector<DiskChangeHistory::Edit> draftChanges;
        std::string draftChangeError;
    } otherPane_;
    std::vector<DiskChangeHistory::Edit> draftChanges_;
    std::string draftChangeError_;
    std::string pageVersion_;
    bool refreshingViews_ = false, shutdownPrepared_ = false;
    bool lastLoadedHex_ = false;
    std::unique_ptr<PagedSession> pendingSession_;
    PagedSession stableSession_;
    void swapPane();
    void refreshOtherPane();
    void loadPanePosition(const PagedViewState &position,const std::function<void()> &finish = {});
    std::vector<DiskDocument::Match> marks_;
    std::array<std::vector<DiskDocument::Match>,5> markGroups_;
    std::vector<DiskDocument::Match> incrementalMarks_;
    uint64_t incrementalEpoch_ = 0;
    std::unique_ptr<DiskDocument> markSnapshot_;
    std::string markVersion_;
    bool markDraft_ = false;
    int multiSelectFlags_ = 0;
    uint64_t beginSelections_[2] = {UINT64_MAX,UINT64_MAX};
    bool macroExternalSearch_ = false;
    bool macroCommandDispatch_ = false;
    bool externalMacroAccess() const {
        return playing_ && macroExternalSearch_ && !busy_ && !syntaxActive_ &&
            !pendingResult_ && pendingInput_.empty() && !pendingScroll_;
    }
    LineBookmarks bookmarks_;
    std::unique_ptr<DiskDocument> bookmarkSnapshot_;
    std::string bookmarkVersion_;
    bool bookmarkDraft_ = false;
    bool syncBookmarks();
    bool resetBookmarkSnapshot();
    void createBookmarkMenu(wxMenuBar *bar);
    uint64_t rawPosition(intptr_t position) const;
    intptr_t localPosition(uint64_t byte) const;
    void renderSelection();
    void selectionNotification(const SCNotification &n);
    bool selectionKey(wxKeyEvent &event);
    bool convertColumnSelection(int key);
    bool expandedEdit() const { return expanded_ && expanded_->depth > 0; }
    DiskDocument::Match pageCommitRange() const {
        return expandedEdit() ? expanded_->range : DiskDocument::Match{page_.begin,page_.end};
    }
    void committedPage(std::string bytes,uint64_t begin);
    void renderMarks();
    void renderChangeHistory();
    void changeHistoryCommand(Command command);
    void clearMarksRange(uint64_t begin,uint64_t end) {
        std::vector<DiskDocument::Match> next;
        for (const auto &mark : marks_) {
            if (mark.end <= begin || mark.begin >= end) next.push_back(mark);
            else {
                if (mark.begin < begin) next.push_back({mark.begin,begin});
                if (mark.end > end) next.push_back({end,mark.end});
            }
        }
        marks_ = std::move(next);
    }
    void createSelectionMenu(wxMenuBar *bar);
    void createPaneMenu(wxMenuBar *bar);
    void createSyntaxMenu(wxMenuBar *bar);
    void renderSyntax();
    void themeSyntax();
    void clearSyntaxProjection();
    void showFullPrint(std::shared_ptr<StreamArtifacts::PrintSnapshot> source,
        std::shared_ptr<DiskSyntax> syntax,const PrintSyntax &palette,bool preview,const ResourceLimits &limits,bool prompt = true);
    void createTransformMenu(wxMenuBar *bar);
    void runTransform(DiskTransformRequest request);
    void createMacroMenu();
    void macroFileCommand(int command);
    void macroUiCommand(int command) {
        if (hostCommand_) hostCommand_(command); else dispatchCommand(command);
    }
    void appendMacro(MacroStep step);
    void recordNavigation(uint64_t line,uint64_t column);
    void recordSearch(const DiskSearchRequest &request);
    bool macroSearch(const FindRequest &query,DiskSearchRequest &request,std::string &error) const;
    bool preflightMacro(const std::vector<MacroStep> &steps,std::string &error) const;
    void advanceMacro();
    void finishMacro(const std::string &error = {});
    uint64_t currentOffset() const {
        return selectionRange().begin;
    }
    void showSearch(bool replaceMode = false) {
        if (application_ && hostCommand_) { hostCommand_(replaceMode ? CmdReplace : CmdFind); return; }
        DiskSearchDialog dialog(this,searchRequest_);
        if (dialog.ShowModal() != wxID_OK) return;
        const auto request = dialog.request();
        if (request.action == DiskSearchRequest::Action::ReplaceAll &&
            showInterfaceMessage(this,"替换完整文档中的所有匹配？成功后可整次撤销。","全文替换",wxYES_NO|wxNO_DEFAULT|wxICON_QUESTION) != wxID_YES) return;
        search(request);
    }
    bool recording_ = false, playing_ = false;
    size_t macroBytes_ = 0;
    ResourceLimits recordingLimits_;
    void updateTitle() { if (changed_) changed_(); }
    void updateLineNumberWidth() {
        const auto settings = application_ ? application_->settings() : EditorSettings{};
        updateLineNumberMargin([this](unsigned m,uintptr_t w,intptr_t l) { return editor_->send(m,w,l); },
            settings.lineNumbers,settings.lineNumberDynamicWidth,document_ ? document_->lineCount() : 0,
            std::max<uint64_t>(1,pageLocation_.line),hex_);
    }
    void updateMargins() {
        updateLineNumberWidth();
        if (application_) {
            const auto s = application_->settings();
            editor_->send(SCI_SETMARGINWIDTHN,1,s.bookmarkMargin ? 18 : 0);
        }
        std::vector<std::string> labels;
        if (hex_) {
            labels.reserve((page_.bytes.size()+15)/16);
            for (size_t row = 0;row*16 < page_.bytes.size();++row) {
                char label[32]; std::snprintf(label,sizeof(label),"%016llX",static_cast<unsigned long long>(page_.begin+row*16));
                labels.emplace_back(label);
            }
        } else {
            const auto rows = editor_->send(SCI_GETLINECOUNT);
            labels.reserve(static_cast<size_t>(rows));
            for (intptr_t row = 0;row < rows;++row) labels.push_back(std::to_string(pageLocation_.line+row));
        }
        editor_->send(NS_SCI_SETMARGINTEXTS,0,reinterpret_cast<intptr_t>(&labels));
    }
    void notify(const SCNotification &n) {
        if (n.nmhdr.code == SCN_UPDATEUI && application_ && !busy_ && !loadingPage_ && !hex_ && pageReady_) {
            updateLineNumberWidth();
            application_->refreshDecorations([this](unsigned m,uintptr_t w,intptr_t l) { return editor_->send(m,w,l); });
        }
        if (n.nmhdr.code == SCN_DOUBLECLICK && n.modifiers == SCMOD_CTRL && application_ && !hex_ &&
                !busy_ && !loadingPage_ && pageReady_) {
            const auto click = n.position < 0 ? selectionCaret() : rawPosition(n.position);
            const auto clickByte = n.position < 0 || pageDirty() ? uint64_t(0) :
                static_cast<uint64_t>(std::max<intptr_t>(0,n.position-localPosition(click)));
            const auto settings = application_->settings();
            auto selected = std::make_shared<DelimiterSelection>();
            applyPage([this,click,clickByte,settings,selected] {
                const auto previous = globalSelections();
                start([this,click,clickByte,settings,selected] {
                    diskDelimiterSelection(*document_,click,settings.leftDelimiter,settings.rightDelimiter,
                        settings.delimiterEntireDocument,*selected,progress_,error_,clickByte);
                },[this,selected,previous] {
                    if (error_.empty() && !progress_.cancel && selected->found) {
                        auto next = previous;
                        auto &main = next.ranges[next.main];
                        main.anchor = selected->anchor; main.caret = selected->caret;
                        main.anchorSpace = main.caretSpace = 0;
                        main.anchorByte = selected->anchorByte; main.caretByte = selected->caretByte;
                        publishSelections(std::move(next),false);
                    }
                });
            });
            return;
        }
        if (n.nmhdr.code == SCN_DOUBLECLICK && !n.modifiers && application_ && !hex_ &&
            application_->settings().urlStyle && editor_->send(SCI_INDICATORVALUEAT,UrlIndicator,n.position)) {
            const auto a = editor_->send(SCI_INDICATORSTART,UrlIndicator,n.position),b = editor_->send(SCI_INDICATOREND,UrlIndicator,n.position);
            std::string text(size_t(b-a)+1,0),error; Sci_TextRangeFull range{{a,b},text.data()};
            editor_->send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range)); text.resize(size_t(b-a));
            editor_->send(SCI_SETSEL,n.position,n.position);
            if (!application_->openWebAddress(text,{},error)) SetStatusText(DiskEditorUI::wide(error));
        }
        if (n.nmhdr.code == SCN_CHARADDED && !hex_ && !busy_ && !playing_ && !recording_ && !loadingPage_ && application_) {
            std::string error;
            maintainAutomaticIndent([&](unsigned m,uintptr_t w,intptr_t l) { return editor_->send(m,w,l); },n.ch,
                syntaxThemeLanguage(syntaxConfiguration_.properties,syntaxConfiguration_.lexer),application_->settings(),error);
            insertAutomaticInput([&](unsigned m,uintptr_t w,intptr_t l) { return editor_->send(m,w,l); },
                n.ch,symbolLanguage(),application_->settings().completion,limits_,automaticInputs_[editor_],error);
            if (!error.empty()) SetStatusText(DiskEditorUI::wide(error));
        }
        selectionNotification(n);
        if (n.nmhdr.code == SCN_CALLTIPCLICK && n.position) cycleCallTip(n.position == 1 ? -1 : 1);
        if (n.nmhdr.code == SCN_MARGINCLICK && n.margin == 1 && !busy() && !hex_) {
            editor_->send(SCI_GOTOPOS,n.position); bookmarkCommand(CmdToggleBookmark); return;
        }
        if (n.nmhdr.code == SCN_MARGINCLICK && n.margin == 3 && !busy() && !hex_) {
            editor_->send(SCI_GOTOPOS,n.position); toggleSyntaxFold(); return;
        }
        if (n.nmhdr.code == SCN_MODIFIED && !busy_ && (n.modificationType&(SC_MOD_INSERTTEXT|SC_MOD_DELETETEXT))) {
            automaticInputs_[editor_].modified(n.position,n.length,n.modificationType);
            dirtySince_ = std::chrono::steady_clock::now();
            if (!loadingPage_) {
                if (!hex_ && n.text && n.length > 0 && draftChangeError_.empty()) {
                    std::string prefix(static_cast<size_t>(std::max<Sci_Position>(0,n.position))+1,0),rawPrefix,rawEdit;
                    Sci_TextRangeFull range{{0,n.position},prefix.data()};
                    editor_->send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range));
                    prefix.resize(static_cast<size_t>(n.position));
                    if (encodeDiskFragment(prefix,document_->encoding(),rawPrefix,draftChangeError_) &&
                        encodeDiskFragment(std::string(n.text,static_cast<size_t>(n.length)),document_->encoding(),rawEdit,draftChangeError_)) {
                        const auto begin = pageCommitRange().begin+rawPrefix.size();
                        DiskDocument::Progress progress;
                        uint64_t textOrigin = 0;
                        if (!document_->utf8Position(pageCommitRange().begin,textOrigin,progress,draftChangeError_)) return;
                        draftChanges_.push_back({begin,(n.modificationType&SC_MOD_DELETETEXT) ? rawEdit.size() : 0,
                            (n.modificationType&SC_MOD_INSERTTEXT) ? rawEdit.size() : 0,
                            textOrigin+static_cast<uint64_t>(n.position),
                            (n.modificationType&SC_MOD_DELETETEXT) ? static_cast<uint64_t>(n.length) : 0,
                            (n.modificationType&SC_MOD_INSERTTEXT) ? static_cast<uint64_t>(n.length) : 0});
                    }
                }
                ++navigationRevision_;
                syntaxAttempt_.clear();
                updateTitle();
                displayPreference_ = {}; otherPane_.displayPreference = {};
                if (syntax_) {
                    hiddenSyntax_.clear(); otherPane_.hiddenSyntax.clear();
                    clearSyntaxProjection();
                    if (otherPane_.ready) { swapPane(); clearSyntaxProjection(); swapPane(); }
                }
            }
        }
        if (n.nmhdr.code != SCN_MACRORECORD || !recording_ || playing_ || loadingPage_ || renderingSelection_ || busy_) return;
        if (!hex_ && (n.message == SCI_GOTOPOS || n.message == SCI_GOTOLINE)) {
            const auto length = editor_->send(SCI_GETLENGTH);
            const auto linePosition = n.message == SCI_GOTOLINE ? editor_->send(SCI_POSITIONFROMLINE,n.wParam) : 0;
            const auto position = n.message == SCI_GOTOPOS ?
                std::min<uint64_t>(n.wParam,length) :
                static_cast<uint64_t>(linePosition < 0 ? length : linePosition);
            const auto row = editor_->send(SCI_LINEFROMPOSITION,position);
            const auto start = editor_->send(SCI_POSITIONFROMLINE,row);
            std::string prefix(static_cast<size_t>(position-start)+1,0);
            Sci_TextRangeFull range{{start,static_cast<intptr_t>(position)},prefix.data()};
            editor_->send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range));
            uint64_t column = row ? 1 : pageLocation_.column;
            for (size_t i = 0;i+1 < prefix.size();++i)
                if ((static_cast<unsigned char>(prefix[i])&0xc0) != 0x80) ++column;
            recordNavigation(pageLocation_.line+row,column); return;
        }
        MacroStep step; std::string error;
        if (App::captureMacroStep(n,step,error,recordingLimits_)) appendMacro(std::move(step));
        else if (!error.empty()) { stopMacro(); SetStatusText(DiskEditorUI::wide(error)); }
    }
    bool edgePage(EditorBridge *view,bool down) {
        if (view != editor_ || refreshingViews_) return false;
        if (busy_ || !document_ || std::chrono::steady_clock::now()-lastEdge_ < std::chrono::milliseconds(150)) return false;
        const auto first = view->send(SCI_GETFIRSTVISIBLELINE);
        const auto lastLine = std::max<intptr_t>(0,view->send(SCI_GETLINECOUNT)-1);
        const auto last = view->send(SCI_VISIBLEFROMDOCLINE,lastLine)+view->send(SCI_WRAPCOUNT,lastLine);
        if ((down && (page_.end >= document_->size() || first+view->send(SCI_LINESONSCREEN) < last)) ||
            (!down && (page_.begin == 0 || first != 0))) return false;
        lastEdge_ = std::chrono::steady_clock::now();
        if (collapsedSyntax_.empty()) {
            const bool bytes = hex_ || (!view->send(SCI_GETWRAPMODE) && document_->lineCount() <= 1);
            const auto top = bytes ? viewportRow() : static_cast<uint64_t>(visibleViewportLine(view));
            const auto rows = std::max<intptr_t>(1,view->send(SCI_LINESONSCREEN)/2);
            const uint64_t step = hex_ ? rows*16 : bytes ? pageSize()/2 : rows;
            scrollTo(down ? top+step : top > step ? top-step : 0);
            return true;
        }
        auto target = down ? page_.end : page_.begin > pageSize() ? page_.begin-pageSize() : 0;
        if (syntaxCurrent() && !collapsedSyntax_.empty()) {
            DiskDocument::Progress progress; std::string error; uint64_t position = 0;
            if (syntax_->source()->utf8Position(target,position,progress,error)) {
                for (const auto &collapsed : collapsedSyntax_) if (position >= collapsed.second.begin && position < collapsed.second.end) {
                    uint64_t destination = collapsed.second.end;
                    if (!down) {
                        uint64_t end = 0; int level = 0;
                        if (!syntax_->line(collapsed.first,destination,end,level,error)) break;
                    }
                    if (!syntax_->source()->sourcePosition(destination,target,progress,error)) break;
                    position = destination;
                }
            }
        }
        navigate(target); return true;
    }
    void startMacro() {
        if (busy_ || playing_ || !document_) return;
        if (hostCommand_ && application_) { application_->onCommand(CmdMacroStart); return; }
        macro_.clear(); macroBytes_ = 0; recordingLimits_ = limits_; recording_ = true; views_->send(SCI_STARTRECORD);
        SetStatusText("录制编辑、全文查找和跨页行列定位。");
    }
    void stopMacro() {
        if (sharedMacroRecording_ && application_ && application_->macroRecording()) {
            application_->onCommand(CmdMacroStop); return;
        }
        recording_ = false; views_->send(SCI_STOPRECORD);
    }
    void printPage() {
        if (busy_ || !document_) return;
        const auto size = static_cast<size_t>(editor_->send(SCI_GETLENGTH)); std::string text(size+1,0);
        editor_->send(SCI_GETTEXT,text.size(),reinterpret_cast<intptr_t>(text.data())); text.resize(size);
        wxPrintDialogData dialog(pageSetup_.GetPrintData()); wxPrinter printer(&dialog);
        PrintSyntax palette;
        if (syntaxCurrent()) {
            palette = PrintSyntax::capturePalette([this](unsigned m,uintptr_t w,intptr_t l) { return editor_->send(m,w,l); });
            std::string error; uint64_t begin = 0; DiskDocument::Progress progress;
            if (syntax_->source()->utf8Position(page_.begin,begin,progress,error)) syntax_->styles(begin,text.size(),palette.styles,error);
        }
        PrintContext context; context.file = path().empty() ? bufferName() : path();
        context.sourceLineOffset = hex_ ? page_.begin/16 : pageLocation_.line-1;
        context.sourceContinuation = !hex_ && pageLocation_.column != 1;
        TextPrintout print(this,DiskEditorUI::wide(bufferName()+" · 字节 "+std::to_string(page_.begin)+"–"+std::to_string(page_.end)),
            text,"Courier",12,pageSetup_,&palette,printColours_,limits_,printSettings_,context);
        if (!printer.Print(this,&print,true) && wxPrinter::GetLastError() == wxPRINTER_ERROR)
            showNativePrintError(this,application_ ? application_->settings() : EditorSettings{});
    }
    void printFull(bool preview,bool prompt = true) {
        if (busy_ || !document_) return;
        const auto limits = limits_;
        prepareStyledPrintSnapshot([this,preview,limits,prompt](std::shared_ptr<StreamArtifacts::PrintSnapshot> source,
            std::shared_ptr<DiskSyntax> syntax,const std::string &error) {
            if (!source) { showError(error); return; }
            themeSyntax();
            const auto palette = PrintSyntax::capturePalette([this](unsigned m,uintptr_t w,intptr_t l) { return editor_->send(m,w,l); });
            showFullPrint(source,syntax,palette,preview,limits,prompt);
        });
    }
    DiskByteRequest byteRequest_;
    std::string byteVersion_;
    void showByteSearch() {
        if (busy_ || !document_) return;
        DiskByteDialog dialog(this,byteRequest_);
        if (dialog.ShowModal() == wxID_OK) searchBytes(dialog.request());
    }
    size_t pageSize() const { return hex_ ? 4096 : DiskDocument::PageBytes; }
    bool pageDirty() const { return pageReady_ && editor_->send(SCI_GETMODIFY) != 0; }
    void showError(const std::string &message) {
        if (playing_) { macroError_ = message; return; }
        showNativeMessage(this,{"分页编辑",message,application_ && nativeInterfaceRightToLeft(application_->settings())},
            wxOK|wxICON_ERROR);
    }
    void enable(bool enabled) {
        enabled = enabled && !shutdownPrepared_;
        for (auto *control : controls_) control->Enable(enabled && !playing_);
        const bool forbidden = application_ && application_->savingForbidden();
        views_->primary()->send(SCI_SETREADONLY,!enabled || readOnly_ || fileReadOnly_ || forbidden || following_ || editor_ != views_->primary());
        views_->secondary()->send(SCI_SETREADONLY,!enabled || readOnly_ || fileReadOnly_ || forbidden || following_ || editor_ != views_->secondary());
        cancel_->Enable(!enabled || playing_ || syntaxActive_ || completionPending());
    }
    bool finishOnError_ = false,gotoOffsetMode_ = false;
    void start(const std::function<void()> &work,const std::function<void()> &finish,bool finishOnError = false) {
        if (busy_) return;
        finishOnError_ = finishOnError;
        stableSession_ = sessionState();
        busy_ = true; done_ = false; error_.clear(); progress_.cancel = false; progress_.bytes = 0; finish_ = finish; enable(false);
        worker_ = std::thread([this,work] {
            try { work(); }
            catch (const std::exception &e) { error_ = std::string("后台处理失败：")+e.what(); }
            catch (...) { error_ = "后台处理失败。"; }
            done_ = true;
        });
    }
    void loadPage(uint64_t position,const std::function<void()> &finish = {},const std::function<void()> &failure = {}) {
        if (!document_ || busy_) return;
        if (!hex_ && editor_->send(SCI_GETWRAPMODE) && !layoutCurrent(editor_)) {
            ensureLayout([this,position,finish,failure] { loadPage(position,finish,failure); }); return;
        }
        const auto pos = std::min(position,document_->size());
        const bool hex = hex_;
        const bool projected = !hex && editor_->send(SCI_GETWRAPMODE) && layoutCurrent(editor_);
        start([this,pos,hex,projected] {
            if (!syncBookmarks()) return;
            if (hex) {
                page_ = {}; page_.begin = pos;
                document_->read(pos,static_cast<size_t>(std::min<uint64_t>(4096,document_->size()-pos)),page_.bytes,error_);
                page_.end = pos+page_.bytes.size(); page_.text = DiskEditorUI::hexText(page_.bytes);
            } else {
                uint64_t textOrigin = 0;
                layoutProjection_.clear();
                const bool loaded = projected ? layout_->page(*document_,pos,page_,layoutProjection_,progress_,error_) :
                    document_->textPage(pos,page_,error_);
                if (loaded &&
                    document_->location(page_.begin,pageLocation_,progress_,error_))
                    document_->utf8Position(page_.begin,textOrigin,progress_,error_);
            }
        },[this,finish,failure] {
            if (!error_.empty()) { editor_->send(SCI_SETREADONLY,1); if (failure) failure(); return; }
            pageVersion_ = document_->version();
            pageReady_ = true;
            loadingPage_ = true;
            editor_->send(SCI_SETREADONLY,0);
            selectionValid_ = false; expanded_.reset();
            editor_->send(NS_SCI_SETLAYOUTPROJECTION);
            editor_->send(SCI_CLEARALL); editor_->send(SCI_ADDTEXT,page_.text.size(),reinterpret_cast<intptr_t>(page_.text.data()));
            editor_->send(SCI_EMPTYUNDOBUFFER); editor_->send(SCI_SETSAVEPOINT);
            draftChanges_.clear(); draftChangeError_.clear();
            editor_->send(SCI_GOTOPOS,0);
            loadingPage_ = false;
            if (!multiSelections_.empty()) {
                if (multiVersion_ != document_->version()) multiSelections_ = {};
                else { selectionValid_ = true; renderSelection(); }
            }
            if (hex_ || lastLoadedHex_) editor_->send(SCI_SETWRAPMODE,hex_ ? SC_WRAP_NONE : SC_WRAP_CHAR);
            lastLoadedHex_ = hex_;
            renderSyntax();
            if (!layoutProjection_.empty())
                editor_->send(NS_SCI_SETLAYOUTPROJECTION,0,reinterpret_cast<intptr_t>(&layoutProjection_));
            // Fold visibility and wrapped rows must be final before sizing the
            // dynamic margin, otherwise each reload invalidates its own layout.
            updateMargins();
            renderMarks();
            renderChangeHistory();
            updateTitle();
            SetStatusText(DiskEditorUI::wide("字节 "+std::to_string(page_.begin)+"–"+std::to_string(page_.end)+
                " / "+std::to_string(document_->size())+" · "+document_->encoding()+
                (hex_ ? "" : " · 行 "+std::to_string(pageLocation_.line)+" / "+std::to_string(document_->lineCount())+" · 页起始列 "+std::to_string(pageLocation_.column))+
                (document_->detection().uncertain ? " · 编码检测不确定，可按编码重读" : "")+
                (document_->modified() ? " · 修改已存入恢复交换区" : "")+" "+regexMessage_));
            regexMessage_.clear();
            enable(true);
            updateVirtualViewport();
            if (initialLine_) { const auto l = initialLine_,c = initialColumn_; initialLine_ = 0; gotoLine(l,c,finish); }
            else if (finish) finish();
        });
        pageReady_ = false;
    }
    void nativeHistory(bool redo) {
        auto *view = views_->activeView();
        if (view->send(redo ? SCI_CANREDO : SCI_CANUNDO)) {
            // Bypass the router after choosing the native draft history.
            view->SendMsg(redo ? SCI_REDO : SCI_UNDO);
            if (!redo && expanded_ && expanded_->depth <= 0) setSelection(expanded_->anchor,expanded_->caret);
        } else history(redo);
    }
    void history(bool redo) {
        if (busy_ || !document_) return;
        applyPage([this,redo] {
            start([this,redo] { if (redo) document_->redo(error_); else document_->undo(error_); },
                  [this] { if (error_.empty()) loadPage(page_.begin); });
        });
    }
    std::string chooseFilePath(const std::string &title,bool save,const std::string &name = {},
        const std::string &filter = "所有文件|*") {
        const auto settings = application_ ? application_->settings() : EditorSettings{};
        notepadsharp::wxui::SaveDialogSettings saveSettings;
        if (application_) saveSettings = [this](const EditorSettings &updated) { return application_->setSettings(updated); };
        const auto result = notepadsharp::wxui::chooseWorkflowFile(this,{title,{},name,filter,save},
            settings,path(),saveSettings,[this](const std::string &error) { showError(error); },fileDialogHandler_);
        return result.accepted && !result.paths.empty() ? result.paths.front() : std::string();
    }
    void saveTo(bool copy,const std::function<void(bool)> &finish = {}) {
        if (application_ && application_->savingForbidden()) {
            const auto message = nativeMessage(application_->settings(),"FullReadOnlySavingForbidden","保存失败","此实例启动时禁止保存。");
            SetStatusText(DiskEditorUI::wide(message.body)); if (finish) finish(false); return;
        }
        if (following_) { SetStatusText("请先停止日志跟随再保存。"); if (finish) finish(false); return; }
        if (busy() || !document_) { if (finish) finish(false); return; }
        std::string target = document_->path();
        if (copy || document_->sourceMissing() || target.empty()) {
            target = chooseFilePath(nativeCommandString(application_ ? application_->settings() : EditorSettings{},
                CmdSaveAs,"另存为新文件（已存在的目标会被拒绝）"),true,
                bufferName());
            if (target.empty()) { if (finish) finish(false); return; }
        }
        bool readOnly = false; std::string attributeError;
        if (!fileReadOnly(target,readOnly,attributeError) || readOnly) {
            const auto message = readOnly ? nativeMessage(application_ ? application_->settings() : EditorSettings{},
                "ReadOnlyFileCannotBeSaved","只读文件无法保存",
                "文件具有系统只读属性，请先取消该属性或另存为新文件。",0,&target).body : attributeError;
            SetStatusText(DiskEditorUI::wide(message));
            if (finish) finish(false); return;
        }
        const bool nameChanged = target != document_->path();
        applyPage([this,target,finish,nameChanged] {
            const bool backup = backup_->GetValue();
            const auto settings = application_ ? application_->settings() : EditorSettings{};
            start([this,target,backup,settings] {
                      if (application_ && !document_->path().empty() &&
                          document_->size() <= ResourceLimits::mib(application_->settings().historyMiB) &&
                          !application_->captureDiskVersion(*document_,progress_,error_)) return;
                      std::string backupPath;
                      if (backup && !backupFilePath(target,settings,backupPath,error_)) return;
                      document_->save(target,progress_,error_,backup && settings.backupMode != 0,backupPath);
                  },
                  [this,finish,nameChanged] {
                      if (!error_.empty()) { if (finish) finish(false); return; }
                      input_ = document_->path();
                      bufferName_.clear(); tabRenamed_ = false;
                      observeExternalSource();
                      refreshFileReadOnly();
                      updateTitle();
                      const auto loaded = [this,finish] {
                          loadPage(page_.begin,[finish] { if (finish) finish(true); },
                              [finish] { if (finish) finish(false); });
                      };
                      const auto config = preferredSyntax(nameChanged);
                      if (application_ && !hex_ && (config.lexer != syntaxConfiguration_.lexer ||
                          config.properties != syntaxConfiguration_.properties || config.keywords != syntaxConfiguration_.keywords ||
                          config.tabWidth != syntaxConfiguration_.tabWidth))
                          rebuildSyntax(config,[loaded](bool) { loaded(); });
                      else loaded();
                  });
        },[finish] { if (finish) finish(false); });
    }
};
#include "DiskEditorDisplay.h"
#include "DiskEditorSelection.h"
#include "DiskEditorNative.h"
#include "DiskEditorBytes.h"
#include "DiskEditorViews.h"
#include "DiskEditorViewport.h"
#include "DiskEditorFollow.h"
#include "DiskEditorTransforms.h"
#include "DiskEditorBookmarks.h"
#include "DiskEditorMacros.h"
#include "DiskEditorSyntax.h"
#include "DiskEditorChangeHistory.h"
#include "DiskEditorCommands.h"
#include "DiskEditorSearchPreferences.h"
#include "DiskEditorExternal.h"
