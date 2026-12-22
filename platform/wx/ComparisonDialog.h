#pragma once
#include "Comparison.h"
#include "DirectorySync.h"
#include "DiskComparisonFrame.h"
#include "EditorBridge.h"
#include "NativeMessageDialog.h"
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <wx/choice.h>
#include <filesystem>
#include <functional>

class ComparisonDialog final : public LanguageDialog {
    CompareFile left_,right_;
    std::string leftText_,rightText_;
    std::vector<DiffHunk> hunks_;
    EditorBridge *leftEditor_,*rightEditor_;
    wxListBox *list_;
    wxStaticText *status_;
    std::function<bool(const std::string &,const std::string &,std::string &)> apply_;
    ResourceLimits limits_;
    std::string comparisonError_;
    void updateText() {
        if (!comparisonError_.empty()) {
            status_->SetLabel(Translate(wxString::FromUTF8(comparisonError_))); return;
        }
        const auto selection = list_->GetSelection();
        for (size_t i=0;i<hunks_.size();++i) {
            const auto &h = hunks_[i];
            list_->SetString(i,FormatText("左 $LEFT$ 行 ↔ 右 $RIGHT$ 行 · $LEFT_BYTES$ / $RIGHT_BYTES$ 字节",
                {{"$LEFT$",std::to_string(h.leftLine+1)},{"$RIGHT$",std::to_string(h.rightLine+1)},
                 {"$LEFT_BYTES$",std::to_string(h.leftEnd-h.leftStart)},
                 {"$RIGHT_BYTES$",std::to_string(h.rightEnd-h.rightStart)}}));
        }
        list_->SetSelection(selection);
        auto text = FormatText("$COUNT$ 个差异块",{{"$COUNT$",std::to_string(hunks_.size())}});
        if (leftText_ != left_.text || rightText_ != right_.text) text += Translate(" · 有未保存的合并");
        status_->SetLabel(text);
    }
    void alert(const std::string &s) { showInterfaceMessage(this,wxString::FromUTF8(s),"文件比较",wxOK|wxICON_ERROR); }
    static void fill(EditorBridge *editor,const std::string &text) {
        editor->send(SCI_SETREADONLY,0,0); editor->send(SCI_CLEARALL,0,0);
        editor->send(SCI_ADDTEXT,text.size(),reinterpret_cast<intptr_t>(text.data()));
        editor->send(SCI_SETREADONLY,1,0); editor->send(SCI_EMPTYUNDOBUFFER,0,0);
        editor->send(SCI_MARKERDELETEALL,3,0); editor->send(SCI_MARKERDEFINE,3,SC_MARK_BACKGROUND);
        editor->send(SCI_MARKERSETBACK,3,0xB8E8FF);
    }
    void refresh() {
        fill(leftEditor_,leftText_); fill(rightEditor_,rightText_); list_->Clear();
        if (!compareText(leftText_,rightText_,hunks_,comparisonError_,limits_)) { updateText(); return; }
        for (const auto &h : hunks_) {
            list_->Append(wxEmptyString);
            auto mark = [](EditorBridge *e,size_t begin,size_t end) {
                auto first = e->send(SCI_LINEFROMPOSITION,begin,0), last = e->send(SCI_LINEFROMPOSITION,end > begin ? end-1 : end,0);
                for (auto line = first; line <= last; ++line) e->send(SCI_MARKERADD,line,3);
            };
            mark(leftEditor_,h.leftStart,h.leftEnd); mark(rightEditor_,h.rightStart,h.rightEnd);
        }
        updateText();
        if (!hunks_.empty()) { list_->SetSelection(0); select(0); }
    }
    void select(int i) {
        if (i < 0 || i >= static_cast<int>(hunks_.size())) return;
        const auto &h = hunks_[i];
        leftEditor_->send(SCI_SETSEL,h.leftStart,h.leftEnd); rightEditor_->send(SCI_SETSEL,h.rightStart,h.rightEnd);
        leftEditor_->send(SCI_SCROLLCARET,0,0); rightEditor_->send(SCI_SCROLLCARET,0,0);
    }
public:
    void ApplyInterfaceText(const EditorSettings &settings) override {
        LanguageDialog::ApplyInterfaceText(settings);
        if (list_->GetCount() == hunks_.size()) updateText();
    }
    ComparisonDialog(wxWindow *parent,CompareFile left,CompareFile right,
        std::function<bool(const std::string &,const std::string &,std::string &)> apply = {},const ResourceLimits &limits = {})
        : LanguageDialog(parent,wxID_ANY,"文件比较与合并",wxDefaultPosition,wxSize(1100,750),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER),
          left_(std::move(left)),right_(std::move(right)),leftText_(left_.text),rightText_(right_.text),apply_(std::move(apply)),limits_(limits) {
        auto *root = new wxBoxSizer(wxVERTICAL),*body = new wxBoxSizer(wxHORIZONTAL);
        // Merge commands refer to visual left/right, independent of interface direction.
        auto *documents = new LanguagePanel(this);
        documents->SetName("comparison_documents");
        documents->SetLayoutDirection(wxLayout_LeftToRight);
        for (int side = 0; side < 2; ++side) {
            auto *column = new wxBoxSizer(wxVERTICAL);
            column->Add(new wxStaticText(documents,wxID_ANY,wxString::FromUTF8(side ? right_.path : left_.path)),0,wxEXPAND|wxALL,FromDIP(6));
            auto *editor = new EditorBridge(documents,[](const SCNotification &) {});
            editor->send(SCI_SETCODEPAGE,SC_CP_UTF8,0); editor->send(SCI_SETMARGINTYPEN,0,SC_MARGIN_NUMBER); editor->send(SCI_SETMARGINWIDTHN,0,52);
            (side ? rightEditor_ : leftEditor_) = editor; column->Add(editor,1,wxEXPAND); body->Add(column,1,wxEXPAND|wxALL,FromDIP(6));
        }
        documents->SetSizer(body); root->Add(documents,1,wxEXPAND);
        list_ = new wxListBox(this,wxID_ANY,wxDefaultPosition,FromDIP(wxSize(-1,125))); root->Add(list_,0,wxEXPAND|wxALL,FromDIP(6));
        status_ = new wxStaticText(this,wxID_ANY,{}); root->Add(status_,0,wxALL,FromDIP(6));
        list_->SetName("comparison_hunks"); status_->SetName("comparison_status");
        auto *buttons = new wxBoxSizer(wxHORIZONTAL);
        for (const auto &name : {"上一个","下一个","选定块 左 → 右","选定块 右 → 左","保存左侧","保存右侧"}) {
            auto *b = new wxButton(this,wxID_ANY,wxString::FromUTF8(name)); buttons->Add(b,0,wxRIGHT,FromDIP(6));
            b->Bind(wxEVT_BUTTON,[this,name](wxCommandEvent &) { action(name); });
        }
        root->Add(buttons,0,wxALL,FromDIP(6)); root->Add(CreateButtonSizer(wxCLOSE),0,wxEXPAND|wxALL,FromDIP(6)); SetSizer(root);
        list_->Bind(wxEVT_LISTBOX,[this](wxCommandEvent &e) { select(e.GetSelection()); });
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { EndModal(wxID_CLOSE); },wxID_CLOSE);
        refresh(); CentreOnParent();
    }
    void action(const std::string &name) {
        const int i = list_->GetSelection();
        if (name == "保存左侧" || name == "保存右侧") {
            const bool left = name == "保存左侧"; std::string error;
            const bool ok = left && apply_ ? apply_(left_.text,leftText_,error) :
                saveCompareFile(left ? left_ : right_,left ? leftText_ : rightText_,error,limits_);
            if (!ok) alert(error);
            else { if (left && apply_) left_.text = leftText_; refresh(); }
            return;
        }
        if (hunks_.empty()) return;
        if (name == "上一个" || name == "下一个") {
            const auto next = (std::max(i,0)+static_cast<int>(hunks_.size())+(name == "下一个" ? 1 : -1))%static_cast<int>(hunks_.size());
            list_->SetSelection(next); select(next); return;
        }
        if (i < 0) return;
        const auto h = hunks_[i];
        const bool leftToRight = name == "选定块 左 → 右";
        const auto size = leftToRight ? rightText_.size()-(h.rightEnd-h.rightStart)+(h.leftEnd-h.leftStart) :
            leftText_.size()-(h.leftEnd-h.leftStart)+(h.rightEnd-h.rightStart);
        if (size > ResourceLimits::mib(limits_.toolInputMiB)) { alert("合并内容超过输入资源限额。"); return; }
        if (name == "选定块 左 → 右") rightText_.replace(h.rightStart,h.rightEnd-h.rightStart,leftText_.substr(h.leftStart,h.leftEnd-h.leftStart));
        else if (name == "选定块 右 → 左") leftText_.replace(h.leftStart,h.leftEnd-h.leftStart,rightText_.substr(h.rightStart,h.rightEnd-h.rightStart));
        refresh();
    }
    const std::vector<DiffHunk> &hunks() const { return hunks_; }
    const std::string &leftText() const { return leftText_; }
    const std::string &rightText() const { return rightText_; }
};

