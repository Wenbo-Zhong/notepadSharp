#pragma once
#include "NativeMessageDialog.h"
#include <wx/modalhook.h>

inline void runUdlFileDialogTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    const auto root = temp/"udl-file-dialog"; fs::create_directories(root);
    TestHost host; host.configPath = (root/"state").u8string();
    App app(host); host.observer = &app; app.start();
    CustomLanguage first; first.name = "First 中文"; first.extensions = "first"; first.keywords = "alpha";
    auto second = first; second.name = "Second 😀"; second.extensions = "second"; second.keywords = "beta";
    require(app.setCustomLanguages({first,second}),"prepare two installed UDLs for actual file buttons");
    auto settings = app.settings();
    settings.dialogTranslations["@NativeLanguage"].attributes["RTL"] = "yes";
    for (const auto &key : {"UDL_importSuccessful","UDL_importFails","UDL_saveBeforeImport",
        "UDL_exportSuccessful","UDL_exportFails","UDLNewNameError","UDLRemoveCurrentLang"}) {
        auto &translation = settings.dialogTranslations[std::string("MessageBox/")+key];
        translation.attributes["title"] = "Translated UDL";
        translation.attributes["message"] = std::string("Translated ")+key;
    }
    require(app.setSettings(settings),"apply original UDL message translations");
    CustomLanguagesPanel panel(host.parent,app);
    wxListBox *list = nullptr;
    for (auto *child : panel.GetChildren()) if (auto *box = dynamic_cast<wxListBox *>(child)) list = box;
    require(list != nullptr,"actual UDL panel exposes its language selection");
    const auto select = [&](int index) {
        list->SetSelection(index); wxCommandEvent event(wxEVT_LISTBOX,list->GetId()); event.SetInt(index);
        list->GetEventHandler()->ProcessEvent(event);
    };
    const auto click = [&](const char *action) {
        auto *button = dynamic_cast<wxButton *>(panel.FindWindow(wxString::FromUTF8(std::string("udl_action_")+action)));
        require(button != nullptr,"actual UDL import/export button exists");
        wxCommandEvent event(wxEVT_BUTTON,button->GetId()); button->GetEventHandler()->ProcessEvent(event);
    };
    struct FileHook final : wxModalDialogHook {
        fs::path path; std::string message; int result = wxID_OK,files = 0,messages = 0;
        bool translated = true;
        int noticeResult = wxID_OK;
        int Enter(wxDialog *dialog) override {
            if (auto *file = dynamic_cast<wxFileDialog *>(dialog)) {
                ++files; file->SetPath(wxString::FromUTF8(path.u8string())); return result;
            }
            auto *notice = dynamic_cast<wxMessageDialog *>(dialog);
            translated = translated && notice && notice->GetTitle() == "Translated UDL" &&
                notice->GetMessage() == wxString::FromUTF8("Translated "+message) &&
                notice->GetLayoutDirection() == wxLayout_RightToLeft;
            ++messages; return noticeResult;
        }
        void expect(const fs::path &next,const std::string &key,int action = wxID_OK,int noticeAction = wxID_OK) {
            path = next; message = key; result = action; files = messages = 0; translated = true;
            noticeResult = noticeAction;
        }
    } hook;
    hook.Register();
    select(2); hook.expect(root/"selected.xml","UDL_exportSuccessful"); click("导出 UDL XML");
    std::string error; std::vector<CustomLanguage> exported;
    const auto readable = importUdlXml(hook.path.u8string(),exported,error);
    if (!readable || exported.size() != 1 || exported.front().name != second.name ||
        exported.front().keywords != second.keywords || app.customLanguages().size() != 2 || list->GetSelection() != 2) {
        std::fprintf(stderr,"[udl-file-export] readable=%d count=%zu name=%s keywords=%s library=%zu selection=%d files=%d messages=%d error=%s\n",
            readable,exported.size(),exported.empty() ? "" : exported.front().name.c_str(),
            exported.empty() ? "" : exported.front().keywords.c_str(),app.customLanguages().size(),list->GetSelection(),
            hook.files,hook.messages,error.c_str());
    }
    require(readable && exported.size() == 1 &&
        exported.front().name == second.name && exported.front().keywords == second.keywords &&
        app.customLanguages().size() == 2 && list->GetSelection() == 2,
        "actual UDL XML export writes only the selected language and preserves the library and selection");
    require(hook.files == 1 && hook.messages == 1 && hook.translated,
        "actual UDL export success uses the original translated message and RTL");

    select(0); hook.expect(root/"template.xml","UDL_saveBeforeImport"); click("导出 UDL XML");
    require(hook.files == 0 && hook.messages == 1 && hook.translated && !fs::exists(hook.path),
        "template export gives the original save-first message before any file picker or output");
    select(1); hook.expect(root/"cancel.xml",{},wxID_CANCEL); click("导出 UDL XML");
    require(hook.files == 1 && hook.messages == 0 && !fs::exists(hook.path) && list->GetSelection() == 1,
        "cancelled UDL export creates no file or result message");

    auto third = first; third.name = "Imported third"; third.extensions = "third";
    auto fourth = second; fourth.name = "Imported fourth"; fourth.extensions = "fourth";
    require(exportUdlXml((root/"incoming.xml").u8string(),{third,fourth},error),
        "prepare original XML with two imported definitions");
    select(2); hook.expect(root/"incoming.xml","UDL_importSuccessful"); click("导入 UDL XML");
    require(app.customLanguages().size() == 4 && list->GetCount() == 5 && list->GetSelection() == 2 &&
        app.customLanguages()[2].name == third.name && app.customLanguages()[3].name == fourth.name &&
        hook.files == 1 && hook.messages == 1 && hook.translated,
        "actual UDL import retains the original selection and announces successful publication");
    auto revision = app.customLanguageRevision();
    require(writeFileAtomic((root/"empty.xml").u8string(),"<NotepadPlus/>",error),
        "prepare valid XML with no language definitions");
    hook.expect(root/"empty.xml","UDL_importFails"); click("导入 UDL XML");
    require(app.customLanguageRevision() == revision && list->GetSelection() == 2 &&
        hook.files == 1 && hook.messages == 1 && hook.translated,
        "UDL XML containing no definitions reports import failure rather than success");
    require(writeFileAtomic((root/"broken.xml").u8string(),"<NotepadPlus><UserLang",error),
        "prepare malformed UDL XML");
    hook.expect(root/"broken.xml","UDL_importFails"); click("导入 UDL XML");
    require(app.customLanguageRevision() == revision && list->GetSelection() == 2 &&
        hook.files == 1 && hook.messages == 1 && hook.translated,
        "malformed UDL import preserves all definitions and gives the original failure message");
    hook.expect(root/"incoming.xml","UDL_importSuccessful"); click("导入 UDL XML");
    require(app.customLanguageRevision() != revision && app.customLanguages().size() == 6 && list->GetSelection()==2 &&
        app.customLanguages()[2].name==app.customLanguages()[4].name &&
        app.customLanguages()[3].name==app.customLanguages()[5].name && hook.messages == 1 && hook.translated,
        "repeated original XML import appends both same-name definitions and preserves the selected language");
    select(5);
    auto *keywords=dynamic_cast<wxTextCtrl *>(panel.FindWindow("udl_field_2"));
    auto *name=dynamic_cast<wxTextCtrl *>(panel.FindWindow("udl_field_0"));
    require(keywords && name,"same-name definitions expose individual editable fields");
    keywords->SetValue("edited duplicate");
    require(panel.flush() && app.customLanguages()[4].keywords=="edited duplicate" &&
        app.customLanguages()[2].keywords==third.keywords && list->GetSelection()==5,
        "editing a selected same-name definition preserves the earlier definition and selected row");
    require(app.setCustomLanguages(app.customLanguages()),"publish unchanged same-name library from another entry");
    panel.synchronize(true);
    require(list->GetSelection()==5 && keywords->GetValue()=="edited duplicate",
        "panel synchronization retains the selected occurrence of a same-name source definition");
    hook.expect({},"UDLNewNameError"); name->SetValue(wxString::FromUTF8(first.name));
    require(!panel.flush() && app.customLanguages()[4].name==third.name && list->GetSelection()==5 &&
        hook.files==0 && hook.messages==1 && hook.translated,
        "manual rename to an existing name retains the draft and gives the original name-conflict message");
    name->SetValue(wxString::FromUTF8(third.name)); require(panel.flush(),"restore the valid duplicate-name draft");
    require(app.chooseCustomLanguage(third.name),"select the original same-name language manually in an untitled document");
    host.text("edited duplicate");
    const auto firstDocument=app.activeDocument();
    app.onCommand(CmdNew);
    require(app.chooseCustomLanguage(third.name),"select the same manual language in a second open document");
    const auto secondDocument=app.activeDocument();
    // Keep the live state lock in place on Windows. A regular file cannot be used as a state directory.
    const auto state=root/"blocked-state";
    host.configPath = state.u8string();
    require(writeFileAtomic(state.u8string(),"blocked state directory",error),"make language publication fail without changing definitions");
    name->SetValue("Failed rename");
    require(!panel.flush() && app.customLanguages()[4].name==third.name &&
        app.syntaxForDocument(firstDocument).custom->name==third.name &&
        app.syntaxForDocument(secondDocument).custom->name==third.name,
        "failed UDL rename publication preserves every open document's manual language and the installed library");
    host.configPath = (root/"state").u8string(); fs::remove(state);
    name->SetValue("Renamed duplicate");
    require(panel.flush() && app.syntaxForDocument(app.activeDocument()).custom &&
        app.syntaxForDocument(firstDocument).custom->name=="Renamed duplicate" &&
        app.syntaxForDocument(secondDocument).custom->name=="Renamed duplicate",
        "renaming a language preserves the original manual language choice in all open documents");
    select(2); revision=app.customLanguageRevision();
    hook.expect(root/"missing-parent"/"output.xml","UDL_exportFails"); click("导出 UDL XML");
    require(hook.files == 1 && hook.messages == 1 && hook.translated && !fs::exists(hook.path) &&
        app.customLanguageRevision() == revision,"failed UDL publication reports the original export failure");

    hook.expect(root/"cancel-import.xml",{},wxID_CANCEL); click("导入 UDL XML");
    require(hook.files == 1 && hook.messages == 0 && app.customLanguageRevision() == revision &&
        list->GetSelection() == 2,"cancelled UDL import leaves the library and selection intact");
    hook.expect(root/"library.nsu",{}); click("导出");
    std::vector<CustomLanguage> library;
    require(loadCustomLanguages(hook.path.u8string(),library) && library.size() == 6 &&
        hook.files == 1 && hook.messages == 0,"native library export still exports the complete installed library");
    select(6);
    require(app.chooseCustomLanguage(fourth.name),"choose the duplicated language before removing one definition");
    app.onTabChanged(firstDocument);
    require(app.chooseCustomLanguage(fourth.name),"choose the same duplicated language in another open document");
    revision=app.customLanguageRevision();
    hook.expect({},"UDLRemoveCurrentLang",wxID_OK,wxID_NO); click("删除");
    require(hook.messages==1 && hook.translated && app.customLanguages().size()==6 &&
        app.customLanguageRevision()==revision && list->GetSelection()==6 &&
        app.syntaxForDocument(firstDocument).custom->name==fourth.name &&
        app.syntaxForDocument(secondDocument).custom->name==fourth.name,
        "declining the actual translated UDL removal preserves the selected definition and all manual document languages");
    host.configPath = state.u8string();
    require(writeFileAtomic(state.u8string(),"blocked state directory",error),"block deletion publication without modifying the library");
    hook.expect({},"UDLRemoveCurrentLang",wxID_OK,wxID_YES); click("删除");
    require(hook.messages==1 && hook.translated && app.customLanguageRevision()==revision &&
        app.customLanguages().size()==6 && list->GetSelection()==6 &&
        app.syntaxForDocument(firstDocument).custom->name==fourth.name &&
        app.syntaxForDocument(secondDocument).custom->name==fourth.name,
        "failed confirmed UDL deletion preserves the selected definition and every manual reference");
    host.configPath = (root/"state").u8string(); fs::remove(state);
    hook.expect({},"UDLRemoveCurrentLang",wxID_OK,wxID_YES); click("删除");
    const auto isTemplate=[&](int document) {
        const auto syntax=app.syntaxForDocument(document);
        return syntax.custom && syntax.custom->name==app.customLanguageTemplate().name &&
            std::find(syntax.properties.begin(),syntax.properties.end(),
                std::make_pair(std::string("notepadsharp.udl.template"),std::string("1")))!=syntax.properties.end();
    };
    require(hook.messages==1 && hook.translated && app.customLanguages().size()==5 &&
        app.customLanguages()[3].name==fourth.name && list->GetSelection()==5 &&
        isTemplate(firstDocument) && isTemplate(secondDocument),
        "successful UDL deletion selects the previous row and resets all matching documents to the template even with a same-name definition remaining");
    require(app.setCustomLanguages(app.customLanguages()) && isTemplate(firstDocument) && isTemplate(secondDocument),
        "later library publication preserves the explicit template choice after deletion");
    panel.synchronize();
    select(1); hook.expect({},"UDLRemoveCurrentLang",wxID_OK,wxID_YES); click("删除");
    require(hook.messages==1 && hook.translated && list->GetSelection()==0 && app.customLanguages().size()==4,
        "deleting the first named UDL selects the preceding template row");
    hook.expect({},{}); click("删除");
    require(hook.messages==0 && list->GetSelection()==0 && app.customLanguages().size()==4,
        "the temporary template cannot be removed and does not request confirmation");
    hook.Unregister();
    settings.dialogTranslations.clear(); require(app.setSettings(settings),"restore untranslated UDL messages");
    select(0);
    struct FallbackHook final : wxModalDialogHook {
        int messages = 0;
        int Enter(wxDialog *dialog) override {
            auto *notice = dynamic_cast<wxMessageDialog *>(dialog);
            require(notice && notice->GetTitle() == "自定义语言" &&
                notice->GetMessage() == "导出前，请点击“新建”将临时模板保存为命名语言。" &&
                notice->GetLayoutDirection() == wxLayout_LeftToRight,
                "untranslated UDL template message names the available save action and resets direction");
            ++messages; return wxID_OK;
        }
    } fallback;
    fallback.Register(); click("导出 UDL XML");
    require(fallback.messages == 1,"untranslated UDL template gives one actionable message");
}
