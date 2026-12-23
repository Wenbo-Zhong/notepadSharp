// SPDX-License-Identifier: GPL-3.0-only
// Adapted from cxasm/notepad-- batch tools at 13aa4d74, 2026-12-23.
// Copyright cxasm and contributors; wxWidgets modifications by NotepadSharp contributors.
#include "NddBatchDialog.h"
#include "AtomicFile.h"
using notepadsharp::wxui::W;
using notepadsharp::wxui::U;

NddRulesDialog::NddRulesDialog(wxWindow *parent,Run run,const EditorSettings &settings)
    : LanguageDialog(parent,wxID_ANY,"多规则查找与替换",wxDefaultPosition,wxSize(850,650),
        wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER),run_(std::move(run)) {
    SetName("ndd_rules_dialog");
    auto *root = new wxBoxSizer(wxVERTICAL),*inputs = new wxBoxSizer(wxHORIZONTAL);
    for (bool replacement : {false,true}) {
        auto *column = new wxBoxSizer(wxVERTICAL);
        column->Add(new wxStaticText(this,wxID_ANY,replacement ? "替换词（按空白分隔）" : "查找词（按空白分隔）"),0,wxBOTTOM,FromDIP(4));
        auto *text = new wxTextCtrl(this,wxID_ANY,{},wxDefaultPosition,FromDIP(wxSize(-1,70)),wxTE_MULTILINE);
        text->SetName(replacement ? "ndd_replace_words" : "ndd_find_words");
        (replacement ? replace_ : find_) = text; column->Add(text,1,wxEXPAND); inputs->Add(column,1,wxALL|wxEXPAND,FromDIP(6));
    }
    root->Add(inputs,0,wxEXPAND);
    auto *buttons = new wxBoxSizer(wxHORIZONTAL);
    auto button = [&](const char *label,const char *name,const std::function<void()> &action) {
        auto *b = new wxButton(this,wxID_ANY,W(label)); b->SetName(name);
        b->Bind(wxEVT_BUTTON,[action](wxCommandEvent &) { action(); }); buttons->Add(b,0,wxRIGHT,FromDIP(6));
    };
    button("生成规则","ndd_generate",[this] {
        std::vector<std::string> find,replace; std::string error;
        if (!NddBatch::splitKeywords(U(find_->GetValue()),find,error) ||
            !NddBatch::splitKeywords(U(replace_->GetValue()),replace,error)) { alert(error); return; }
        if (replace.size() > find.size()) { alert("替换词数量不能多于查找词。"); return; }
        std::vector<NddBatch::Rule> rules;
        for (size_t n = 0;n < find.size();++n) rules.push_back({find[n],n < replace.size() ? replace[n] : ""});
        setRules(rules);
    });
    button("添加行","ndd_add",[this] { if (grid_->GetNumberRows() < int(NddBatch::MaxRules)) grid_->AppendRows(); });
    button("删除行","ndd_remove",[this] { if (grid_->GetNumberRows()) grid_->DeleteRows(std::max(0,grid_->GetGridCursorRow())); });
    button("交换两列","ndd_swap",[this] {
        auto list = rules(); for (auto &r : list) std::swap(r.find,r.replace); setRules(list);
    });
    button("导入","ndd_import",[this] {
        wxFileDialog dialog(this,"导入 Notepad-- 规则",{},{},"规则文件 (*.ini;*.txt)|*.ini;*.txt|全部文件|*",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
        if (dialog.ShowModal() != wxID_OK) return;
        std::string bytes,error; std::vector<NddBatch::Rule> list;
        if (!readFileBounded(U(dialog.GetPath()),8*1024*1024,bytes,error) || !NddBatch::importRules(bytes,list,error)) alert(error);
        else setRules(list);
    });
    button("导出","ndd_export",[this] {
        std::string ini,error;
        if (!NddBatch::exportRules(rules(),ini,error)) { alert(error); return; }
        wxFileDialog dialog(this,"导出 Notepad-- 规则",{},"rules.ini","规则文件 (*.ini)|*.ini|全部文件|*",wxFD_SAVE|wxFD_OVERWRITE_PROMPT);
        if (dialog.ShowModal() == wxID_OK && !writeFileAtomic(U(dialog.GetPath()),ini,error)) alert(error);
    });
    root->Add(buttons,0,wxALL,FromDIP(6));
    grid_ = new wxGrid(this,wxID_ANY); grid_->SetName("ndd_rules_grid"); grid_->CreateGrid(0,2);
    grid_->SetColLabelValue(0,"查找词"); grid_->SetColLabelValue(1,"替换词");
    grid_->SetColSize(0,350); grid_->SetColSize(1,350);
    root->Add(grid_,1,wxALL|wxEXPAND,FromDIP(6));
    auto *note = new wxStaticText(this,wxID_ANY,"按行顺序执行，区分大小写、按原文匹配；空替换词表示删除。作用于当前文档，替换后可整次撤销。");
    note->Wrap(FromDIP(760)); root->Add(note,0,wxALL|wxEXPAND,FromDIP(6));
    status_ = new wxStaticText(this,wxID_ANY,{}); status_->SetName("ndd_rules_status");
    root->Add(status_,0,wxALL|wxEXPAND,FromDIP(6));
    buttons = new wxBoxSizer(wxHORIZONTAL);
    button("查找全部","ndd_find",[this] { action(Action::Find); });
    button("替换全部","ndd_replace",[this] { action(Action::Replace); });
    button("标记全部","ndd_mark",[this] { action(Action::Mark); });
    button("清除标记","ndd_clear",[this] { action(Action::Clear); });
    buttons->AddStretchSpacer(); buttons->Add(new wxButton(this,wxID_CANCEL,"关闭"),0);
    root->Add(buttons,0,wxALL|wxEXPAND,FromDIP(6)); SetSizer(root);
    ApplyInterfaceText(settings); SetMinSize(FromDIP(wxSize(760,480))); CentreOnParent();
}
std::vector<NddBatch::Rule> NddRulesDialog::rules() const {
    grid_->SaveEditControlValue(); grid_->HideCellEditControl();
    std::vector<NddBatch::Rule> list;
    for (int row = 0;row < grid_->GetNumberRows();++row)
        list.push_back({U(grid_->GetCellValue(row,0)),U(grid_->GetCellValue(row,1))});
    return list;
}
void NddRulesDialog::setRules(const std::vector<NddBatch::Rule> &rules) {
    if (rules.size() > NddBatch::MaxRules) return;
    if (grid_->GetNumberRows()) grid_->DeleteRows(0,grid_->GetNumberRows());
    if (!rules.empty()) grid_->AppendRows(rules.size());
    for (size_t row = 0;row < rules.size();++row) {
        grid_->SetCellValue(row,0,W(rules[row].find)); grid_->SetCellValue(row,1,W(rules[row].replace));
    }
}
void NddRulesDialog::alert(const std::string &error) {
    showInterfaceMessage(this,W(error),"多规则查找与替换",wxOK|wxICON_ERROR);
}
void NddRulesDialog::action(Action action) {
    const auto list = rules(); std::string error; uint64_t count = 0;
    if (action != Action::Clear && !NddBatch::validateRules(list,error)) { alert(error); return; }
    if (!run_(list,action,count,error)) { alert(error); return; }
    status_->SetLabel(FormatText("操作完成，共 $COUNT$ 处匹配。",{{"$COUNT$",std::to_string(count)}}));
}

NddDirectoryDialog::NddDirectoryDialog(wxWindow *parent,bool encoding,NddBatch::Blocked blocked,const EditorSettings &settings)
    : LanguageDialog(parent,wxID_ANY,encoding ? "目录批量转码" : "目录批量重命名",
        wxDefaultPosition,wxSize(950,620),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER),
      encoding_(encoding),blocked_(std::move(blocked)) {
    SetName(encoding ? "ndd_encoding_dialog" : "ndd_rename_dialog");
    auto *root = new wxBoxSizer(wxVERTICAL),*dir = new wxBoxSizer(wxHORIZONTAL);
    dir->Add(new wxStaticText(this,wxID_ANY,"目录"),0,wxALIGN_CENTER_VERTICAL|wxRIGHT,FromDIP(6));
    directory_ = new wxTextCtrl(this,wxID_ANY); directory_->SetName("ndd_directory");
    dir->Add(directory_,1,wxEXPAND);
    auto *browse = new wxButton(this,wxID_ANY,"选择…"); dir->Add(browse,0,wxLEFT,FromDIP(6));
    browse->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
        wxDirDialog dialog(this,"选择处理目录",directory_->GetValue());
        if (dialog.ShowModal() == wxID_OK) directory_->SetValue(dialog.GetPath());
    });
    root->Add(dir,0,wxALL|wxEXPAND,FromDIP(10));
    auto *options = new wxFlexGridSizer(2,FromDIP(8),FromDIP(8)); options->AddGrowableCol(1);
    auto add = [&](const char *label,wxWindow *control) {
        options->Add(new wxStaticText(this,wxID_ANY,W(label)),0,wxALIGN_CENTER_VERTICAL);
        options->Add(control,1,wxEXPAND);
    };
    filters_ = new wxTextCtrl(this,wxID_ANY,encoding ? "*.txt;*.cpp;*.h;*.md;*.json;*.xml;*.csv" : "*");
    filters_->SetName("ndd_filters"); add("文件筛选（分号分隔）",filters_);
    operation_ = nullptr; source_ = target_ = nullptr; value_ = nullptr;
    if (encoding) {
        wxArrayString sources; sources.Add("自动检测"); wxArrayString targets;
        for (const auto &name : TextEncoding::choices()) { sources.Add(W(name)); targets.Add(W(name)); }
        source_ = new wxChoice(this,wxID_ANY,wxDefaultPosition,wxDefaultSize,sources); source_->SetSelection(0);
        target_ = new wxChoice(this,wxID_ANY,wxDefaultPosition,wxDefaultSize,targets);
        target_->SetSelection(targets.Index("UTF-8"));
        source_->SetName("ndd_source_encoding"); target_->SetName("ndd_target_encoding");
        add("源编码",source_); add("目标编码",target_);
    } else {
        wxArrayString choices;
        for (const char *label : {"增加前缀","删除前缀","增加后缀","删除后缀","名称转小写","名称转大写","替换扩展名"}) choices.Add(W(label));
        operation_ = new wxChoice(this,wxID_ANY,wxDefaultPosition,wxDefaultSize,choices); operation_->SetSelection(0);
        operation_->SetName("ndd_rename_operation"); add("名称操作",operation_);
        value_ = new wxTextCtrl(this,wxID_ANY); value_->SetName("ndd_rename_value"); add("前后缀 / 扩展名",value_);
    }
    recursive_ = new wxCheckBox(this,wxID_ANY,"处理子目录"); recursive_->SetName("ndd_recursive"); add("范围",recursive_);
    root->Add(options,0,wxLEFT|wxRIGHT|wxBOTTOM|wxEXPAND,FromDIP(10));
    files_ = new wxListCtrl(this,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxLC_REPORT);
    files_->SetName("ndd_file_results");
    files_->InsertColumn(0,"源文件",wxLIST_FORMAT_LEFT,300); files_->InsertColumn(1,encoding ? "源编码" : "目标文件",wxLIST_FORMAT_LEFT,240);
    files_->InsertColumn(2,"结果",wxLIST_FORMAT_LEFT,330); root->Add(files_,1,wxALL|wxEXPAND,FromDIP(10));
    auto *note = new wxStaticText(this,wxID_ANY,"先预览再执行；不覆盖同名目标，不处理已打开的文件。单文件最多 16 MiB，编码不确定时请指定源编码。");
    note->Wrap(FromDIP(780)); root->Add(note,0,wxLEFT|wxRIGHT|wxEXPAND,FromDIP(10));
    status_ = new wxStaticText(this,wxID_ANY,{}); status_->SetName("ndd_directory_status"); root->Add(status_,0,wxALL|wxEXPAND,FromDIP(10));
    auto *buttons = new wxBoxSizer(wxHORIZONTAL);
    auto *preview = new wxButton(this,wxID_ANY,"扫描并预览"); preview->SetName("ndd_preview");
    execute_ = new wxButton(this,wxID_ANY,"执行预览中的操作"); execute_->SetName("ndd_execute"); execute_->Disable();
    preview->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { this->preview(); });
    execute_->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { this->execute(); });
    buttons->Add(preview,0,wxRIGHT,FromDIP(8)); buttons->Add(execute_,0); buttons->AddStretchSpacer();
    buttons->Add(new wxButton(this,wxID_CANCEL,"关闭"),0); root->Add(buttons,0,wxALL|wxEXPAND,FromDIP(10));
    auto invalidate = [this] { if (!busy_) { plan_ = {}; files_->DeleteAllItems(); execute_->Disable(); status_->SetLabel(Translate("设置已变化，请重新预览。")); } };
    for (auto *text : {directory_,filters_,value_}) if (text) text->Bind(wxEVT_TEXT,[invalidate](wxCommandEvent &) { invalidate(); });
    for (auto *choice : {operation_,source_,target_}) if (choice) choice->Bind(wxEVT_CHOICE,[invalidate](wxCommandEvent &) { invalidate(); });
    recursive_->Bind(wxEVT_CHECKBOX,[invalidate](wxCommandEvent &) { invalidate(); });
    Bind(wxEVT_CLOSE_WINDOW,[this](wxCloseEvent &event) { if (busy_) event.Veto(); else event.Skip(); });
    SetSizer(root); ApplyInterfaceText(settings); SetMinSize(FromDIP(wxSize(800,500))); CentreOnParent();
}
NddBatch::Request NddDirectoryDialog::request() const {
    NddBatch::Request result; result.directory = U(directory_->GetValue()); result.filters = U(filters_->GetValue());
    result.recursive = recursive_->GetValue();
    result.operation = encoding_ ? NddBatch::Operation::Encoding : static_cast<NddBatch::Operation>(operation_->GetSelection());
    result.value = encoding_ ? TextEncoding::choices().at(target_->GetSelection()) : U(value_->GetValue());
    if (encoding_ && source_->GetSelection() > 0) result.sourceEncoding = TextEncoding::choices().at(source_->GetSelection()-1);
    return result;
}
bool NddDirectoryDialog::work(const std::function<void(const NddBatch::Cancel &)> &run) {
    if (busy_) return false;
    busy_ = true; std::atomic<bool> done{false},cancel{false}; std::string failure;
    wxProgressDialog progress("目录批处理","正在处理，可取消…",100,this,wxPD_APP_MODAL|wxPD_CAN_ABORT|wxPD_ELAPSED_TIME);
    std::thread worker([&] {
        try { run([&] { return cancel.load(); }); }
        catch (const std::exception &e) { failure = e.what(); }
        catch (...) { failure = "目录批处理失败。"; }
        done = true;
    });
    while (!done) {
        if (!progress.Pulse()) cancel = true;
        wxYieldIfNeeded(); std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    worker.join(); busy_ = false;
    if (!failure.empty()) plan_.error = failure;
    return failure.empty();
}
void NddDirectoryDialog::preview() {
    if (busy_) return;
    const auto input = request();
    work([&](const auto &cancel) { plan_ = NddBatch::preview(input,cancel,blocked_); }); display();
}
void NddDirectoryDialog::execute() {
    if (busy_) return;
    work([&](const auto &cancel) { NddBatch::execute(plan_,cancel,blocked_); }); display();
}
void NddDirectoryDialog::display() {
    files_->DeleteAllItems(); size_t ready = 0,applied = 0;
    for (const auto &file : plan_.files) {
        const auto index = files_->InsertItem(files_->GetItemCount(),W(file.source));
        files_->SetItem(index,1,W(encoding_ ? file.encoding : file.target));
        files_->SetItem(index,2,file.ready ? Translate("待执行") : Translate(W(file.message)));
        ready += file.ready; applied += file.applied;
    }
    status_->SetLabel(!plan_.error.empty() ? W(plan_.error) :
        FormatText("扫描 $TOTAL$ 个文件，待执行 $READY$ 个，成功 $APPLIED$ 个。$CANCELLED$",
            {{"$TOTAL$",std::to_string(plan_.files.size())},{"$READY$",std::to_string(ready)},
             {"$APPLIED$",std::to_string(applied)},{"$CANCELLED$",plan_.cancelled ? "已取消，未执行部分保留。" : ""}}));
    execute_->Enable(ready && plan_.error.empty() && !plan_.cancelled && !plan_.limited && !plan_.executed);
}
