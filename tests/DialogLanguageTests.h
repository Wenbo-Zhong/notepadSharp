#pragma once
#include "DialogTranslations.h"
#include <wx/modalhook.h>

inline void runDialogLanguageTests(const std::filesystem::path &temp) {
    std::fprintf(stderr,"[dialog-language] original XML and persistence\n");
    namespace fs = std::filesystem;
    const auto root = temp/"dialog-language"; fs::create_directories(root);
    std::string error;
    const auto path = (root/"nativeLang.xml").u8string();
    const std::string xml = R"XML(<NotepadPlus><Native-Langue name="Acceptance">
      <Dialog>
        <Find title="Find Tool" titleFind="Lookup" titleReplace="Substitute" titleMark="Highlights"
          titleFindInFiles="Lookup files" titleFindInProjects="Lookup projects">
          <Item id="1620" name="&amp;Find what:"/><Item id="1611" name="Substitute with:"/>
          <Item id="1604" name="Case-sensitive"/><Item id="1603" name="Whole words"/>
          <Item id="1" name="Next match"/><Item id="1614" name="Total"/>
          <Item id="1625" name="Literal"/><Item id="1626" name="Escapes"/><Item id="1605" name="Regex"/>
          <Item id="1660" name="Substitute files"/><Item id="1665" name="Substitute projects"/>
          <Menu><Item id="1726" name="Swap"/></Menu>
        </Find>
        <IncrementalFind><Item id="1681" name="Quick lookup:"/><Item id="1685" name="Case-sensitive"/>
          <Item id="1690" name="Highlight matches"/></IncrementalFind>
        <Preference title="Preferences translated">
          <Global title="General translated"/>
          <Scintillas2 title="Characters translated"><Item id="6259" name="Block controls"/>
            <Item id="6254" name="Short name"/><Item id="6255" name="Code point"/></Scintillas2>
          <Tabbar title="Tabs translated"><Item id="6121" name="Quit with final tab"/></Tabbar>
          <MISC><Item id="6361" name="Confirm saving all"/>
            <ComboBox id="6347"><Element name="Current views"/><Element name="Every file"/>
              <Element name="Disabled"/></ComboBox></MISC>
          <AutoCompletion title="Completion translated"><Item id="6816" name="Functions and words"/>
            <Item id="6809" name="Functions"/><Item id="6810" name="Words"/></AutoCompletion>
        </Preference>
        <StyleConfig title="Styles translated"><Item id="2" name="Discard"/>
          <SubDialog><Item id="2204" name="Heavy"/></SubDialog></StyleConfig>
        <DoSaveOrNot title="Save translated"><Item id="1761" name="Save &quot;$STR_REPLACE$&quot;?"/>
          <Item id="6" name="Write"/><Item id="7" name="Discard"/><Item id="2" name="Cancel"/></DoSaveOrNot>
        <DoSaveAll title="Save all translated"><Item id="1766" name="Write every changed document?"/>
          <Item id="6" name="Write"/><Item id="4" name="Always write"/><Item id="7" name="Stop"/></DoSaveAll>
      </Dialog>
    </Native-Langue></NotepadPlus>)XML";
    require(writeFileAtomic(path,xml,error),"write original resource-shaped dialog language XML");
    EditorSettings settings; settings.fileDetectionScope = 2; settings.completion.mode = 1;
    settings.blockControlCharacterInput = true;
    NppImportReport report;
    require(readNppConfiguration(path,settings,error,nullptr,&report),
        ("import dialog language: "+error).c_str());
    require(dialogAttribute(settings,"Preference","title",{}) == "Preferences translated" &&
        dialogItem(settings,"Find/Menu",1726,{}) == "Swap" && report.preferences >= 35,
        "original nested dialog nodes and display attributes migrate");
    const auto persisted = (root/"settings.nsp").u8string(); EditorSettings restored;
    require(saveSettings(persisted,settings) && loadSettings(persisted,restored) &&
        dialogItem(restored,"Find",1620,{}) == "&Find what:" &&
        restored.dialogTranslations.at("Preference/MISC").combos.at(6347).at(1) == "Every file",
        "dialog labels, ampersands and combo options survive restart");
    {
        SettingsDialog dialog(nullptr,restored,{});
        require(dialog.GetTitle() == "Preferences translated","actual settings window uses translated title");
        auto *scope = dynamic_cast<wxChoice *>(dialog.FindWindowByName("file_detection_scope",&dialog));
        auto *block = dynamic_cast<wxCheckBox *>(dialog.FindWindowByName("input_block_c0",&dialog));
        require(scope && scope->GetCount() == 3 && scope->GetSelection() == 2 &&
            scope->GetString(0) == "Disabled" && scope->GetString(1) == "Every file" &&
            scope->GetString(2) == "Current views","translated combo follows original option order and retains selection");
        require(block && block->GetLabel() == "Block controls" && block->GetValue(),
            "translated preference checkbox preserves its value");
        auto *npc = dynamic_cast<wxChoice *>(dialog.FindWindowByName("character_non_printing_mode",&dialog));
        require(npc && npc->GetString(0) == "Short name" && npc->GetString(1) == "Code point",
            "original radio labels translate corresponding choice display strings");
        require(dialog.result().fileDetectionScope == 2 && dialog.result().completion.mode == 1 &&
            dialog.result().blockControlCharacterInput,"localization does not change setting identities");
        auto *book = dynamic_cast<wxBookCtrlBase *>(dialog.FindWindow("settings_navigation"));
        require(book && book->GetPageText(0) == "General translated" && book->GetPageText(4) == "Tabs translated" &&
            book->GetPageText(6) == "Completion translated" && book->GetPageText(8) == "Styles translated",
            "original preference subdialog titles translate actual pages");
    }
    {
        SearchFrame dialog(nullptr);
        auto *find = dynamic_cast<wxComboBox *>(dialog.FindWindowByName("search_find",&dialog));
        auto *replace = dynamic_cast<wxComboBox *>(dialog.FindWindowByName("search_replace",&dialog));
        auto *syntax = dynamic_cast<wxChoice *>(dialog.FindWindowByName("search_syntax",&dialog));
        auto *book = dynamic_cast<wxNotebook *>(dialog.FindWindowByName("search_tabs",&dialog));
        require(find && replace && syntax && book,"locate actual search controls");
        find->ChangeValue("keep query 中文"); replace->ChangeValue("keep replacement"); syntax->SetSelection(2);
        dialog.ConfigureLanguage(restored);
        require(dialog.GetTitle() == "Lookup" && book->GetPageText(1) == "Substitute" &&
            book->GetPageText(2) == "Highlights" && book->GetPageText(4) == "Lookup projects",
            "search titles and all five tabs use original language attributes");
        require(find->GetValue() == "keep query 中文" && replace->GetValue() == "keep replacement" &&
            syntax->GetSelection() == 2 && syntax->GetString(2) == "Regex",
            "live translation retains query, replacement and search mode");
        require(dialog.FindWindow(1)->GetLabel() == "Next match","translated action retains existing command ID");
        book->SetSelection(4);
        require(dialog.GetTitle() == "Lookup projects" && dialog.FindWindow(12)->GetLabel() == "Substitute projects",
            "project search uses its original title and replacement action text");
        EditorSettings defaults;
        dialog.ConfigureLanguage(defaults);
        require(book->GetPageText(0) == "查找" && syntax->GetString(2) == "正则" &&
            dialog.FindWindow(1)->GetLabel() == "查找下一个" && find->GetValue() == "keep query 中文" &&
            syntax->GetSelection() == 2,"removing language restores default text while preserving user input");
        auto missing = restored; missing.dialogTranslations.at("Find").items[1].clear();
        dialog.ConfigureLanguage(missing);
        require(dialog.FindWindow(1)->GetLabel() == "查找下一个","empty original translation retains usable default text");
    }
    {
        auto mismatch = restored;
        mismatch.dialogTranslations.at("Preference/MISC").combos.at(6347).pop_back();
        SettingsDialog dialog(nullptr,mismatch,{});
        auto *scope = dynamic_cast<wxChoice *>(dialog.FindWindowByName("file_detection_scope",&dialog));
        require(scope && scope->GetCount() == 3 && scope->GetString(0) == "关闭" &&
            scope->GetSelection() == 2,"different combo counts retain native options and selection as original does");
    }
    {
        struct FileHook final : wxModalDialogHook {
            std::string path; int opens = 0;
            int Enter(wxDialog *dialog) override {
                auto *file = dynamic_cast<wxFileDialog *>(dialog);
                require(file != nullptr,"language import opens actual file picker");
                file->SetPath(wxString::FromUTF8(path)); ++opens; return wxID_OK;
            }
        } hook;
        hook.path = path; hook.Register();
        EditorSettings initial; initial.fileDetectionScope = 2;
        SettingsDialog dialog(nullptr,initial,{});
        auto *button = dynamic_cast<wxButton *>(dialog.FindWindowByName("import_interface_language",&dialog));
        require(button != nullptr,"settings provides graphical language import entry");
        wxCommandEvent click(wxEVT_BUTTON,button->GetId()); button->GetEventHandler()->ProcessEvent(click);
        require(hook.opens == 1 && dialog.GetTitle() == "Preferences translated" &&
            dialog.result().fileDetectionScope == 2 && dialog.result().interfaceLanguage == "Acceptance",
            "actual language import button immediately translates its own window and preserves edited values");
    }
    std::fprintf(stderr,"[dialog-language] actual main-window import and reopen\n");
    {
        const auto state = root/"main-state"; fs::create_directories(state);
        MainFrame frame(state.u8string()); frame.Show();
        NppImportReport migration;
        require(frame.importNppConfiguration(path,migration,error),"main menu import accepts dialog language");
        SearchFrame *search = nullptr;
        for (auto *child : frame.GetChildren()) if (auto *dialog = dynamic_cast<SearchFrame *>(child)) search = dialog;
        require(search && search->GetTitle() == "Lookup" && search->FindWindow(1)->GetLabel() == "Next match",
            "main configuration import updates existing actual search window");
        {
            struct PromptHook final : wxModalDialogHook {
                int enters = 0;
                int Enter(wxDialog *dialog) override {
                    auto *search = dynamic_cast<SearchFrame *>(dialog);
                    require(search && search->GetTitle() == "Substitute","modal search uses translated operation title");
                    auto *field = dynamic_cast<wxTextCtrl *>(search->FindWindowByName("search_find",search));
                    auto *mode = dynamic_cast<wxChoice *>(search->FindWindowByName("search_syntax",search));
                    require(field && field->GetValue() == "seed query" && mode && mode->GetSelection() == 2 &&
                        mode->GetString(2) == "Regex","modal search translates display while retaining seeded parameters");
                    ++enters; return wxID_CANCEL;
                }
            } promptHook;
            promptHook.Register();
            FindRequest seed; seed.find = "seed query"; seed.regex = true;
            require(frame.promptFind(seed,true).cancelled && promptHook.enters == 1,
                "translated modal parameter prompt preserves cancellation");
        }
        struct SaveHook final : wxModalDialogHook {
            int saves = 0,all = 0;
            int Enter(wxDialog *dialog) override {
                auto *message = dynamic_cast<wxMessageDialog *>(dialog);
                require(message != nullptr,"translated save uses actual message dialog");
                if (dialog->GetTitle() == "Save translated") {
                    ++saves;
                    require(message->GetMessage() == "Save \"中文.txt\"?" && message->GetYesLabel() == "Write" &&
                        message->GetNoLabel() == "Discard" && message->GetCancelLabel() == "Cancel",
                        "save prompt replaces original filename placeholder and translates all choices");
                } else {
                    ++all;
                    require(dialog->GetTitle() == "Save all translated" &&
                        message->GetMessage() == "Write every changed document?" && message->GetYesLabel() == "Write" &&
                        message->GetNoLabel() == "Always write" && message->GetCancelLabel() == "Stop",
                        "Save All translates original yes, always-yes and no to corresponding wx actions");
                }
                return wxID_CANCEL;
            }
        } hook;
        hook.Register();
        require(frame.askSave("中文.txt") == SaveChoice::Cancel && frame.askSaveAll(2) == SaveAllChoice::Cancel &&
            hook.saves == 1 && hook.all == 1,"translated prompts retain cancel behavior");
    }
    {
        MainFrame frame((root/"main-state").u8string()); frame.Show();
        SearchFrame *search = nullptr;
        for (auto *child : frame.GetChildren()) if (auto *dialog = dynamic_cast<SearchFrame *>(child)) search = dialog;
        require(search && search->GetTitle() == "Lookup" && search->FindWindow(1)->GetLabel() == "Next match",
            "actual application restart restores dialog translations");
    }
    for (const auto &invalid : {
        "<Find><Item id=\"oops\" name=\"Bad\"/></Find>",
        "<Preference><Global title=\"A\"/><Global title=\"B\"/></Preference>",
        "<Find><ComboBox id=\"1\"><Other name=\"Bad\"/></ComboBox></Find>"}) {
        require(writeFileAtomic(path,std::string("<NotepadPlus><Native-Langue name=\"Bad\"><Dialog>")+invalid+
            "</Dialog></Native-Langue></NotepadPlus>",error),"write invalid original dialog language");
        require(!readNppConfiguration(path,restored,error) && restored.interfaceLanguage == "Acceptance" &&
            dialogItem(restored,"Find",1,{}) == "Next match","invalid language is rejected without partial settings mutation");
    }
    require(writeFileAtomic(path,"<NotepadPlus><Native-Langue><Dialog><Find>"
        "<Item id=\"1\" name=\"First\"/><Item id=\"1\" name=\"Last\"/><Item id=\"1\" name=\"\"/>"
        "<Item id=\"-1\" name=\"Old placeholder\"/><Item id=\"2\" Other=\"Missing name\"/>"
        "<Element name=\"Old detached option\"/></Find></Dialog></Native-Langue></NotepadPlus>",error),
        "write irregular but shipped original language structure");
    auto irregular = settings;
    require(readNppConfiguration(path,irregular,error) && dialogItem(irregular,"Find",1,{}) == "Last" &&
        !irregular.dialogTranslations.at("Find").items.count(2),
        "original placeholders and missing names are ignored, last nonempty repeated label wins");
    auto overBudget = settings; overBudget.resources.sessionMetadataMiB = 1;
    overBudget.dialogTranslations.at("Find").items[1].assign(1024*1024,'x');
    require(!validateSettings(overBudget) && !saveSettings((root/"over-budget.nsp").u8string(),overBudget),
        "dialog text shares the configured metadata budget");
    auto invalidUtf8 = settings; invalidUtf8.dialogTranslations.at("Find").items[1] = std::string("\xff",1);
    require(!validateSettings(invalidUtf8),"dialog text validates UTF-8 before persistence");
    std::ifstream saved(persisted,std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(saved),{}};
    saved.close(); // Release the destination before replacing the fixture on Windows.
    const auto section = bytes.find("DialogTranslations1\n");
    require(section != std::string::npos && writeFileAtomic(persisted,bytes.substr(0,section)+
        "DialogTranslations1\n2\n\"Find\"\n0\n0\n0\n\"Find\"\n0\n0\n0\n",error),
        "write duplicate persisted translation node");
    auto unchanged = settings;
    require(!loadSettings(persisted,unchanged) && unchanged.interfaceLanguage == "Acceptance" &&
        dialogItem(unchanged,"Find",1,{}) == "Next match",
        "corrupt persisted language rejects the entire load without replacing current settings");
    require(section != std::string::npos && writeFileAtomic(persisted,bytes.substr(0,section),error) &&
        loadSettings(persisted,restored) && restored.dialogTranslations.empty(),
        "previous settings version without dialog section remains readable");
}
