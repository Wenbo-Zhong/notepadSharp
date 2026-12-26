// SPDX-License-Identifier: GPL-3.0-only
// wxWidgets adaptation of cxasm/notepad-- batchfindreplace/renamewin/encodeconvert,
// revision 13aa4d74. Original authors: cxasm and contributors.
// Modified 2026-12-23 by NotepadSharp contributors.
#pragma once
#include "NddBatch.h"
#include "DialogLanguage.h"
#include "WxStrings.h"
#include "NativeMessageDialog.h"
#include <wx/grid.h>
#include <wx/listctrl.h>
#include <wx/progdlg.h>
#include <wx/dirdlg.h>
#include <thread>

class NddRulesDialog final : public LanguageDialog {
public:
    enum class Action { Find,Replace,Mark,Clear };
    using Run = std::function<bool(const std::vector<NddBatch::Rule> &,Action,uint64_t &,std::string &)>;
    NddRulesDialog(wxWindow *parent,Run run,const EditorSettings &settings);
    std::vector<NddBatch::Rule> rules() const;
    void setRules(const std::vector<NddBatch::Rule> &rules);
private:
    wxGrid *grid_;
    wxTextCtrl *find_,*replace_;
    wxStaticText *status_;
    Run run_;
    void action(Action action);
    void alert(const std::string &error);
};

class NddDirectoryDialog final : public LanguageDialog {
public:
    NddDirectoryDialog(wxWindow *parent,bool encoding,NddBatch::Blocked blocked,const EditorSettings &settings);
    NddBatch::Request request() const;
    void preview();
    void execute();
    std::string resultPath(long row) const;
    const NddBatch::Plan &plan() const { return plan_; }
private:
    class DirectoryDrop;
    bool encoding_,busy_ = false;
    size_t revision_ = 0;
    wxTextCtrl *directory_,*filters_,*value_;
    wxCheckBox *recursive_;
    wxChoice *operation_,*source_,*target_;
    wxListCtrl *files_;
    wxStaticText *status_;
    wxButton *execute_;
    NddBatch::Blocked blocked_;
    NddBatch::Request previewInput_;
    NddBatch::Plan plan_;
    void invalidate();
    bool matchesPreview() const;
    void showResultMenu(long row);
    void display();
    void work(const std::function<void(NddBatch::Plan &,const NddBatch::Cancel &)> &run);
};
