#pragma once
#include "CharacterTable.h"
#include "DialogTranslations.h"
#include "NativeLanguage.h"
#include "LanguageWindow.h"
#include "NativePaste.h"
#include <wx/grid.h>
#include <wx/listbox.h>
#include <wx/checkbox.h>

class CharacterPanel final : public LanguagePanel {
public:
    void ConfigureLanguage(const EditorSettings &settings) {
        const char *keys[] = {"ColumnVal","ColumnHex","ColumnChar","ColumnHtmlName","ColumnHtmlNumber","ColumnHtmlHexNb"};
        const char *defaults[] = {"十进制","十六进制","字符","HTML 名称","HTML 十进制","HTML 十六进制"};
        for (int column = 0;column < 6;++column)
            table_->SetColLabelValue(column,wxString::FromUTF8(dialogAttribute(settings,
                std::string("Panels/AsciiInsertion/")+keys[column],"name",defaults[column])));
        SetLayoutDirection(nativeInterfaceRightToLeft(settings) ? wxLayout_RightToLeft : wxLayout_LeftToRight);
    }
    CharacterPanel(wxWindow *parent,std::function<std::string()> encoding,
        std::function<void(const std::string &)> insert)
        : LanguagePanel(parent),encoding_(std::move(encoding)),insert_(std::move(insert)) {
        auto *root = new wxBoxSizer(wxVERTICAL);
        table_ = new wxGrid(this,wxID_ANY); table_->CreateGrid(256,6);
        table_->EnableEditing(false); table_->HideRowLabels();
        const char *labels[] = {"十进制","十六进制","字符","HTML 名称","HTML 十进制","HTML 十六进制"};
        for (int column = 0;column < 6;++column) table_->SetColLabelValue(column,labels[column]);
        root->Add(table_,1,wxEXPAND); SetSizer(root); refresh();
        table_->AutoSizeColumns();
        table_->Bind(wxEVT_GRID_CELL_LEFT_DCLICK,[this](wxGridEvent &e) { insertCell(e.GetRow(),e.GetCol()); });
        table_->Bind(wxEVT_KEY_DOWN,[this](wxKeyEvent &e) {
            if (e.GetKeyCode() == WXK_RETURN || e.GetKeyCode() == WXK_NUMPAD_ENTER)
                insertCell(table_->GetGridCursorRow(),2);
            else e.Skip();
        });
    }
    void refresh() {
        const auto encoding = encoding_();
        if (encoding == currentEncoding_) return;
        currentEncoding_ = encoding;
        for (int n = 0;n < 256;++n) {
            const auto row = CharacterTable::row(static_cast<unsigned char>(n),encoding);
            for (int column = 0;column < 6;++column)
                table_->SetCellValue(n,column,wxString::FromUTF8(row[column]));
        }
    }
    void insertCell(int row,int column) {
        if (row < 0 || row > 255 || column < 0 || column > 5) return;
        const auto data = CharacterTable::row(static_cast<unsigned char>(row),encoding_());
        const auto text = column == 2 ? CharacterTable::character(static_cast<unsigned char>(row),encoding_()) : data[column];
        if (!text.empty()) insert_(text);
    }
    wxGrid *table() const { return table_; }
private:
    wxGrid *table_ = nullptr;
    std::string currentEncoding_ = "\n";
    std::function<std::string()> encoding_;
    std::function<void(const std::string &)> insert_;
};

class ClipboardHistoryPanel final : public LanguagePanel {
public:
    ClipboardHistoryPanel(wxWindow *parent,std::function<void(const std::string &)> insert)
        : LanguagePanel(parent),insert_(std::move(insert)) {
        auto *root = new wxBoxSizer(wxVERTICAL);
        tracking_ = new wxCheckBox(this,wxID_ANY,"记录系统剪贴板变化"); tracking_->SetValue(true);
        list_ = new wxListBox(this,wxID_ANY);
        root->Add(tracking_,0,wxALL,6); root->Add(list_,1,wxEXPAND); SetSizer(root);
        list_->Bind(wxEVT_LISTBOX_DCLICK,[this](wxCommandEvent &e) { insertRow(e.GetInt()); });
        list_->Bind(wxEVT_KEY_DOWN,[this](wxKeyEvent &e) {
            if (e.GetKeyCode() == WXK_RETURN || e.GetKeyCode() == WXK_NUMPAD_ENTER) insertRow(list_->GetSelection());
            else e.Skip();
        });
    }
    void capture() {
        if (!tracking_->GetValue() || !wxTheClipboard) return;
        const auto revision = NativePaste::clipboardRevision();
        if (revision && revision == revision_) return;
        if (!wxTheClipboard->Open()) return;
        std::string text;
        const bool ok = NativePaste::clipboardText(text);
        wxTheClipboard->Close();
        if (ok) revision_ = revision;
        if (ok && !text.empty()) remember(std::move(text));
    }
    void remember(std::string text) {
        const auto existing = std::find(entries_.begin(),entries_.end(),text);
        if (existing == entries_.begin() && existing != entries_.end()) return;
        if (existing != entries_.end()) entries_.erase(existing);
        entries_.insert(entries_.begin(),std::move(text));
        list_->Clear();
        for (const auto &entry : entries_) {
            auto preview = wxString::FromUTF8(entry.data(),entry.size());
            preview.Replace("\r"," "); preview.Replace("\n"," "); preview.Replace(wxString(wxChar(0)),"␀");
            if (preview.length() > 32) preview = preview.Left(29)+"...";
            list_->Append(preview);
        }
        list_->SetSelection(0);
    }
    void insertRow(int row) {
        if (row >= 0 && static_cast<size_t>(row) < entries_.size()) insert_(entries_[row]);
    }
    const std::vector<std::string> &entries() const { return entries_; }
    wxListBox *list() const { return list_; }
private:
    wxCheckBox *tracking_ = nullptr;
    wxListBox *list_ = nullptr;
    std::vector<std::string> entries_;
    std::optional<uint64_t> revision_;
    std::function<void(const std::string &)> insert_;
};
