#pragma once
#include "CommandReviewDialog.h"
#include "DiskByteDialog.h"
#include "HistoryDialog.h"
#include "HashDialog.h"
#include "FolderSearchDialog.h"
#include "ComparisonDialog.h"
#include "WindowManagerDialog.h"
#include "MarkdownPreview.h"
#include <wx/notebook.h>
#include <wx/modalhook.h>

inline void runOwnWindowLanguageTests(const std::filesystem::path &temp,const EditorSettings &settings) {
    namespace fs = std::filesystem;
    const auto root=temp/"own-window-language";
    fs::create_directories(root);
    LanguageFrame parent(nullptr,wxID_ANY,"Auxiliary window direction",wxDefaultPosition,wxSize(900,650));
    parent.SetLayoutDirection(wxLayout_RightToLeft);
    // wxAnyChoiceDialog replaces hidden modal parents with the active window.
    parent.Show();
    const auto toggle=[&](wxWindow &window,const auto &check) {
        window.Layout();
        require(window.GetLayoutDirection()==wxLayout_RightToLeft,
            "application-specific windows follow the actual parent interface direction");
        check();
        parent.SetLayoutDirection(wxLayout_LeftToRight); window.Layout();
        require(window.GetLayoutDirection()==wxLayout_LeftToRight,
            "open auxiliary windows follow the parent switching back to LTR");
        check();
        parent.SetLayoutDirection(wxLayout_RightToLeft); window.Layout(); check();
    };
    {
        wxPanel container(&parent);
        DiskSearchRequest initial; initial.pattern="Retained nested query";
        DiskSearchDialog dialog(&container,initial);
        toggle(dialog,[&] {
            require(dialog.request().pattern==initial.pattern,
                "a dialog opened from a native container retains its query while inheriting the enclosing interface");
        });
        struct NestedMessage final : wxModalDialogHook {
            int count=0;
            wxLayoutDirection direction=wxLayout_RightToLeft;
            int Enter(wxDialog *dialog) override {
                auto *message=dynamic_cast<NativeMessageDialog *>(dialog);
                require(message && message->GetTitle()=="Nested notice" && message->GetMessage()=="Retained body" &&
                    message->GetLayoutDirection()==direction,
                    "a message opened from a native Cocoa container uses the enclosing language window direction");
                ++count; return wxID_OK;
            }
        } hook;
        hook.Register();
        require(showInterfaceMessage(&container,"Retained body","Nested notice")==wxID_OK && hook.count==1,
            "the actual nested native message preserves its dismissal");
        EditorBridge editor(&container);
        editor.send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>("Retained editor text"));
        editor.send(SCI_SETSEL,2,7); editor.send(SCI_SETBIDIRECTIONAL,SC_BIDIRECTIONAL_L2R);
        require(showInterfaceMessage(&editor,"Retained body","Nested notice")==wxID_OK && hook.count==2 &&
            editor.send(SCI_GETBIDIRECTIONAL)==SC_BIDIRECTIONAL_L2R &&
            editor.send(SCI_GETANCHOR)==2 && editor.send(SCI_GETCURRENTPOS)==7,
            "a native editor's LTR text does not change its enclosing RTL message or document selection");
        parent.SetLayoutDirection(wxLayout_LeftToRight); editor.send(SCI_SETBIDIRECTIONAL,SC_BIDIRECTIONAL_R2L);
        hook.direction=wxLayout_LeftToRight;
        require(showInterfaceMessage(&editor,"Retained body","Nested notice")==wxID_OK && hook.count==3 &&
            editor.send(SCI_GETBIDIRECTIONAL)==SC_BIDIRECTIONAL_R2L,
            "a native editor's RTL text remains independent from an LTR interface message");
        parent.SetLayoutDirection(wxLayout_RightToLeft);
        hook.Unregister();
    }
    {
        struct FolderHook final : wxModalDialogHook {
            std::string root; int count=0;
            int Enter(wxDialog *dialog) override {
                require(dynamic_cast<LanguageLayout *>(dialog) && dialog->GetLayoutDirection()==wxLayout_RightToLeft,
                    "actual folder search and nested budget dialogs follow the parent interface");
                ++count;
                if (dialog->GetTitle()=="目录搜索预算") return wxID_CANCEL;
                auto *folder=dynamic_cast<wxTextCtrl *>(dialog->FindWindow("folder_root"));
                auto *find=dynamic_cast<wxTextCtrl *>(dialog->FindWindow("folder_find"));
                auto *include=dynamic_cast<wxTextCtrl *>(dialog->FindWindow("folder_include"));
                auto *recursive=dynamic_cast<wxCheckBox *>(dialog->FindWindow("folder_recursive"));
                auto *encoding=dynamic_cast<wxChoice *>(dialog->FindWindow("folder_encoding"));
                require(folder && find && include && recursive && encoding &&
                    folder->GetValue()==wxString::FromUTF8(root) && find->GetValue()=="seed",
                    "actual RTL folder search starts with the requested root and query");
                find->SetValue("edited 中文😀"); include->SetValue("*.cpp;*.h"); recursive->SetValue(false);
                require(encoding->SetStringSelection("UTF-16 LE"),"actual folder search offers its requested encoding");
                wxButton *budgets=nullptr;
                for (auto *child : dialog->GetChildren())
                    if (auto *button=dynamic_cast<wxButton *>(child);button && button->GetLabel()=="搜索预算…") budgets=button;
                require(budgets!=nullptr,"actual directory search exposes its budget editor");
                wxCommandEvent event(wxEVT_BUTTON,budgets->GetId()); budgets->GetEventHandler()->ProcessEvent(event);
                return wxID_OK;
            }
        } hook;
        FindRequest seed; seed.find="seed"; seed.replace="replacement"; seed.matchCase=true;
        seed.regex=true; seed.cancelled=false;
        const FolderRequest defaults;
        hook.root=root.u8string(); hook.Register();
        const auto result=promptFolderRequest(&parent,seed,false,hook.root); hook.Unregister();
        require(hook.count==2 && !result.cancelled && result.root==hook.root &&
            result.query.find=="edited 中文😀" && result.query.replace=="replacement" &&
            result.query.matchCase && result.query.regex && result.include=="*.cpp;*.h" &&
            result.encoding=="UTF-16 LE" && !result.recursive && result.maxFiles==defaults.maxFiles &&
            result.maxResults==defaults.maxResults && result.maxDepth==defaults.maxDepth,
            "actual RTL folder search returns edited conditions and preserves its budget after nested cancellation");
    }
    {
        DiskSearchRequest initial;
        initial.pattern="查找 中文😀"; initial.replacement="replacement";
        initial.options.regex=initial.options.matchCase=initial.options.dotAll=true;
        initial.options.wholeWord=true; initial.options.wrap=false;
        initial.options.unicode=true; initial.options.extended=true;
        initial.inSelection=true; initial.action=DiskSearchRequest::Action::Previous;
        DiskSearchDialog dialog(&parent,initial);
        toggle(dialog,[&] {
            const auto actual=dialog.request();
            require(actual.pattern==initial.pattern && actual.replacement==initial.replacement &&
                actual.options.regex && actual.options.matchCase && actual.options.dotAll &&
                actual.options.wholeWord && !actual.options.wrap && actual.options.unicode &&
                actual.options.extended && actual.inSelection && actual.options.backwards,
                "whole-document search retains edited text, flags and backwards action across layout changes");
        });
        DiskByteRequest bytes;
        bytes.pattern="DE AD ??"; bytes.replacement="FE";
        bytes.encoding="UTF-16 LE"; bytes.hex=false;
        bytes.options.wrap=false; bytes.inSelection=true;
        bytes.action=DiskSearchRequest::Action::Previous;
        DiskByteDialog byteDialog(&parent,bytes);
        toggle(byteDialog,[&] {
            const auto actual=byteDialog.request();
            require(actual.pattern==bytes.pattern && actual.replacement==bytes.replacement &&
                actual.encoding==bytes.encoding && !actual.hex && !actual.options.wrap &&
                actual.inSelection && actual.options.backwards,
                "byte search retains its format, encoding, range and action across layout changes");
        });
        DiskDocument::SearchResult results;
        results.matches={{7,12},{42,56}}; results.count=2;
        DiskSearchResults resultDialog(&parent,results);
        wxListCtrl *list=nullptr;
        for (auto *child : resultDialog.GetChildren())
            if (auto *candidate=dynamic_cast<wxListCtrl *>(child)) list=candidate;
        require(list!=nullptr,"actual whole-document results expose the match list");
        list->SetItemState(1,wxLIST_STATE_SELECTED,wxLIST_STATE_SELECTED);
        toggle(resultDialog,[&] {
            require(resultDialog.selection()==1 && list->GetItemCount()==2 &&
                list->GetItemText(1,1)=="42" && list->GetItemText(1,2)=="56",
                "virtual result rows preserve raw byte coordinates and the selected match");
        });
    }
    {
        CommandReviewDialog dialog(&parent,{{"macros.nsl","Macro 中文😀\n"},{"tools.nst","Tool bytes\n"}});
        wxNotebook *book=nullptr;
        for (auto *child : dialog.GetChildren())
            if (auto *candidate=dynamic_cast<wxNotebook *>(child)) book=candidate;
        require(book && book->GetPageCount()==2,"actual configuration review contains both source files");
        book->SetSelection(1);
        auto *text=dynamic_cast<wxTextCtrl *>(book->GetPage(1)->FindWindow("command_configuration_bytes"));
        require(text!=nullptr,"actual review page exposes its original command bytes");
        text->SetSelection(1,5);
        toggle(dialog,[&] {
            long begin=0,end=0; text->GetSelection(&begin,&end);
            require(book->GetSelection()==1 && book->GetPageText(1)=="tools.nst" &&
                text->GetValue()=="Tool bytes\n" && begin==1 && end==5,
                "configuration review preserves its source page, byte content and selection");
        });
        DocumentSwitcherDialog switcher(&parent,{{17,0,"First 中文"},{23,1,"Second 😀"},{31,0,"Third"}},0,false,
            [](int,int) { require(false,"layout changes must not activate a document"); });
        switcher.cycle(false);
        toggle(switcher,[&] {
            const auto row=switcher.selection();
            require(row.id==31 && row.group==0 && row.label=="Third" && !switcher.finished(),
                "document switcher preserves the selected document and view without committing");
        });
    }
    {
        TestHost host; host.configPath=(root/"history-state").u8string();
        App app(host); host.observer=&app; app.start();
        host.text("历史内容 中文😀"); app.checkpoint();
        require(!app.historyEntries().empty(),"prepare a real retained recovery version");
        HistoryDialog dialog(&parent,app);
        wxListEvent selected(wxEVT_LIST_ITEM_SELECTED,dialog.list()->GetId());
        dialog.list()->GetEventHandler()->ProcessEvent(selected);
        const auto preview=dialog.preview()->GetValue();
        const auto count=dialog.list()->GetItemCount();
        const auto row=dialog.list()->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED);
        require(row>=0 && preview.Contains("历史内容 中文😀"),"actual history selection decodes the retained content");
        toggle(dialog,[&] {
            require(dialog.list()->GetItemCount()==count && dialog.preview()->GetValue()==preview &&
                dialog.list()->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED)==row &&
                app.historyEntries().size()==size_t(count),
                "history layout changes retain version identity, selection and decoded preview");
        });
    }
    {
        std::string markdown="# Retained preview 中文😀\n\n**Retained body**\n";
        int snapshots=0;
        MarkdownPreview preview(&parent,"preview.md",[&](std::string &text,std::string &) {
            ++snapshots; text=markdown; return true;
        },root.u8string());
        const auto exported=preview.exportHtml();
        wxButton *refresh=nullptr,*save=nullptr;
        for (auto *child : preview.GetChildren())
            if (auto *button=dynamic_cast<wxButton *>(child)) {
                if (button->GetLabel()=="刷新") refresh=button;
                if (button->GetLabel()=="导出 HTML") save=button;
            }
        require(refresh && save && preview.window()->ToText().Contains("Retained preview 中文😀") &&
            preview.window()->ToText().Contains("Retained body"),"actual Markdown preview renders its retained document");
        toggle(preview,[&] {
            require(preview.exportHtml()==exported && snapshots==1 &&
                preview.window()->ToText().Contains("Retained body") &&
                (preview.GetLayoutDirection()==wxLayout_RightToLeft ?
                    refresh->GetScreenPosition().x>save->GetScreenPosition().x : refresh->GetScreenPosition().x<save->GetScreenPosition().x),
                "preview interface layout follows its parent without changing rendered content or rereading the document");
        });
        markdown="# Updated preview\n\nUpdated body 中文😀\n";
        wxCommandEvent event(wxEVT_BUTTON,refresh->GetId()); refresh->GetEventHandler()->ProcessEvent(event);
        require(snapshots==2 && preview.window()->ToText().Contains("Updated body 中文😀") &&
            preview.exportHtml()!=exported && preview.imageCount()==0,
            "actual refresh remains available after RTL layout changes and publishes the current document");
    }
    {
        struct HashHook final : wxModalDialogHook {
            int count=0;
            int Enter(wxDialog *dialog) override {
                require(dynamic_cast<LanguageLayout *>(dialog) &&
                    dialog->GetLayoutDirection()==wxLayout_RightToLeft,
                    "actual hash algorithm and result dialogs follow the parent interface direction");
                if (!count++) {
                    auto *choice=dynamic_cast<wxSingleChoiceDialog *>(dialog);
                    require(choice && choice->GetTitle()=="全文文件哈希","actual hash picker keeps its operation title");
                    choice->SetSelection(5); return wxID_OK;
                }
                wxTextCtrl *text=nullptr; wxButton *copy=nullptr;
                for (auto *child : dialog->GetChildren()) {
                    if (auto *candidate=dynamic_cast<wxTextCtrl *>(child)) text=candidate;
                    if (auto *candidate=dynamic_cast<wxButton *>(child); candidate && candidate->GetLabel()=="复制哈希")
                        copy=candidate;
                }
                require(text && copy && text->GetValue()=="retained digest",
                    "actual hash result shows the complete digest and copy action");
                wxCommandEvent event(wxEVT_BUTTON,copy->GetId()); copy->GetEventHandler()->ProcessEvent(event);
                wxTextDataObject data;
                require(wxTheClipboard->Open(),"read the actual hash result clipboard");
                const bool copied=wxTheClipboard->GetData(data); wxTheClipboard->Close();
                require(copied && data.GetText()=="retained digest","RTL hash copy retains the complete digest");
                return wxID_OK;
            }
        } hook;
        hook.Register(); bool accepted=false;
        require(chooseHash(&parent,accepted)==StreamArtifacts::Hash::Sha512 && accepted,
            "actual RTL algorithm choice retains the selected hash identity");
        showHash(&parent,StreamArtifacts::Hash::Sha512,"source 中文😀","retained digest"); hook.Unregister();
        require(hook.count==2,"both actual hash dialogs were exercised");
        FileHashDialog files(&parent,StreamArtifacts::Hash::Md5,settings);
        files.paths->ChangeValue("retained source"); files.output->ChangeValue("retained result");
        struct MissingHashHook final : wxModalDialogHook {
            wxString error; int count=0;
            int Enter(wxDialog *dialog) override {
                ++count;
                auto *notice=dynamic_cast<NativeMessageDialog *>(dialog);
                require(notice && notice->GetTitle()=="文件哈希" && notice->GetMessage()==error &&
                    notice->GetLayoutDirection()==wxLayout_RightToLeft,
                    "a missing hash source reports its actual error through the native RTL message");
                return wxID_OK;
            }
        } missing;
        wxArrayString sources; sources.Add(wxString::FromUTF8((root/"missing-hash-source").u8string()));
        std::string error;
        require(!files.loadFiles(sources,error) && !error.empty(),"actual file hash window reports a missing input");
        missing.error=wxString::FromUTF8(error); missing.Register();
        require(showInterfaceMessage(&files,missing.error,"文件哈希",wxOK|wxICON_ERROR)==wxID_OK,
            "missing file hash errors use the actual window's native message");
        missing.Unregister();
        require(missing.count==1 && files.paths->GetValue()=="retained source" && files.output->GetValue()=="retained result",
            "failed file hashing preserves existing source paths and displayed results");
    }
    struct MessageHook final : wxModalDialogHook {
        wxString title,body; int answer=wxID_OK,count=0;
        int Enter(wxDialog *dialog) override {
            auto *message=dynamic_cast<NativeMessageDialog *>(dialog);
            require(message && message->GetTitle()==title && message->GetMessage()==body &&
                message->GetLayoutDirection()==wxLayout_RightToLeft,
                "actual comparison messages retain text, buttons and the parent interface direction");
            ++count; return answer;
        }
    } hook;
    {
        CompareFile left,right; left.path="left.txt"; right.path="right.txt";
        left.text="same\nleft\nend\n"; right.text="same\nright\nend\n";
        ComparisonDialog dialog(&parent,left,right,
            [](const std::string &,const std::string &,std::string &error) { error="Retained merge failure"; return false; });
        std::vector<EditorBridge *> editors;
        std::function<void(wxWindow *)> collect=[&](wxWindow *window) {
            for (auto *child : window->GetChildren()) {
                if (auto *editor=dynamic_cast<EditorBridge *>(child)) editors.push_back(editor);
                else collect(child);
            }
        };
        collect(&dialog);
        require(editors.size()==2,"actual comparison has two document panes");
        const auto anchor=editors[0]->send(SCI_GETANCHOR),caret=editors[0]->send(SCI_GETCURRENTPOS);
        toggle(dialog,[&] {
            require(editors[0]->GetPosition().x<editors[1]->GetPosition().x &&
                dialog.leftText()==left.text && dialog.rightText()==right.text &&
                editors[0]->send(SCI_GETANCHOR)==anchor && editors[0]->send(SCI_GETCURRENTPOS)==caret,
                "RTL comparison keeps visual left and right identities, document content and selected hunk");
        });
        dialog.action("选定块 左 → 右");
        require(dialog.rightText()==left.text && dialog.leftText()==left.text,
            "left-to-right merge still updates the visual right document in an RTL interface");
        hook.title="文件比较"; hook.body="Retained merge failure"; hook.Register();
        dialog.action("保存左侧"); hook.Unregister();
        require(hook.count==1 && dialog.leftText()==left.text && dialog.rightText()==left.text,
            "failed actual comparison publication preserves both draft documents");
    }
    std::string error,bytes;
    const auto left=root/"left",right=root/"right";
    fs::create_directories(left); fs::create_directories(right);
    require(writeFileAtomic((left/"sample.txt").u8string(),"left\n",error) &&
        writeFileAtomic((right/"sample.txt").u8string(),"right\n",error),"prepare tiny real comparison sources");
    {
        DirectoryComparisonFrame frame(&parent,left.u8string(),right.u8string(),{},root.u8string());
        const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(10);
        const auto await=[&] {
            while ((!frame.comparisonComplete() || frame.syncBusy()) && std::chrono::steady_clock::now()<until) {
                wxYield(); frame.poll(); wxMilliSleep(2);
            }
            require(frame.comparisonComplete() && !frame.syncBusy(),"actual directory comparison completes its small background job");
        };
        await(); frame.prepareSync(true); await();
        const auto plan=frame.syncPlan();
        require(plan.files.size()==1,"actual directory sync exposes its reviewed difference");
        toggle(frame,[&] {
            require(frame.syncPlan().sourceRoot==plan.sourceRoot && frame.syncPlan().targetRoot==plan.targetRoot &&
                frame.syncPlan().files.size()==1 && frame.syncPlan().files[0].choice==plan.files[0].choice,
                "directory interface direction does not reverse the prepared synchronization plan");
        });
        wxButton *apply=nullptr;
        for (auto *child : frame.GetChildren())
            if (auto *button=dynamic_cast<wxButton *>(child); button && button->GetLabel()=="应用同步预览") apply=button;
        require(apply && apply->IsEnabled(),"actual directory window exposes the enabled preview action");
        hook.title="目录同步";
        hook.body="应用选中的预览项？未选择时应用全部。镜像可能删除文件或目录树；原目录会保留供整次回滚。";
        hook.answer=wxID_NO; hook.Register();
        wxCommandEvent event(wxEVT_BUTTON,apply->GetId()); apply->GetEventHandler()->ProcessEvent(event);
        hook.Unregister();
        require(hook.count==2 && !frame.syncBusy() && frame.syncPlan().files.size()==1 &&
            readFileBounded((right/"sample.txt").u8string(),1024,bytes,error) && bytes=="right\n",
            "declining the actual RTL synchronization confirmation leaves target bytes and preview unchanged");
    }
    {
        DiskComparisonFrame frame(&parent,(left/"sample.txt").u8string(),(right/"sample.txt").u8string(),
            (root/"disk-cache").u8string());
        const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(10);
        const auto await=[&] {
            while (frame.busy() && std::chrono::steady_clock::now()<until) { wxYield(); frame.poll(); wxMilliSleep(2); }
            require(!frame.busy() && frame.comparison() && frame.comparison()->valid(),
                "actual disk comparison completes its small background job");
        };
        await();
        const auto leftPage=frame.pageData(0).text,rightPage=frame.pageData(1).text;
        const auto anchor=frame.editor(0)->send(SCI_GETANCHOR),caret=frame.editor(0)->send(SCI_GETCURRENTPOS);
        toggle(frame,[&] {
            require(frame.editor(0)->GetPosition().x<frame.editor(1)->GetPosition().x &&
                frame.pageData(0).text==leftPage && frame.pageData(1).text==rightPage &&
                frame.editor(0)->send(SCI_GETANCHOR)==anchor && frame.editor(0)->send(SCI_GETCURRENTPOS)==caret,
                "disk comparison keeps visual side identity, raw pages and selection when the interface changes direction");
        });
        frame.merge({0},true); await();
        require(frame.pageData(1).text==leftPage && frame.comparison()->document(1).modified(),
            "RTL disk left-to-right merge updates the intended right draft");
        hook.title="关闭比较"; hook.body="保留未保存合并的恢复记录并关闭？选择“否”会丢弃合并。";
        hook.answer=wxID_CANCEL; hook.Register();
        wxCloseEvent close(wxEVT_CLOSE_WINDOW,frame.GetId()); close.SetCanVeto(true);
        frame.GetEventHandler()->ProcessEvent(close); hook.Unregister();
        require(hook.count==3 && close.GetVeto() && frame.comparison()->document(1).modified() &&
            readFileBounded((right/"sample.txt").u8string(),1024,bytes,error) && bytes=="right\n",
            "cancelling actual RTL comparison close retains the unsaved merge and original source bytes");
    }
}
