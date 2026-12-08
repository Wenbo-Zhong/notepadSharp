#pragma once
#include "InformationDialog.h"
#include "PrintSettingsDialog.h"
#include "NativeLanguage.h"
#include "NativeMessageDialog.h"
#include <wx/modalhook.h>

inline void runNativeLanguageTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    const auto root = temp/"native-language"; fs::create_directories(root);
    std::string error,bytes;
    const auto path = root/"nativeLang.xml";
    const std::string xml = R"XML(<NotepadPlus><Native-Langue name="Native acceptance" RTL="yes" editZoneRTL="no">
      <Dialog>
        <Find titleFind="Translated find"/>
        <DebugInfo title="Translated diagnostics"><Item id="1752" name="Copy diagnostics"/><Item id="1" name="Close diagnostics"/></DebugInfo>
        <ShortcutMapper title="Translated shortcuts"><MainCommandNames>
          <Item id="44080" name="Translated document map"/></MainCommandNames></ShortcutMapper>
        <ShortcutMapperSubDialg><Item id="5010" name="Assign translated shortcut"/></ShortcutMapperSubDialg>
        <UserDefine title="Translated UDL"><Item id="20003" name="New translated language"/>
          <Item id="20007" name="Language translated"/><Item id="20009" name="Extensions translated"/>
          <Item id="20012" name="Ignore translated case"/><Item id="20015" name="Import translated XML"/>
          <StylerDialog title="Translated styling"><Item id="25001" name="Bold translated"/>
            <Item id="25008" name="First translated delimiter"/><Item id="1" name="Accept styling"/>
            <Item id="2" name="Cancel styling"/></StylerDialog>
          <Keywords><Item id="22121" name="Translated prefix"/><Item id="22101" name="Translated first keywords"/></Keywords>
          <Comment><Item id="23004" name="Anywhere translated"/><Item id="23005" name="Line start translated"/>
            <Item id="23006" name="Whitespace translated"/><Item id="23245" name="Dot translated"/>
            <Item id="23246" name="Comma translated"/><Item id="23247" name="Both translated"/></Comment>
        </UserDefine>
        <FindCharsInRange title="Translated characters">
          <Item id="2901" name="High bytes"/><Item id="2902" name="Low bytes"/>
          <Item id="2903" name="Custom bytes"/><Item id="2906" name="Up"/>
          <Item id="2907" name="Down"/><Item id="2908" name="Direction"/>
          <Item id="2909" name="Repeat"/><Item id="2910" name="Locate"/><Item id="2" name="Close"/>
        </FindCharsInRange>
        <Preference><Print title="Translated print"><Item id="6601" name="Print numbers"/>
          <Item id="6616" name="FF pages"/><Item id="6708" name="Header"/>
          <Item id="6719" name="Footer"/></Print></Preference>
        <Window title="Translated windows"><Item id="1" name="Activate"/>
          <Item id="7002" name="Save tabs"/><Item id="7003" name="Close tabs"/><Item id="7004" name="Order tabs"/>
        </Window>
        <Run title="Translated run"><Item id="1903" name="Executable"/>
          <Item id="1" name="Run command"/><Item id="1904" name="Save command"/><Item id="2" name="Close run"/></Run>
        <MD5FromTextDlg title="Translated text MD5"><Item id="1932" name="Separate lines"/>
          <Item id="1934" name="Copy digest"/><Item id="2" name="Close digest"/></MD5FromTextDlg>
        <MD5FromFilesDlg title="Translated files MD5"><Item id="1922" name="Select source"/>
          <Item id="1924" name="Copy files"/><Item id="2" name="Close files"/></MD5FromFilesDlg>
      </Dialog>
      <MessageBox>
        <DoDeleteOrNot title="Translated delete" message="Delete &quot;$STR_REPLACE$&quot;?"/>
        <SessionFileInvalidError title="Translated session" message="Invalid session"/>
        <FullReadOnlySavingForbidden title="Translated forbidden" message="Saving is forbidden"/>
        <Example title="Count $INT_REPLACE$" message="File $STR_REPLACE$, count $INT_REPLACE$"/>
      </MessageBox>
      <MiscStrings>
        <common-error value="Translated error"/>
        <replace-in-open-docs-confirm-title value="Translated replace"/>
        <replace-in-open-docs-confirm-message value="Replace all documents?"/>
        <replace-in-open-docs-confirm-message value="Ignored duplicate"/>
      </MiscStrings>
      <WindowsDlg><ColumnName name="Document"/><ColumnPath name="Source path"/><ColumnType name="Syntax"/>
        <ColumnSize name="Bytes"/><ColumnDateTime name="Changed"/><MenuCopyName name="Copy names"/><MenuCopyPath name="Copy paths"/>
      </WindowsDlg>
      <DocList title="Translated documents"><ColumnName name="Document names"/><ColumnExt name="Suffix"/>
        <ColumnPath name="Document paths"/></DocList>
      <FunctionList title="Translated symbols"><PreferencesInitialSort name="Sort translated symbols"/></FunctionList>
      <AsciiInsertion title="Translated characters panel"><ColumnVal name="Decimal bytes"/>
        <ColumnHex name="Hex bytes"/><ColumnChar name="Character"/><ColumnHtmlName name="HTML entity"/>
        <ColumnHtmlNumber name="HTML decimal"/><ColumnHtmlHexNb name="HTML hexadecimal"/></AsciiInsertion>
    </Native-Langue></NotepadPlus>)XML";
    require(writeFileAtomic(path.u8string(),xml,error),"write original complete native language fixture");
    EditorSettings settings;
    require(readNppConfiguration(path.u8string(),settings,error) && nativeInterfaceRightToLeft(settings) &&
        !nativeEditorRightToLeft(settings) && dialogAttribute(settings,"Find","titleFind",{}) == "Translated find" &&
        nativeMiscString(settings,"replace-in-open-docs-confirm-message",{}) == "Replace all documents?",
        "native language combines independent sections and respects original first duplicate");
    const auto nativeSettings = root/"settings.nsp";
    require(saveSettings(nativeSettings.u8string(),settings),"persist complete language sections");
    EditorSettings restored;
    require(loadSettings(nativeSettings.u8string(),restored) && nativeInterfaceRightToLeft(restored) &&
        !nativeEditorRightToLeft(restored) && nativeMessage(restored,"DoDeleteOrNot","default","default").title == "Translated delete",
        "message, miscellaneous text, panel labels and both direction defaults survive restart");
    const std::string filename = "中文😀.txt";
    auto message = nativeMessage(settings,"Example","Default title","Default body",37,&filename);
    require(message.title == "Count 37" && message.body == "File 中文😀.txt, count 37" && message.rightToLeft,
        "original message placeholders and RTL direction use actual imported language");
    auto partial = settings; partial.dialogTranslations.at("MessageBox/Example").attributes["message"].clear();
    message = nativeMessage(partial,"Example","Default title","Default body",37,&filename);
    require(message.title == "Default title" && message.body == "Default body","partial message translation falls back as a pair");
    partial.dialogTranslations.at("MessageBox/Example").attributes["title"] = "0";
    partial.dialogTranslations.at("MessageBox/Example").attributes["message"] = "Body";
    require(nativeMessage(partial,"Example","default","default").title == "Translated error",
        "zero message title resolves through original common-error string");
    std::fprintf(stderr,"[native-language] actual auxiliary windows\n");
    TestHost host; App app(host); host.observer = &app; app.start();
    {
        SettingsDialog dialog(host.parent,settings,{{CmdDocumentMap,"Document map","Ctrl+Alt+M"}},"快捷键");
        auto *keys = dynamic_cast<wxListBox *>(dialog.FindWindowByName("shortcut_commands",&dialog));
        auto *assign = dialog.FindWindowByName("shortcut_apply",&dialog);
        wxNotebook *book = nullptr;
        for (auto *child : dialog.GetChildren()) if (auto *tabs = dynamic_cast<wxNotebook *>(child)) book = tabs;
        require(keys && keys->GetString(0).StartsWith("Translated document map") && assign &&
            assign->GetLabel() == "Assign translated shortcut" && book && book->GetSelection() == 9 &&
            book->GetPageText(9) == "Translated shortcuts",
            "actual shortcut page translates original command names and retains requested page and bindings");
        CustomLanguage candidate; candidate.name = "language"; candidate.extensions = "lang";
        candidate.keywordPrefixes[0] = true; candidate.pureLineComment = 2; candidate.decimalSeparator = 1;
        candidate.nesting[0] = 1;
        UdlRulesDialog rules(host.parent,candidate,settings);
        auto *prefix = dynamic_cast<wxCheckBox *>(rules.FindWindowByName("udl_prefix_0",&rules));
        auto *position = dynamic_cast<wxChoice *>(rules.FindWindowByName("udl_comment_position",&rules));
        auto *decimal = dynamic_cast<wxChoice *>(rules.FindWindowByName("udl_decimal_separator",&rules));
        auto *styles = dynamic_cast<wxChoice *>(rules.FindWindowByName("udl_styles",&rules));
        auto *nesting = dynamic_cast<wxCheckListBox *>(rules.FindWindowByName("udl_nesting",&rules));
        require(rules.GetTitle() == "Translated UDL" && rules.GetLayoutDirection() == wxLayout_RightToLeft &&
            prefix && prefix->GetLabel() == "Translated prefix" && prefix->GetValue() &&
            position && position->GetSelection() == 2 && position->GetString(2) == "Whitespace translated" &&
            decimal && decimal->GetSelection() == 1 && decimal->GetString(1) == "Comma translated" &&
            styles && styles->GetString(2) == "Translated first keywords" &&
            nesting && nesting->IsChecked(0) && nesting->GetString(0) == "First translated delimiter" &&
            rules.FindWindow(wxID_OK)->GetLabel() == "Accept styling",
            "actual advanced UDL window translates original fields, styles and nesting without changing rule values");
        InformationDialog information(host.parent,"diagnostics","keep diagnostic contents 中文",settings,"DebugInfo");
        auto *copy = information.FindWindowByName("information_copy",&information);
        require(information.GetTitle() == "Translated diagnostics" &&
            information.GetLayoutDirection() == wxLayout_RightToLeft && copy && copy->GetLabel() == "Copy diagnostics",
            "actual diagnostics window uses original resource title, copy action and direction");
        wxCommandEvent copyEvent(wxEVT_BUTTON,wxID_COPY); copy->GetEventHandler()->ProcessEvent(copyEvent);
        wxTextDataObject clipboard;
        require(wxTheClipboard->Open(),"open copied diagnostics clipboard");
        const bool copied = wxTheClipboard->GetData(clipboard); wxTheClipboard->Close();
        require(copied && clipboard.GetText() == "keep diagnostic contents 中文","translated diagnostics copy preserves full content");
    }
    {
        CharacterRangeRequest initial; initial.first = 99; initial.last = 127; initial.backwards = true;
        CharacterRangeDialog dialog(host.parent,initial,settings);
        auto *range = dynamic_cast<wxRadioBox *>(dialog.FindWindowByName("character_range",&dialog));
        auto *direction = dynamic_cast<wxRadioBox *>(dialog.FindWindowByName("character_direction",&dialog));
        require(range && direction && dialog.GetTitle() == "Translated characters" && range->GetString(2) == "Custom bytes" &&
            direction->GetString(0) == "Up" && dialog.request().first == 99 && dialog.request().backwards,
            "actual character dialog translates choices without changing custom range or direction");
    }
    {
        PrintSettings print; print.header.left = "Header 中文😀"; print.footer.right = "Footer 中文😀";
        PrintSettingsDialog dialog(host.parent,print,settings);
        auto *header = dynamic_cast<wxTextCtrl *>(dialog.FindWindowByName("print_header_0",&dialog));
        require(header && dialog.GetTitle() == "Translated print" && dialog.GetLayoutDirection() == wxLayout_RightToLeft,
            "actual print settings use translated title and interface direction");
#ifdef __WXOSX_COCOA__
        auto leftToRight = settings;
        leftToRight.dialogTranslations.at("@NativeLanguage").attributes["RTL"] = "no";
        PrintSettingsDialog reference(host.parent,print,leftToRight);
        const auto checkGeometry = [&] {
            require(dialog.GetClientSize() == reference.GetClientSize(),"compare identical print client dimensions");
            for (const auto *name : {"print_header_0","print_footer_2","print_line_numbers","print_form_feed"}) {
                auto *actual = dialog.FindWindowByName(name,&dialog);
                auto *original = reference.FindWindowByName(name,&reference);
                require(actual && original && actual->GetSize() == original->GetSize() &&
                    actual->GetPosition().x == dialog.GetClientSize().x-original->GetPosition().x-original->GetSize().x &&
                    actual->GetPosition().y == original->GetPosition().y,
                    "actual Cocoa print fields and option rows mirror LTR geometry exactly");
            }
        };
        checkGeometry();
        for (int i = 0;i < 5;++i) { dialog.Layout(); checkGeometry(); }
        const auto larger = dialog.GetSize()+wxSize(100,70);
        dialog.SetSize(larger); reference.SetSize(larger); dialog.Layout(); reference.Layout(); checkGeometry();
        dialog.SetLayoutDirection(wxLayout_LeftToRight);
        require(header->GetPosition() == reference.FindWindowByName("print_header_0",&reference)->GetPosition(),
            "actual Cocoa print layout restores original field position after RTL toggle");
        dialog.SetLayoutDirection(wxLayout_RightToLeft); checkGeometry();
#endif
        header->SetValue("Edited 中文😀");
        for (int i = 0;i < 30;++i) {
            const auto value = dialog.settings();
            require(value.header.left == "Edited 中文😀" && value.footer.right == "Footer 中文😀",
                "repeated print settings extraction owns complete Unicode input");
        }
    }
    {
        TextHashDialog dialog(host.parent,StreamArtifacts::Hash::Md5,{},settings);
        dialog.input->SetValue("abc"); dialog.update();
        const auto digest = dialog.output->GetValue();
        require(dialog.GetTitle() == "Translated text MD5" && dialog.perLine->GetLabel() == "Separate lines" &&
            digest == "900150983cd24fb0d6963f7d28e17f72","actual translated MD5 window keeps working hash generation");
        dialog.ConfigureLanguage({});
        require(dialog.input->GetValue() == "abc" && dialog.output->GetValue() == digest &&
            dialog.perLine->GetLabel() == "逐行生成","switching language preserves actual hash input and output");
        FileHashDialog files(host.parent,StreamArtifacts::Hash::Md5,settings);
        files.paths->ChangeValue("retained path"); files.output->ChangeValue("retained digest"); files.ConfigureLanguage({});
        require(files.paths->GetValue() == "retained path" && files.output->GetValue() == "retained digest",
            "file hash language changes preserve displayed source paths and results");
    }
    {
        WindowDocument document; document.id = 17; document.name = "sample"; document.path = "/sample";
        WindowManagerDialog dialog(host.parent,{document},17,[](int) {},[](const auto &) {},[](const auto &) {},
            [](const auto &) {},[](const auto &) {},settings);
        wxListCtrl *list = nullptr;
        for (auto *child : dialog.GetChildren()) if (auto *control = dynamic_cast<wxListCtrl *>(child)) list = control;
        wxListItem column; column.SetMask(wxLIST_MASK_TEXT);
        require(list && dialog.GetTitle() == "Translated windows" && list->GetColumn(0,column) &&
            column.GetText() == "Document" && list->GetItemData(0) == 17,
            "actual windows dialog translates columns while retaining document identity");
    }
    std::fprintf(stderr,"[native-language] current documents, new defaults, confirmations and restart\n");
    const auto mainState = root/"main-state";
    {
        fs::create_directories(mainState);
        MainFrame frame(mainState.u8string()); frame.Show();
        const auto originalDoc = frame.app_.activeDocument(); auto *views = frame.docs_.at(originalDoc);
        views->primary()->send(SCI_SETBIDIRECTIONAL,SC_BIDIRECTIONAL_R2L);
        views->secondary()->send(SCI_SETBIDIRECTIONAL,SC_BIDIRECTIONAL_L2R);
        const auto diskPath = root/"directions.txt";
        require(writeFileAtomic(diskPath.u8string(),"a\n"+std::string(70000,'x'),error),
            "write actual paged direction source");
        auto *disk = frame.OpenDiskEditor(diskPath.u8string(),false);
        awaitDiskEditorFrame(*disk);
        disk->views()->primary()->send(SCI_SETBIDIRECTIONAL,SC_BIDIRECTIONAL_L2R);
        disk->views()->secondary()->send(SCI_SETBIDIRECTIONAL,SC_BIDIRECTIONAL_R2L);
        NppImportReport report;
        require(frame.importNppConfiguration(path.u8string(),report,error) && frame.GetLayoutDirection() == wxLayout_RightToLeft &&
            views->primary()->send(SCI_GETBIDIRECTIONAL) == SC_BIDIRECTIONAL_R2L &&
            views->secondary()->send(SCI_GETBIDIRECTIONAL) == SC_BIDIRECTIONAL_L2R &&
            disk->views()->primary()->send(SCI_GETBIDIRECTIONAL) == SC_BIDIRECTIONAL_L2R &&
            disk->views()->secondary()->send(SCI_GETBIDIRECTIONAL) == SC_BIDIRECTIONAL_R2L,
            "actual RTL language import preserves existing ordinary and paged per-view directions");
        auto *documents = frame.workspace_->documentList();
        wxListItem column; column.SetMask(wxLIST_MASK_TEXT);
        auto *sort = dynamic_cast<wxCheckBox *>(wxWindow::FindWindowByName("sort_function_list",frame.workspace_->functionPanel()));
        require(documents->GetColumn(0,column) && column.GetText() == "Document names" &&
            sort && sort->GetLabel() == "Sort translated symbols" &&
            frame.characterPanel_->table()->GetColLabelValue(0) == "Decimal bytes",
            "actual document, symbol and character panels use original panel language keys");
        const auto character = frame.characterPanel_->table()->GetCellValue(65,2);
        frame.characterPanel_->ConfigureLanguage({});
        require(frame.characterPanel_->table()->GetColLabelValue(0) == "十进制" &&
            frame.characterPanel_->table()->GetCellValue(65,2) == character,
            "character panel language fallback preserves all actual data cells");
        frame.characterPanel_->ConfigureLanguage(frame.app_.settings());
        require(frame.projectManager_.GetPane(frame.customLanguages_).caption == "Translated UDL" &&
            frame.customLanguages_->FindWindowByName("udl_ignore_case",frame.customLanguages_)->GetLabel() == "Ignore translated case" &&
            frame.customLanguages_->FindWindowByName("udl_advanced",frame.customLanguages_)->GetLabel() == "Translated styling" &&
            frame.customLanguages_->FindWindowByName("udl_action_新建",frame.customLanguages_)->GetLabel() == "New translated language",
            "actual UDL pane, actions and labels follow runtime language import");
        const auto retained = frame.customLanguages_->FindWindowByName("udl_field_2",frame.customLanguages_);
        const auto value = static_cast<wxTextCtrl *>(retained)->GetValue();
        frame.customLanguages_->ConfigureLanguage({});
        require(frame.customLanguages_->FindWindowByName("udl_ignore_case",frame.customLanguages_)->GetLabel() == "关键字忽略 ASCII 大小写" &&
            static_cast<wxTextCtrl *>(retained)->GetValue() == value,"UDL language fallback preserves actual rule text");
        frame.customLanguages_->ConfigureLanguage(frame.app_.settings());
        {
            struct DiagnosticsHook final : wxModalDialogHook {
                int enters = 0;
                int Enter(wxDialog *dialog) override {
                    auto *info = dynamic_cast<InformationDialog *>(dialog);
                    require(info && info->GetTitle() == "Translated diagnostics" &&
                        info->FindWindow(wxID_COPY)->GetLabel() == "Copy diagnostics" &&
                        static_cast<wxTextCtrl *>(info->FindWindowByName("information_text",info))->GetValue().Contains("NotepadSharp"),
                        "actual diagnostics menu generates content in translated window");
                    ++enters; return wxID_CANCEL;
                }
            } diagnostics;
            diagnostics.Register(); wxCommandEvent event(wxEVT_MENU,CmdDebugInfo); frame.OnMenu(event);
            require(diagnostics.enters == 1,"actual diagnostics menu was exercised");
        }
        frame.app_.onCommand(CmdNew);
        auto *fresh = frame.docs_.at(frame.app_.activeDocument());
        require(fresh->primary()->send(SCI_GETBIDIRECTIONAL) == SC_BIDIRECTIONAL_DISABLED &&
            fresh->secondary()->send(SCI_GETBIDIRECTIONAL) == SC_BIDIRECTIONAL_DISABLED,
            "new document respects explicit editZoneRTL=no independently of interface RTL");
        auto implicit = frame.app_.settings(); implicit.dialogTranslations.at("@NativeLanguage").attributes.erase("editZoneRTL");
        require(frame.app_.setSettings(implicit),"apply original implicit edit zone direction");
        frame.app_.onCommand(CmdNew); fresh = frame.docs_.at(frame.app_.activeDocument());
        require(fresh->primary()->send(SCI_GETBIDIRECTIONAL) == SC_BIDIRECTIONAL_R2L &&
            fresh->secondary()->send(SCI_GETBIDIRECTIONAL) == SC_BIDIRECTIONAL_R2L,
            "new document defaults RTL when RTL=yes omits editZoneRTL");
        struct MessageHook final : wxModalDialogHook {
            std::string title,body; int action = wxID_CANCEL; int enters = 0;
            int Enter(wxDialog *dialog) override {
                auto *message = dynamic_cast<wxMessageDialog *>(dialog);
                require(message != nullptr && message->GetTitle() == wxString::FromUTF8(title) &&
                    message->GetMessage() == wxString::FromUTF8(body),"actual native confirmation uses correct original title and body");
                ++enters; return action;
            }
        } hook;
        hook.Register(); hook.title = "Translated delete"; hook.body = "Delete \"中文😀.txt\"?";
        require(!frame.askDeleteFile(filename),"translated delete cancel preserves action result");
        hook.action = wxID_OK; require(frame.askDeleteFile(filename),"translated delete confirmation retains actionable OK");
        hook.title = "Translated replace"; hook.body = "Replace all documents?"; hook.action = wxID_CANCEL;
        require(!frame.confirmReplaceAllOpen(),"translated all-open replace retains cancel default and behavior");
        hook.title = "Translated session"; hook.body = "Invalid session"; hook.action = wxID_OK;
        frame.alertMessage(nativeMessage(frame.app_.settings(),"SessionFileInvalidError","default","default"));
        require(hook.enters == 4,"all four actual message windows were observed"); hook.Unregister();
        auto ltr = frame.app_.settings(); ltr.dialogTranslations.at("@NativeLanguage").attributes["RTL"] = "no";
        require(frame.app_.setSettings(ltr) && frame.GetLayoutDirection() == wxLayout_LeftToRight &&
            fresh->primary()->send(SCI_GETBIDIRECTIONAL) == SC_BIDIRECTIONAL_R2L,
            "switching interface back to LTR retains existing document direction");
        frame.app_.checkpoint();
    }
    {
        MainFrame restarted(mainState.u8string()); restarted.Show();
        require(restarted.app_.settings().dialogTranslations.count("Panels/AsciiInsertion") &&
            restarted.characterPanel_->table()->GetColLabelValue(0) == "Decimal bytes" &&
            nativeMessage(restarted.app_.settings(),"SessionFileInvalidError","default","default").title == "Translated session",
            "actual main window restart restores persisted panel and message translations");
    }
    std::fprintf(stderr,"[native-language] passed\n");
}
