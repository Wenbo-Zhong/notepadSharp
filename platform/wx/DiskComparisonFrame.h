#pragma once
#include "DiskComparison.h"
#include "EditorBridge.h"
#include "NativeMessageDialog.h"
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <wx/choice.h>
#include <wx/wrapsizer.h>
#include <wx/filedlg.h>
#include <array>
#include <thread>

class DiskHunkList final : public wxListCtrl {
    const std::vector<DiffHunk> *hunks_ = nullptr;
    wxString OnGetItemText(long row,long column) const override {
        if (!hunks_ || row < 0 || static_cast<size_t>(row) >= hunks_->size()) return {};
        const auto &h = (*hunks_)[row];
        if (column == 0) return wxString::Format("%zu",h.leftLine+1);
        if (column == 1) return wxString::Format("%zu",h.rightLine+1);
        return wxString::Format("%zu / %zu",h.leftEnd-h.leftStart,h.rightEnd-h.rightStart);
    }
public:
    explicit DiskHunkList(wxWindow *parent) : wxListCtrl(parent,wxID_ANY,wxDefaultPosition,wxSize(-1,140),wxLC_REPORT|wxLC_VIRTUAL) {
        AppendColumn("左侧起始行",wxLIST_FORMAT_LEFT,140); AppendColumn("右侧起始行",wxLIST_FORMAT_LEFT,140);
        AppendColumn("差异字节数（左 / 右）",wxLIST_FORMAT_LEFT,360);
    }
    void install(const std::vector<DiffHunk> *hunks) {
        hunks_ = hunks; SetItemCount(hunks ? static_cast<long>(hunks->size()) : 0); Refresh();
    }
};