class DirectoryComparisonFrame final : public LanguageFrame {
    ResourceLimits limits_;
    std::string left_,right_;
    std::unique_ptr<DirectoryComparison> task_;
    std::unique_ptr<DirectorySyncJob> sync_;
    DirectorySyncPlan syncPlan_;
    std::string stateDirectory_,rollbackPath_;
    bool preparing_ = false,preview_ = false,comparisonComplete_ = false;
    wxButton *apply_ = nullptr,*cancel_ = nullptr,*rollback_ = nullptr;
    wxChoice *syncMode_ = nullptr;
    std::vector<DirectoryDifference> entries_;
    wxListCtrl *list_;
    wxStaticText *status_;
    wxCheckBox *different_;
    wxTimer timer_;
    std::string statusSource_ = "正在后台扫描…";
    std::map<std::string,std::string> statusValues_;
    void setStatus(const std::string &source,const std::map<std::string,std::string> &values = {}) {
        statusSource_ = source; statusValues_ = values;
        status_->SetLabel(FormatText(source,values));
    }
    void render() {
        list_->DeleteAllItems();
        if (preview_) {
            for (size_t i = 0;i < syncPlan_.files.size();++i) {
                const auto &item = syncPlan_.files[i];
                const auto row = list_->InsertItem(list_->GetItemCount(),wxString::FromUTF8(item.relative));
                list_->SetItem(row,1,wxString::FromUTF8(directorySyncDescription(item)));
                list_->SetItemData(row,i);
            }
            return;
        }
        for (size_t i = 0; i < entries_.size(); ++i) {
            const auto &item = entries_[i];
            if (different_->GetValue() && (item.status == "相同" || item.status == "目录")) continue;
            const auto row = list_->InsertItem(list_->GetItemCount(),wxString::FromUTF8(item.relative));
            list_->SetItem(row,1,Translate(wxString::FromUTF8(item.status))); list_->SetItemData(row,i);
        }
    }
public:
    void ApplyInterfaceText(const EditorSettings &settings) override {
        LanguageFrame::ApplyInterfaceText(settings);
        setStatus(statusSource_,statusValues_);
        if (!preview_) for (long row=0;row<list_->GetItemCount();++row) {
            const auto i = static_cast<size_t>(list_->GetItemData(row));
            if (i < entries_.size()) list_->SetItem(row,1,Translate(wxString::FromUTF8(entries_[i].status)));
        }
    }
    DirectoryComparisonFrame(wxWindow *parent,std::string left,std::string right,const ResourceLimits &limits = {},std::string stateDirectory = {})
        : LanguageFrame(parent,wxID_ANY,"目录比较",wxDefaultPosition,wxSize(1000,680)),limits_(limits),left_(std::move(left)),right_(std::move(right)),task_(std::make_unique<DirectoryComparison>(left_,right_)),
          stateDirectory_(std::move(stateDirectory)),timer_(this) {
        auto *root = new wxBoxSizer(wxVERTICAL);
        root->Add(new wxStaticText(this,wxID_ANY,wxString::FromUTF8("左："+left_+"\n右："+right_+"\n双击文件打开比较与合并；按相对路径比较，不跟随符号链接。")),0,wxALL,FromDIP(8));
        different_ = new wxCheckBox(this,wxID_ANY,"只显示差异"); different_->SetValue(true); root->Add(different_,0,wxALL,FromDIP(8));
        list_ = new wxListCtrl(this,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxLC_REPORT);
        list_->AppendColumn("相对路径",wxLIST_FORMAT_LEFT,FromDIP(590)); list_->AppendColumn("状态",wxLIST_FORMAT_LEFT,FromDIP(220)); root->Add(list_,1,wxEXPAND|wxALL,FromDIP(8));
        status_ = new wxStaticText(this,wxID_ANY,"正在后台扫描…"); root->Add(status_,0,wxALL,FromDIP(8));
        auto *modes = new wxBoxSizer(wxHORIZONTAL);
        modes->Add(new wxStaticText(this,wxID_ANY,"同步模式"),0,wxALL|wxALIGN_CENTER_VERTICAL,FromDIP(4));
        syncMode_ = new wxChoice(this,wxID_ANY);
        for (const auto *label : {"复制（保留目标独有文件）","镜像（删除目标多余内容）","双向（按上次同步状态判断）"}) syncMode_->Append(label);
        syncMode_->SetSelection(0); modes->Add(syncMode_,0,wxALL,FromDIP(4));
        for (const auto *name : {"冲突保留左侧","冲突保留右侧","跳过选中项"}) {
            auto *button = new wxButton(this,wxID_ANY,name); modes->Add(button,0,wxALL,FromDIP(4));
            const std::string command = name;
            button->Bind(wxEVT_BUTTON,[this,command](wxCommandEvent &) {
                if (!preview_ || sync_) return;
                const auto choice = command == "冲突保留左侧" ? DirectorySyncChoice::Left :
                    command == "冲突保留右侧" ? DirectorySyncChoice::Right : DirectorySyncChoice::Skip;
                std::vector<size_t> indices;
                for (long row = list_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED);row >= 0;
                    row = list_->GetNextItem(row,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED)) indices.push_back(list_->GetItemData(row));
                for (const auto index : indices) resolveSync(index,choice);
            });
        }
        root->Add(modes,0,wxALL,FromDIP(4));
        auto *actions = new wxBoxSizer(wxHORIZONTAL);
        for (const auto &name : {"同步预览 左 → 右","同步预览 右 → 左","应用同步预览","回滚上次同步","重新比较","取消"}) {
            auto *button = new wxButton(this,wxID_ANY,wxString::FromUTF8(name)); actions->Add(button,0,wxALL,FromDIP(4));
            const std::string command = name;
            if (command == "应用同步预览") { apply_ = button; apply_->Disable(); }
            if (command == "取消") cancel_ = button;
            if (command == "回滚上次同步") rollback_ = button;
            button->Bind(wxEVT_BUTTON,[this,command](wxCommandEvent &) {
                if (command == "同步预览 左 → 右" || command == "同步预览 右 → 左") prepareSync(command == "同步预览 左 → 右");
                else if (command == "应用同步预览") {
                    if (showInterfaceMessage(this,"应用选中的预览项？未选择时应用全部。镜像可能删除文件或目录树；原目录会保留供整次回滚。","目录同步",wxYES_NO|wxNO_DEFAULT|wxICON_QUESTION) == wxID_YES) applySync();
                } else if (command == "回滚上次同步") {
                    if (sync_) return;
                    if (rollbackPath_.empty()) {
                        wxFileDialog dialog(this,"选择同步事务的 transaction.xml",{},{},"同步回滚日志|*.xml",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
                        if (dialog.ShowModal() != wxID_OK) return;
                        rollbackPath_ = dialog.GetPath().ToStdString(wxConvUTF8);
                    }
                    if (showInterfaceMessage(this,"恢复此次同步前的两侧目录？如果同步后有新修改，回滚将拒绝执行。","整次回滚",wxYES_NO|wxNO_DEFAULT|wxICON_QUESTION) == wxID_YES) rollbackSync();
                } else if (command == "重新比较") {
                    if (sync_ || !task_->done()) return;
                    preview_ = comparisonComplete_ = false; syncPlan_ = {}; apply_->Disable();
                    task_ = std::make_unique<DirectoryComparison>(left_,right_); cancel_->Enable(); timer_.Start(60);
                } else { if (sync_) sync_->cancel(); else task_->cancel(); }
            });
        }
        root->Add(actions,0,wxALL,FromDIP(4)); SetSizer(root);
        different_->Bind(wxEVT_CHECKBOX,[this](wxCommandEvent &) { render(); });
        list_->Bind(wxEVT_LIST_ITEM_ACTIVATED,[this](wxListEvent &event) {
            if (sync_) return;
            if (preview_) {
                const auto index = static_cast<size_t>(list_->GetItemData(event.GetIndex()));
                if (index >= syncPlan_.files.size()) return;
                wxArrayString names; names.Add("保留左侧（左侧已删除时删除右侧）"); names.Add("保留右侧（右侧已删除时删除左侧）"); names.Add("跳过");
                LanguageWindow<wxSingleChoiceDialog> dialog(this,"此选择应用于该文件或整个目录树。",wxString::FromUTF8(syncPlan_.files[index].relative),names);
                if (dialog.ShowModal() == wxID_OK) resolveSync(index,dialog.GetSelection() == 0 ? DirectorySyncChoice::Left :
                    dialog.GetSelection() == 1 ? DirectorySyncChoice::Right : DirectorySyncChoice::Skip);
                return;
            }
            const auto index = static_cast<size_t>(list_->GetItemData(event.GetIndex()));
            if (index >= entries_.size()) return;
            const auto &item = entries_[index];
            const auto leftPath = (std::filesystem::u8path(left_)/std::filesystem::u8path(item.relative)).u8string();
            const auto rightPath = (std::filesystem::u8path(right_)/std::filesystem::u8path(item.relative)).u8string();
            if (largeComparisonFile(leftPath,limits_) || largeComparisonFile(rightPath,limits_)) {
                (new DiskComparisonFrame(this,leftPath,rightPath,{}, {}, {},limits_))->Show(); return;
            }
            CompareFile a,b; std::string error;
            if (!readCompareFile(leftPath,a,error,limits_) || !readCompareFile(rightPath,b,error,limits_))
                showInterfaceMessage(this,wxString::FromUTF8(error),"目录比较",wxOK|wxICON_ERROR);
            else { ComparisonDialog dialog(this,std::move(a),std::move(b),{},limits_); dialog.ShowModal(); setStatus("文件比较已关闭；此目录列表是扫描时的快照。"); }
        });
        Bind(wxEVT_TIMER,[this](wxTimerEvent &) { poll(); });
        try { rollbackPath_ = directorySyncLastTransaction(syncStatePath(left_,right_)); }
        catch (const std::exception &e) { setStatus(e.what()); }
        timer_.Start(60); CentreOnParent();
    }
    ~DirectoryComparisonFrame() override { timer_.Stop(); }
    bool syncBusy() const { return sync_ != nullptr; }
    bool comparisonComplete() const { return comparisonComplete_; }
    const DirectorySyncPlan &syncPlan() const { return syncPlan_; }
    void setSyncMode(DirectorySyncMode mode) { syncMode_->SetSelection(static_cast<int>(mode)); }
    std::string syncStatePath(const std::string &a,const std::string &b) const {
        return directorySyncStatePath(stateDirectory_,a,b);
    }
    void resolveSync(size_t index,DirectorySyncChoice choice) {
        if (sync_ || !preview_ || index >= syncPlan_.files.size()) return;
        syncPlan_.files[index].choice = choice; render();
    }
    void rollbackSync() {
        if (sync_ || rollbackPath_.empty()) return;
        preparing_ = false; apply_->Disable(); cancel_->Enable();
        sync_ = std::make_unique<DirectorySyncJob>(rollbackPath_); timer_.Start(60);
    }
    void prepareSync(bool leftToRight) {
        if (sync_ || !comparisonComplete_) return;
        try {
            DirectorySyncOptions options; options.mode = static_cast<DirectorySyncMode>(syncMode_->GetSelection());
            options.rightToLeft = !leftToRight && options.mode != DirectorySyncMode::TwoWay;
            options.statePath = syncStatePath(left_,right_);
            preparing_ = true; preview_ = false; apply_->Disable();
            sync_ = std::make_unique<DirectorySyncJob>(left_,right_,std::move(options));
            cancel_->Enable(); timer_.Start(60);
        } catch (const std::exception &e) {
            setStatus(e.what());
        }
    }
    void applySync() {
        if (sync_ || !preview_) return;
        auto plan = syncPlan_; std::vector<DirectorySyncItem> selected;
        for (long row = list_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED); row >= 0;
            row = list_->GetNextItem(row,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED)) {
            const auto i = static_cast<size_t>(list_->GetItemData(row));
            if (i < plan.files.size()) selected.push_back(plan.files[i]);
        }
        if (!selected.empty()) plan.files = std::move(selected);
        if (std::any_of(plan.files.begin(),plan.files.end(),[](const auto &item) { return item.choice == DirectorySyncChoice::Conflict; })) {
            setStatus("选中项存在未解决冲突，请双击冲突行或使用上方按钮选择保留哪一侧。"); return;
        }
        preparing_ = false; apply_->Disable(); cancel_->Enable();
        sync_ = std::make_unique<DirectorySyncJob>(std::move(plan)); timer_.Start(60);
    }
    void poll() {
        if (sync_) {
            if (!sync_->done()) {
                setStatus(preparing_ ? "正在生成同步预览 · $FILES$ 文件 · $BYTES$ 字节" :
                    "正在同步 · $FILES$ 文件 · $BYTES$ 字节",
                    {{"$FILES$",std::to_string(sync_->progress.files.load())},
                     {"$BYTES$",std::to_string(sync_->progress.bytes.load())}}); return;
            }
            timer_.Stop(); cancel_->Disable();
            const auto result = sync_->result();
            if (preparing_ && result.error.empty()) {
                syncPlan_ = sync_->plan(); preview_ = true; render(); apply_->Enable();
                setStatus("预览 $COUNT$ 项 · $SOURCE$ ↔ $TARGET$；双击解决冲突，可多选应用；空预览可建立基线。",
                    {{"$COUNT$",std::to_string(syncPlan_.files.size())},{"$SOURCE$",syncPlan_.sourceRoot},
                     {"$TARGET$",syncPlan_.targetRoot}});
            } else {
                preview_ = false; render();
                if (!result.rollbackPath.empty()) rollbackPath_ = result.rollbackPath;
                setStatus(result.error.empty() ? (result.rolledBack ? "整次同步已回滚；请重新比较。" :
                    "同步完成 $COUNT$ 项；可整次回滚。\n日志：$LOG$") : result.error,
                    {{"$COUNT$",std::to_string(result.completed.size())},{"$LOG$",rollbackPath_}});
            }
            sync_.reset(); return;
        }
        if (!task_->done()) { setStatus("正在比较 · $COUNT$ 个条目",{{"$COUNT$",std::to_string(task_->compared())}}); return; }
        if (comparisonComplete_) return;
        timer_.Stop(); cancel_->Disable(); std::string error; entries_ = task_->results(error); render();
        comparisonComplete_ = error.empty();
        setStatus(error.empty() ? "比较完成 · $COUNT$ 个条目" : error,{{"$COUNT$",std::to_string(entries_.size())}});
    }
};