class DiskComparisonFrame final : public LanguageFrame {
    ResourceLimits limits_;
    std::unique_ptr<DiskComparison> comparison_;
    std::array<EditorBridge *,2> editors_{};
    std::array<wxChoice *,2> encodings_{};
    std::array<wxStaticText *,2> labels_{};
    std::array<DiskDocument::Page,2> pages_;
    std::array<DiskDocument::Location,2> locations_;
    DiskHunkList *list_;
    wxStaticText *status_;
    wxButton *cancel_;
    wxTimer timer_;
    std::vector<wxWindow *> controls_;
    DiskDocument::Progress progress_;
    std::thread worker_;
    std::atomic<bool> done_{false};
    bool busy_ = false,closePending_ = false;
    size_t selected_ = 0;
    std::string error_;
    std::string currentBaseline_,currentOutput_;
    std::function<bool(const std::string &,const std::string &,std::string &)> apply_;
    std::function<bool(const DiskDocument &,std::string &)> applyDisk_;
    std::shared_ptr<const DiskDocument> currentDisk_;
    bool currentDocument() const { return static_cast<bool>(apply_) || static_cast<bool>(applyDisk_); }
    std::function<void()> finish_;
    void enable(bool enabled) {
        for (auto *c : controls_) c->Enable(enabled);
        list_->Enable(enabled); cancel_->Enable(!enabled);
    }
    void start(std::function<void()> work,std::function<void()> finish = {}) {
        if (busy_) return;
        busy_ = true; done_ = false; progress_.cancel = false; progress_.bytes = 0;
        error_.clear(); finish_ = std::move(finish); list_->install(nullptr); enable(false);
        worker_ = std::thread([this,work = std::move(work)] {
            try { work(); } catch (const std::exception &e) { error_ = e.what(); }
            catch (...) { error_ = "磁盘比较任务失败。"; }
            done_ = true;
        });
        timer_.Start(60);
    }
    void preparePages(uint64_t left,uint64_t right) {
        if (!comparison_) return;
        const std::array<uint64_t,2> offsets{left,right};
        for (size_t side = 0;side < 2 && error_.empty();++side) {
            const auto &doc = comparison_->document(side);
            if (!doc.textPage(std::min(offsets[side],doc.size()),pages_[side],error_) ||
                !doc.location(pages_[side].begin,locations_[side],progress_,error_)) return;
        }
    }
    void prepareSelected() {
        if (!comparison_) return;
        const auto &hunks = comparison_->hunks();
        if (hunks.empty()) { selected_ = 0; preparePages(0,0); return; }
        selected_ = std::min(selected_,hunks.size()-1);
        preparePages(hunks[selected_].leftStart,hunks[selected_].rightStart);
    }
    void render() {
        if (!comparison_) return;
        for (size_t side = 0;side < 2;++side) {
            labels_[side]->SetLabel(wxString::FromUTF8(side == 0 && currentDocument() ? "当前文档" : comparison_->target(side)));
            auto *e = editors_[side]; const auto &p = pages_[side];
            e->send(SCI_SETREADONLY,0); e->send(SCI_CLEARALL); e->send(SCI_ADDTEXT,p.text.size(),reinterpret_cast<intptr_t>(p.text.data()));
            e->send(SCI_EMPTYUNDOBUFFER); e->send(SCI_SETREADONLY,1); e->send(SCI_MARGINTEXTCLEARALL);
            for (intptr_t row = 0;row < e->send(SCI_GETLINECOUNT);++row) {
                const auto label = std::to_string(locations_[side].line+row);
                e->send(SCI_MARGINSETTEXT,row,reinterpret_cast<intptr_t>(label.c_str()));
            }
            e->send(SCI_MARKERDELETEALL,3);
            if (comparison_->valid() && selected_ < comparison_->hunks().size()) {
                const auto &h = comparison_->hunks()[selected_];
                const auto begin = side ? h.rightStart : h.leftStart,end = side ? h.rightEnd : h.leftEnd;
                if (p.begin <= begin && begin < p.end) {
                    // The page begins at the selected hunk; conversion may change byte widths.
                    const auto marked = std::min<uint64_t>(end,p.end)-p.begin;
                    std::string bytes,text,ignored;
                    if (comparison_->document(side).read(p.begin,static_cast<size_t>(marked),bytes,ignored)) {
                        size_t consumed = 0;
                        TextEncoding::decodeAvailable(bytes,comparison_->document(side).encoding(),text,consumed,ignored);
                        const auto last = e->send(SCI_LINEFROMPOSITION,text.empty() ? 0 : text.size()-1);
                        for (intptr_t row = 0;row <= last;++row) e->send(SCI_MARKERADD,row,3);
                    }
                }
            }
            encodings_[side]->SetStringSelection(wxString::FromUTF8(comparison_->document(side).encoding()));
        }
        list_->install(comparison_->valid() ? &comparison_->hunks() : nullptr);
        if (comparison_->valid() && selected_ < comparison_->hunks().size())
            list_->SetItemState(static_cast<long>(selected_),wxLIST_STATE_SELECTED,wxLIST_STATE_SELECTED);
        status_->SetLabel(wxString::Format("%zu 个差异块 · 左字节 %llu–%llu · 右字节 %llu–%llu%s",
            comparison_->hunks().size(),static_cast<unsigned long long>(pages_[0].begin),static_cast<unsigned long long>(pages_[0].end),
            static_cast<unsigned long long>(pages_[1].begin),static_cast<unsigned long long>(pages_[1].end),
            comparison_->document(0).modified() || comparison_->document(1).modified() ? " · 有未保存合并" : ""));
    }
public:
    DiskComparisonFrame(wxWindow *parent,const std::string &left,const std::string &right,const std::string &cacheRoot = {},
                        std::function<bool(const std::string &,const std::string &,std::string &)> apply = {},
                          const std::string &buffer = {},const ResourceLimits &limits = {},
                          std::shared_ptr<const DiskDocument> disk = {},
                          std::function<bool(const DiskDocument &,std::string &)> applyDisk = {})
        : LanguageFrame(parent,wxID_ANY,"磁盘文件比较与合并",wxDefaultPosition,wxSize(1150,780)),timer_(this),
            limits_(limits),currentBaseline_(buffer),apply_(std::move(apply)),
            currentDisk_(std::move(disk)),applyDisk_(std::move(applyDisk)) {
        auto *root = new wxBoxSizer(wxVERTICAL),*body = new wxBoxSizer(wxHORIZONTAL);
        auto *documents = new LanguagePanel(this);
        documents->SetName("disk_comparison_documents");
        documents->SetLayoutDirection(wxLayout_LeftToRight);
        for (size_t side = 0;side < 2;++side) {
            auto *column = new wxBoxSizer(wxVERTICAL),*buttons = new wxBoxSizer(wxHORIZONTAL);
            labels_[side] = new wxStaticText(documents,wxID_ANY,wxString::FromUTF8(side ? right : left));
            column->Add(labels_[side],0,wxEXPAND|wxALL,6);
            encodings_[side] = new wxChoice(documents,wxID_ANY);
            for (const auto &codec : TextEncoding::choices()) encodings_[side]->Append(wxString::FromUTF8(codec));
            buttons->Add(encodings_[side],0,wxRIGHT,4);
            if (side || !currentDocument()) controls_.push_back(encodings_[side]); else encodings_[side]->Disable();
            encodings_[side]->Bind(wxEVT_CHOICE,[this,side](wxCommandEvent &) {
                const auto codec = encodings_[side]->GetStringSelection().utf8_string();
                start([this,side,codec] {
                    if (comparison_->reinterpret(side,codec,progress_,error_) && comparison_->compare(progress_,error_)) prepareSelected();
                },[this] { render(); });
            });
            for (const auto &label : {"上一页","下一页"}) {
                auto *b = new wxButton(documents,wxID_ANY,wxString::FromUTF8(label)); buttons->Add(b,0,wxRIGHT,4); controls_.push_back(b);
                const bool next = std::string(label) == "下一页";
                b->Bind(wxEVT_BUTTON,[this,side,next](wxCommandEvent &) { page(side,next); });
            }
            column->Add(buttons,0,wxALL,6);
            auto *e = new EditorBridge(documents,[](const SCNotification &) {}); editors_[side] = e;
            e->send(SCI_SETCODEPAGE,SC_CP_UTF8); e->send(SCI_SETREADONLY,1); e->send(SCI_SETWRAPMODE,SC_WRAP_CHAR);
            e->send(SCI_SETMARGINTYPEN,0,SC_MARGIN_TEXT); e->send(SCI_SETMARGINWIDTHN,0,90);
            e->send(SCI_MARKERDEFINE,3,SC_MARK_BACKGROUND); e->send(SCI_MARKERSETBACK,3,0xB8E8FF);
            column->Add(e,1,wxEXPAND); body->Add(column,1,wxEXPAND|wxALL,6);
        }
        documents->SetSizer(body); root->Add(documents,1,wxEXPAND);
        list_ = new DiskHunkList(this); root->Add(list_,0,wxEXPAND|wxALL,6);
        auto *buttons = new wxWrapSizer(wxHORIZONTAL);
        for (const auto &label : {"上一个差异","下一个差异","选定块 左 → 右","选定块 右 → 左","全部 左 → 右","全部 右 → 左",
                                 "撤销左侧","撤销右侧","重做左侧","重做右侧","保存左侧","保存右侧","另存左侧","另存右侧"}) {
            auto *b = new wxButton(this,wxID_ANY,wxString::FromUTF8(label)); buttons->Add(b,0,wxALL,3); controls_.push_back(b);
            const std::string command = label;
            b->Bind(wxEVT_BUTTON,[this,command](wxCommandEvent &) { action(command); });
        }
        cancel_ = new wxButton(this,wxID_ANY,"取消任务"); buttons->Add(cancel_,0,wxALL,3);
        cancel_->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { progress_.cancel = true; });
        root->Add(buttons,0,wxEXPAND);
        status_ = new wxStaticText(this,wxID_ANY,"正在建立磁盘快照…"); root->Add(status_,0,wxALL,8); SetSizer(root);
        list_->Bind(wxEVT_LIST_ITEM_ACTIVATED,[this](wxListEvent &e) { select(static_cast<size_t>(e.GetIndex())); });
        Bind(wxEVT_TIMER,[this](wxTimerEvent &) { poll(); });
        Bind(wxEVT_CLOSE_WINDOW,[this](wxCloseEvent &e) {
            if (busy_ && e.CanVeto()) { closePending_ = true; progress_.cancel = true; e.Veto(); return; }
            if (comparison_ && (comparison_->document(0).modified() || comparison_->document(1).modified()) && e.CanVeto()) {
                const auto answer = showInterfaceMessage(this,"保留未保存合并的恢复记录并关闭？选择“否”会丢弃合并。","关闭比较",wxYES_NO|wxCANCEL|wxICON_QUESTION);
                if (answer == wxID_CANCEL) { closePending_ = false; e.Veto(); return; }
                if (answer == wxID_NO) comparison_->discard();
            }
            e.Skip();
        });
        start([this,left,right,cacheRoot] {
            comparison_ = currentDisk_ ? DiskComparison::openSnapshot(*currentDisk_,right,cacheRoot,progress_,error_,limits_) :
                apply_ ? DiskComparison::openBuffer(currentBaseline_,right,cacheRoot,progress_,error_,limits_) :
                DiskComparison::open(left,right,cacheRoot,progress_,error_,limits_);
            prepareSelected();
        },[this] { render(); });
        CentreOnParent();
    }
    ~DiskComparisonFrame() override { timer_.Stop(); progress_.cancel = true; if (worker_.joinable()) worker_.join(); }
    bool busy() const { return busy_; }
    const DiskComparison *comparison() const { return comparison_.get(); }
    EditorBridge *editor(size_t side) const { return editors_.at(side); }
    const DiskDocument::Page &pageData(size_t side) const { return pages_.at(side); }
    void poll() {
        if (!busy_) return;
        if (!done_) { status_->SetLabel(wxString::Format("后台比较 / 合并 · %llu 字节",static_cast<unsigned long long>(progress_.bytes.load()))); return; }
        worker_.join(); busy_ = false; timer_.Stop(); enable(comparison_ != nullptr);
        auto finish = std::move(finish_); if (finish) finish();
        if (!error_.empty()) status_->SetLabel(wxString::FromUTF8(error_));
        if (closePending_) Close();
    }
    void select(size_t index) {
        if (busy_ || !comparison_ || index >= comparison_->hunks().size()) return;
        selected_ = index; start([this] { prepareSelected(); },[this] { render(); });
    }
    void page(size_t side,bool next) {
        if (busy_ || !comparison_ || side > 1) return;
        auto offsets = std::array<uint64_t,2>{pages_[0].begin,pages_[1].begin};
        if (next) offsets[side] = pages_[side].end;
        else offsets[side] = pages_[side].begin > DiskDocument::PageBytes ? pages_[side].begin-DiskDocument::PageBytes : 0;
        start([this,offsets] { preparePages(offsets[0],offsets[1]); },[this] { render(); });
    }
    void merge(const std::vector<size_t> &selected,bool leftToRight) {
        if (busy_ || !comparison_) return;
        start([this,selected,leftToRight] {
            if (comparison_->merge(selected,leftToRight,progress_,error_) && comparison_->compare(progress_,error_)) prepareSelected();
        },[this] { render(); });
    }
    void action(const std::string &command) {
        if (busy_ || !comparison_) return;
        if (command == "上一个差异" || command == "下一个差异") {
            const auto count = comparison_->hunks().size(); if (!count) return;
            select((selected_+count+(command == "下一个差异" ? 1 : -1))%count); return;
        }
        const bool side = command.find("右侧") != std::string::npos;
        if (command.find("另存") == 0) {
            wxFileDialog d(this,"另存为新文件",{},{},"所有文件|*",wxFD_SAVE);
            if (d.ShowModal() != wxID_OK) return;
            const auto target = d.GetPath().utf8_string();
            start([this,side,target] { comparison_->saveAs(side,target,progress_,error_); },[this,side] {
                if (error_.empty() && !side && currentDocument()) {
                    apply_ = {}; applyDisk_ = {}; currentDisk_.reset();
                    controls_.push_back(encodings_[0]); encodings_[0]->Enable();
                }
                render();
            }); return;
        }
        if (command.find("保存") == 0) {
            if (!side && applyDisk_) {
                if (!comparison_->document(0).modified()) return;
                if (applyDisk_(comparison_->document(0),error_)) comparison_->acknowledge(0);
                if (!error_.empty()) showInterfaceMessage(this,wxString::FromUTF8(error_),"应用合并",wxOK|wxICON_ERROR);
                render(); return;
            }
            if (!side && apply_) {
                start([this] {
                    const auto &doc = comparison_->document(0);
                    if (doc.size() > DiskDocument::NormalLimit) { error_ = "合并超过当前编辑器的 16 MiB 上限，请使用“另存左侧”。"; return; }
                    currentOutput_.clear();
                    for (uint64_t p = 0;p < doc.size();) {
                        std::string block;
                        if (progress_.cancel || !doc.read(p,static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,doc.size()-p)),block,error_)) {
                            if (error_.empty()) error_ = "已取消应用。"; return;
                        }
                        p += block.size(); currentOutput_ += block;
                    }
                },[this] {
                    if (error_.empty() && apply_(currentBaseline_,currentOutput_,error_)) {
                        currentBaseline_ = currentOutput_; comparison_->acknowledge(0);
                    }
                    render();
                });
                return;
            }
            start([this,side] { comparison_->save(side,progress_,error_); },[this] { render(); }); return;
        }
        if (command.find("撤销") == 0 || command.find("重做") == 0) {
            const bool redo = command.find("重做") == 0;
            start([this,side,redo] {
                if (comparison_->history(side,redo,error_) && comparison_->compare(progress_,error_)) prepareSelected();
            },[this] { render(); }); return;
        }
        std::vector<size_t> selected;
        if (command.find("全部") == 0) {
            for (size_t i = 0;i < comparison_->hunks().size();++i) selected.push_back(i);
        } else {
            for (long row = list_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED);row >= 0;
                 row = list_->GetNextItem(row,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED)) selected.push_back(static_cast<size_t>(row));
        }
        merge(selected,command.find("左 → 右") != std::string::npos);
    }
};

inline bool largeComparisonFile(const std::string &path,const ResourceLimits &limits = {}) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(std::filesystem::u8path(path),ec);
    return !ec && size > ResourceLimits::mib(limits.toolInputMiB);
}
