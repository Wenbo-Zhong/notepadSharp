#pragma once
#include "InformationDialog.h"
#include "PrintSettingsDialog.h"
#include "NativeLanguage.h"
#include "NativeMessageDialog.h"
#include "SearchResultLanguageTests.h"
#include "ToolsDialog.h"
#include "OwnWindowLanguageTests.h"
#include <wx/modalhook.h>

#ifdef __WXOSX_COCOA__
void runNativeMessageCocoaTests();
#endif

inline void runNativeLanguageTests(const std::filesystem::path &temp) {
#ifdef __WXOSX_COCOA__
    runNativeMessageCocoaTests();
#endif
    namespace fs = std::filesystem;
    const auto root = temp/"native-language"; fs::create_directories(root);
    std::string error,bytes;
    const auto path = root/"nativeLang.xml";
    const std::string xml = R"XML(<NotepadPlus><Native-Langue name="Native acceptance" RTL="yes" editZoneRTL="no">
      <Menu><Main><Commands>
        <Item id="41002" name="&amp;Open &amp;&amp; files(&amp;O)..."/>
        <Item id="41008" name="Translated save as..."/>
        <Item id="41015" name="Translated save copy..."/>
        <Item id="41012" name="Translated load session..."/>
        <Item id="41013" name="Translated save session..."/>
        <Item id="42002" name="Translated raw copy"/>
        <Item id="42007" name="Translated select all"/>
      </Commands></Main></Menu>
      <Dialog>
        <Find titleFind="Translated find"/>
        <DoSaveOrNot title="Translated document save">
          <Item id="1761" name="Save changes in $STR_REPLACE$?"/>
          <Item id="6" name="Save translated"/>
          <Item id="7" name="Discard translated"/>
          <Item id="2" name="Cancel translated"/>
        </DoSaveOrNot>
        <EncodingChoice reloadTitle="Translated decode" convertTitle="Translated encode"
          reloadMessage="Translated decode explanation" convertMessage="Translated encode explanation"/>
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
        <DoReloadOrNot title="Translated reload" message="Reload $STR_REPLACE$?"/>
        <DoReloadOrNotAndLooseChange title="Translated dirty reload" message="Lose changes in $STR_REPLACE$?"/>
        <DocReloadWarning title="Translated explicit reload" message="Discard changes and reload?"/>
        <SaveCurrentModifWarning title="Translated save charset" message="Save current charset changes?"/>
        <LoseUndoAbilityWarning title="Translated lose undo" message="Lose saved undo history?"/>
        <FileInaccessibleUserSession title="Translated missing manual" message="Keep placeholders for $STR_REPLACE$?"/>
        <FileInaccessibleDefaultSessionXml title="Translated missing automatic" message="Keep previous placeholders?"/>
        <ConfirmOverwriteExternal title="Translated overwrite" message="Overwrite $STR_REPLACE$?"/>
        <DoCloseOrNot title="Translated missing file" message="Keep contents of $STR_REPLACE$?"/>
        <ColumnModeTip title="Translated column mode" message="Use translated column selections"/>
        <ProjectPanelRemoveFolderFromProject title="Translated remove subtree" message="Translated remove descendants?"/>
        <ProjectPanelRemoveFileFromProject title="Translated remove reference" message="Translated remove file reference?"/>
        <PrintError title="0" message="Translated printer document error"/>
        <UDLRemoveCurrentLang title="Translated UDL removal" message="Remove translated language?"/>
        <Example title="Count $INT_REPLACE$" message="File $STR_REPLACE$, count $INT_REPLACE$"/>
      </MessageBox>
      <MiscStrings>
        <common-error value="Translated error"/>
        <find-in-files-select-folder value="Translated search directory"/>
        <find-result-caption value="Translated results"/>
        <find-result-line-prefix value="Translated line"/>
        <find-result-hits value="($INT_REPLACE$ translated hits)"/>
        <finder-copy value="Translated copy lines"/>
        <finder-copy-selected-paths value="Translated copy paths"/>
        <finder-clear-all value="Translated clear results"/>
        <finder-find-in-finder value="Translated nested find"/>
        <finder-close-this value="Translated close results"/>
        <finder-collapse-all value="Translated fold all"/>
        <finder-uncollapse-all value="Translated unfold all"/>
        <finder-open-selected-paths value="Translated open paths"/>
        <finder-purge-for-every-search value="Translated purge"/>
        <finder-wrap-long-lines value="Translated wrap"/>
        <two-find-buttons-tip value="Translated two buttons"/>
        <shift-change-direction-tip value="Translated opposite direction"/>
        <find-in-files-filter-tip value="Translated filter examples"/>
        <replace-in-open-docs-confirm-title value="Translated replace"/>
        <replace-in-open-docs-confirm-message value="Replace all documents?"/>
        <replace-in-open-docs-confirm-message value="Ignored duplicate"/>
      </MiscStrings>
      <WindowsDlg><ColumnName name="Document"/><ColumnPath name="Source path"/><ColumnType name="Syntax"/>
        <ColumnSize name="Bytes"/><ColumnDateTime name="Changed"/><MenuCopyName name="Copy names"/><MenuCopyPath name="Copy paths"/>
      </WindowsDlg>
      <FolderAsWorkspace><SelectFolderFromBrowserString name="Translated workspace directory"/>
        <Menu><Item id="3511" name="Translated remove sidebar directory"/><Item id="3513" name="Translated add sidebar directory"/>
          <Item id="3517" name="Translated sidebar file search"/></Menu>
      </FolderAsWorkspace>
      <ProjectManager>
        <PanelTitle name="Translated projects"/><WorkspaceRootName name="Translated workspace root"/>
        <NewProjectName name="Translated new project name"/><NewFolderName name="Translated new folder name"/>
        <Menus><Entries><Item id="0" name="Translated workspace menu"/><Item id="1" name="Translated edit menu"/></Entries>
          <WorkspaceMenu><Item id="3121" name="Translated new project"/><Item id="3123" name="Translated open workspace"/>
            <Item id="3125" name="Translated save workspace"/><Item id="3128" name="Translated project search"/></WorkspaceMenu>
          <ProjectMenu><Item id="3111" name="Translated project rename"/><Item id="3112" name="Translated add folder"/>
            <Item id="3113" name="Translated add files"/><Item id="3114" name="Translated remove project"/></ProjectMenu>
          <FolderMenu><Item id="3111" name="Translated folder rename"/><Item id="3112" name="Translated add nested folder"/>
            <Item id="3113" name="Translated nested files"/><Item id="3114" name="Translated remove folder"/>
            <Item id="3118" name="Translated folder up"/><Item id="3119" name="Translated folder down"/></FolderMenu>
          <FileMenu><Item id="3111" name="Translated file rename"/><Item id="3115" name="Translated remove file"/>
            <Item id="3118" name="Translated file up"/><Item id="3119" name="Translated file down"/></FileMenu>
        </Menus>
      </ProjectManager>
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
    require(nativeCommandString(settings,CmdOpen,"fallback") == "Open & files" &&
        nativeCommandString(settings,CmdSaveCopy,"fallback") == "Translated save copy",
        "file window titles follow original menu purification including escaped ampersands and CJK mnemonics");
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
    runSearchResultLanguageTests(host.parent,settings);
    runOwnWindowLanguageTests(temp,settings);
    {
        struct PrinterHook final : wxModalDialogHook {
            int count=0;
            int Enter(wxDialog *dialog) override {
                auto *message=dynamic_cast<wxMessageDialog *>(dialog);
                require(message && message->GetTitle()=="Translated error" &&
                    message->GetMessage()=="Translated printer document error" &&
                    message->GetLayoutDirection()==wxLayout_RightToLeft,
                    "printer error uses original message, common-error title and actual RTL dialog");
                ++count; return wxID_OK;
            }
        } hook;
        hook.Register(); require(showNativePrintError(host.parent,restored)==wxID_OK && hook.count==1,
            "the shared original printer error dialog returns its actual dismissal"); hook.Unregister();
    }
    {
        SettingsDialog dialog(host.parent,settings,{{CmdDocumentMap,"Document map","Ctrl+Alt+M"}},"快捷键");
        auto *keys = dynamic_cast<wxListBox *>(dialog.FindWindowByName("shortcut_commands",&dialog));
        auto *assign = dialog.FindWindowByName("shortcut_apply",&dialog);
        wxBookCtrlBase *book = nullptr;
        for (auto *child : dialog.GetChildren()) if (auto *tabs = dynamic_cast<wxBookCtrlBase *>(child)) book = tabs;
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
        {
            struct ValidationHook final : wxModalDialogHook {
                wxString title,body;
                wxLayoutDirection direction=wxLayout_RightToLeft;
                int count=0,answer=wxID_OK;
                int Enter(wxDialog *dialog) override {
                    auto *notice=dynamic_cast<NativeMessageDialog *>(dialog);
                    require(notice && notice->GetTitle()==title && notice->GetMessage()==body &&
                        notice->GetLayoutDirection()==direction,
                        "application-specific validation uses the same native dialog, text and current interface direction");
                    ++count; return answer;
                }
            } validation;
            validation.Register();
            auto *delimiter=dynamic_cast<wxTextCtrl *>(dialog.FindWindow("delimiter_open"));
            require(delimiter!=nullptr,"actual settings window exposes its delimiter field");
            const auto originalDelimiter=delimiter->GetValue(); delimiter->Clear();
            validation.title="设置"; validation.body="分隔符需要一个字符，字符值应在 1–255 范围内。";
            wxCommandEvent accept(wxEVT_BUTTON,wxID_OK); dialog.GetEventHandler()->ProcessEvent(accept);
            require(validation.count==1 && delimiter->GetValue().empty(),
                "invalid settings remain open with the original draft after the actual RTL warning");
            delimiter->SetValue(originalDelimiter);
            auto *foreground=dynamic_cast<wxTextCtrl *>(rules.FindWindow("前景 RGB（- 使用默认设置）"));
            require(foreground!=nullptr,"actual UDL rules window exposes its RGB field");
            const auto originalForeground=foreground->GetValue(); foreground->SetValue("invalid");
            validation.title="自定义语言"; validation.body="色值须为六位 RGB 或 -。";
            rules.GetEventHandler()->ProcessEvent(accept);
            require(validation.count==2 && foreground->GetValue()=="invalid",
                "invalid UDL style keeps the original draft and shows its actual native RTL error");
            foreground->SetValue(originalForeground);
            bool persisted=false;
            ToolsDialog tools(host.parent,{}, {},[&](const auto &) { persisted=true; return true; },{}, {},settings);
            auto *save=tools.FindWindow("tools_save");
            require(save!=nullptr,"actual tools window exposes its save action");
            validation.title="外部工具";
            validation.body="请填写名称，并选择程序路径加参数或原版命令行。配置须在设置的资源预算内。";
            wxCommandEvent saveTool(wxEVT_BUTTON,save->GetId()); save->GetEventHandler()->ProcessEvent(saveTool);
            require(validation.count==3 && !persisted,"invalid actual tools save displays RTL validation without publishing configuration");
            validation.title="Local notice"; validation.body="Retained body"; validation.direction=wxLayout_LeftToRight;
            require(showInterfaceMessage(nullptr,validation.body,validation.title)==wxID_OK && validation.count==4,
                "a parentless application message uses left-to-right and preserves its dismissal result");
            validation.Unregister();
        }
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
        SearchFrame dialog(host.parent);
        SearchHistory history; history.twoButtons=true; history.regexBackward=true;
        dialog.SetHistory(history); dialog.ConfigureLanguage(settings);
        auto *two=dynamic_cast<wxCheckBox *>(dialog.FindWindow("search_two_buttons"));
        auto *find=dynamic_cast<wxTextEntry *>(dialog.FindWindow("search_find"));
        auto *replace=dynamic_cast<wxTextEntry *>(dialog.FindWindow("search_replace"));
        auto *include=dynamic_cast<wxTextEntry *>(dialog.FindWindow("search_include"));
        auto *next=dialog.FindWindow(1);
        require(two && find && replace && two->GetLabel()=="Translated two buttons" &&
            two->GetToolTipText()=="Translated two buttons" && two->GetValue() &&
            dialog.history().twoButtons && dialog.history().regexBackward,
            "actual find two-button mode uses the original miscellaneous text and tooltip while retaining history");
        require(include && next && next->GetToolTipText()=="Translated opposite direction" &&
            dialog.FindWindow("search_include")->GetToolTipText()=="Translated filter examples",
            "actual find and filter controls expose the original localized keyboard and wildcard guidance");
        find->SetValue("Retained query 中文😀"); replace->SetValue("Retained replacement");
        include->SetValue("*.cpp !*.exe");
        dialog.ConfigureLanguage({});
        require(two->GetLabel()=="分别显示向上/向下查找" && two->GetToolTipText()=="2 find buttons mode" &&
            two->GetValue() && find->GetValue()=="Retained query 中文😀" && replace->GetValue()=="Retained replacement" &&
            dialog.history().twoButtons && dialog.history().regexBackward,
            "clearing find language restores defaults and preserves input and the selected two-button mode");
        require(next->GetToolTipText()=="按 Shift+Enter 反向查找。" &&
            include->GetValue()=="*.cpp !*.exe",
            "clearing original find guidance preserves the edited filter expression");
        dialog.ConfigureLanguage(settings);
        require(two->GetLabel()=="Translated two buttons" && two->GetToolTipText()=="Translated two buttons" &&
            find->GetValue()=="Retained query 中文😀" && two->GetValue(),
            "reapplying the original find tooltip translation keeps the live input and checkbox");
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
        frame.timer_.Stop();
        struct FailedWindow {
            MainFrame &frame; int exceptions = std::uncaught_exceptions();
            ~FailedWindow() { if (std::uncaught_exceptions() > exceptions) frame.closing_ = true; }
        } failedWindow{frame};
        MarkdownPreview preview(&frame,"live language.md",[](std::string &text,std::string &) {
            text="# Retained live preview\n\nRetained body 中文😀"; return true;
        });
        preview.Show(); preview.Layout();
        const auto previewHtml=preview.exportHtml();
        wxButton *previewRefresh=nullptr,*previewSave=nullptr;
        for (auto *child : preview.GetChildren())
            if (auto *button=dynamic_cast<wxButton *>(child)) {
                if (button->GetLabel()=="刷新") previewRefresh=button;
                if (button->GetLabel()=="导出 HTML") previewSave=button;
            }
        require(previewRefresh && previewSave && previewRefresh->GetScreenPosition().x<previewSave->GetScreenPosition().x,
            "actual live preview initially follows the main window's LTR interface");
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
        for (auto *panel : frame.projectPanels_) {
            require(panel->model().addProject("User project 中文",error) &&
                panel->model().addFolder(0,SIZE_MAX,"User folder 中文",error) &&
                panel->model().addFile(0,0,diskPath.u8string(),error),"prepare user project tree before switching language");
            panel->updated(true);
            auto *tree = panel->tree(); wxTreeItemIdValue cookie;
            const auto project = tree->GetFirstChild(tree->GetRootItem(),cookie);
            const auto folder = tree->GetFirstChild(project,cookie);
            const auto file = tree->GetFirstChild(folder,cookie);
            tree->Expand(project); tree->Expand(folder); tree->SelectItem(file);
        }
        NppImportReport report;
        require(frame.importNppConfiguration(path.u8string(),report,error) && frame.GetLayoutDirection() == wxLayout_RightToLeft &&
            views->primary()->send(SCI_GETBIDIRECTIONAL) == SC_BIDIRECTIONAL_R2L &&
            views->secondary()->send(SCI_GETBIDIRECTIONAL) == SC_BIDIRECTIONAL_L2R &&
            disk->views()->primary()->send(SCI_GETBIDIRECTIONAL) == SC_BIDIRECTIONAL_L2R &&
            disk->views()->secondary()->send(SCI_GETBIDIRECTIONAL) == SC_BIDIRECTIONAL_R2L,
            "actual RTL language import preserves existing ordinary and paged per-view directions");
        require(preview.GetLayoutDirection()==wxLayout_RightToLeft &&
            previewRefresh->GetScreenPosition().x>previewSave->GetScreenPosition().x && preview.exportHtml()==previewHtml,
            "actual language import immediately lays out the open preview in RTL while retaining rendered content");
        for (size_t n = 0;n < 3;++n) {
            auto *panel = frame.projectPanels_[n]; auto *tree = panel->tree(); wxTreeItemIdValue cookie;
            const auto project = tree->GetFirstChild(tree->GetRootItem(),cookie);
            const auto folder = tree->GetFirstChild(project,cookie);
            const auto file = tree->GetFirstChild(folder,cookie);
            require(tree->GetItemText(tree->GetRootItem()) == "Translated workspace root" &&
                tree->GetItemText(project) == "User project 中文" && tree->GetItemText(folder) == "User folder 中文" &&
                tree->GetItemText(file) == "directions.txt" && tree->GetCount() == 4 &&
                tree->IsExpanded(project) && tree->IsExpanded(folder) && tree->GetSelection() == file &&
                panel->GetLayoutDirection() == wxLayout_RightToLeft &&
                frame.projectManager_.GetPane(panel).caption == wxString::Format("Translated projects %zu",n+1) &&
                panel->FindWindowByName("project_manage",panel)->GetLabel() ==
                    "Translated workspace menu / Translated edit menu…",
                "all three project panels translate original fields without rebuilding selected expanded user nodes");
            wxMenu fileMenu; panel->buildMenu(fileMenu);
            require(fileMenu.FindItem(CmdProjectRemoveNode)->GetItemLabel() == "Translated remove file" &&
                fileMenu.FindItem(CmdProjectMoveUp)->GetItemLabel() == "Translated file up" &&
                fileMenu.FindItem(CmdWorkspaceSave)->GetItemLabel() == "Translated save workspace" &&
                fileMenu.FindItem(CmdFindInProject)->GetItemLabel() == "Translated project search",
                "actual project menu builder resolves original file and workspace resource IDs");
            tree->SelectItem(folder);
            wxMenu folderMenu; panel->buildMenu(folderMenu);
            require(folderMenu.FindItem(CmdProjectRenameNode)->GetItemLabel() == "Translated folder rename" &&
                folderMenu.FindItem(CmdProjectRemoveNode)->GetItemLabel() == "Translated remove folder" &&
                folderMenu.FindItem(CmdProjectAddFolder)->GetItemLabel() == "Translated add nested folder",
                "project folder menu uses its own translated scope");
            panel->ConfigureLanguage({});
            require(tree->GetItemText(tree->GetRootItem()) == "工作区" && tree->GetSelection() == folder &&
                tree->IsExpanded(folder) && panel->model().projects()[0].nodes.size() == 2,
                "clearing project language restores defaults and preserves user state");
            panel->ConfigureLanguage(frame.app_.settings()); tree->SelectItem(file);
        }
        {
            struct NumberHook final : wxModalDialogHook {
                int count=0,answer=wxID_OK;
                int Enter(wxDialog *dialog) override {
                    auto *number=dynamic_cast<wxNumberEntryDialog *>(dialog);
                    require(number && number->GetTitle()=="Numbers" && number->GetValue()==7 &&
                        number->GetLayoutDirection()==wxLayout_RightToLeft,
                        "actual numeric main-window prompt retains its value and interface direction");
                    ++count; return answer;
                }
            } hook;
            hook.Register();
            require(frame.promptNumber("Numbers",7,20)==7,"actual RTL numeric confirmation returns the initial value");
            hook.answer=wxID_CANCEL;
            require(frame.promptNumber("Numbers",7,20)==0 && hook.count==2,
                "actual numeric cancellation keeps the original cancellation result");
            hook.Unregister();
        }
        {
            class ProjectPrompt final : public wxModalDialogHook {
            public:
                int count = 0;
                int Enter(wxDialog *dialog) override {
                    auto *input = dynamic_cast<wxTextEntryDialog *>(dialog);
                    require(input && input->GetLayoutDirection() == wxLayout_RightToLeft &&
                        input->GetTitle() == (count ? "Translated add nested folder" : "Translated new project"),
                        "actual project menu opens a translated RTL name prompt");
                    bool label = false;
                    for (auto *child : input->GetChildren())
                        if (auto *text = dynamic_cast<wxStaticText *>(child))
                            label |= text->GetLabel() == (count ? "Translated new folder name" : "Translated new project name");
                    require(label,"project prompt uses original NewProjectName or NewFolderName");
                    input->SetValue(count++ ? "Created folder 中文" : "Created project 中文");
                    return wxID_OK;
                }
            } prompt;
            frame.activeProjectPanel_ = 0;
            prompt.Register();
            wxCommandEvent createProject(wxEVT_MENU,CmdProjectNew); frame.GetEventHandler()->ProcessEvent(createProject);
            auto *panel = frame.projectPanels_[0]; auto *tree = panel->tree(); wxTreeItemIdValue cookie;
            const auto project = tree->GetFirstChild(tree->GetRootItem(),cookie);
            const auto folder = tree->GetFirstChild(project,cookie); tree->SelectItem(folder);
            wxCommandEvent createFolder(wxEVT_MENU,CmdProjectAddFolder); frame.GetEventHandler()->ProcessEvent(createFolder);
            prompt.Unregister();
            require(prompt.count == 2 && panel->model().projects().back().name == "Created project 中文" &&
                panel->model().projects()[0].nodes.back().name == "Created folder 中文" &&
                panel->model().projects()[0].nodes.back().parent == 0,
                "translated project and folder prompts create actual user nodes at the selected parent");
        }
        {
            class ProjectRemoval final : public wxModalDialogHook {
            public:
                int count = 0,answer = wxID_NO;
                bool file = true;
                int Enter(wxDialog *dialog) override {
                    auto *question = dynamic_cast<wxMessageDialog *>(dialog);
                    require(question && question->GetLayoutDirection() == wxLayout_RightToLeft &&
                        question->GetCaption() == (file ? "Translated remove reference" : "Translated remove subtree") &&
                        question->GetMessage() == (file ? "Translated remove file reference?" : "Translated remove descendants?"),
                        "project removal opens the actual original translated message for the selected node type");
                    ++count; return answer;
                }
            } removal;
            auto *panel = frame.projectPanels_[0]; auto *tree = panel->tree();
            frame.activeProjectPanel_ = 0;
            const auto select = [&](bool file) {
                wxTreeItemIdValue cookie;
                const auto project = tree->GetFirstChild(tree->GetRootItem(),cookie);
                const auto folder = tree->GetFirstChild(project,cookie);
                tree->SelectItem(file ? tree->GetFirstChild(folder,cookie) : folder);
                return project;
            };
            const auto removeNode = [&] {
                wxCommandEvent event(wxEVT_MENU,CmdProjectRemoveNode); frame.GetEventHandler()->ProcessEvent(event);
            };
            removal.Register(); select(true); removeNode();
            require(panel->model().projects()[0].nodes.size() == 3,"rejecting file removal keeps the selected project reference");
            removal.file = false; select(false); removeNode();
            require(panel->model().projects()[0].nodes.size() == 3,"rejecting subtree removal keeps all descendants");
            removal.answer = wxID_YES; removal.file = true; select(true); removeNode();
            require(panel->model().projects()[0].nodes.size() == 2 && fs::exists(diskPath),
                "accepting file reference removal preserves the real source file");
            removal.file = false; select(false); removeNode();
            require(panel->model().projects()[0].nodes.empty() && fs::exists(diskPath),
                "accepting folder removal removes descendants without deleting their real source");
            require(panel->model().addFolder(0,SIZE_MAX,"Empty folder",error),"create an empty project folder");
            panel->updated(true); select(false); removeNode();
            require(panel->model().projects()[0].nodes.empty() && removal.count == 4,
                "original empty-folder removal does not open a confirmation");
            require(panel->model().addFile(0,SIZE_MAX,diskPath.u8string(),error),"add a file to the project being removed");
            panel->updated(true);
            wxTreeItemIdValue cookie;
            auto project = tree->GetFirstChild(tree->GetRootItem(),cookie); tree->SelectItem(project);
            removal.answer = wxID_NO;
            wxCommandEvent removeProject(wxEVT_MENU,CmdProjectRemove); frame.GetEventHandler()->ProcessEvent(removeProject);
            require(panel->model().projects().size() == 2,"rejecting project removal keeps the project with its descendants");
            removal.answer = wxID_YES; frame.GetEventHandler()->ProcessEvent(removeProject); removal.Unregister();
            require(removal.count == 6 && panel->model().projects().size() == 1 &&
                panel->model().projects()[0].name == "Created project 中文" && fs::exists(diskPath),
                "accepting project removal preserves the other project and all real files");
        }
        {
            const auto first = root/"sidebar-first",second = root/"sidebar-second",added = root/"sidebar-added";
            for (const auto &directory : {first,second,added}) fs::create_directories(directory);
            frame.workspace_->setFolder(first.u8string());
            require(frame.workspace_->addProject("Sidebar second") && frame.workspace_->addRoot(1,second.u8string()),
                "prepare two sidebar projects with independent directories");
            auto *other = frame.projectPanels_[2];
            require(other->model().addProject("Other panel second",error) &&
                other->model().addProject("Other panel third",error),"prepare a project panel with a different index range");
            other->updated(true);
            wxTreeItemIdValue cookie;
            auto *otherTree = other->tree();
            const auto otherFirst = otherTree->GetFirstChild(otherTree->GetRootItem(),cookie);
            otherTree->SelectItem(otherTree->GetNextSibling(otherTree->GetNextSibling(otherFirst)));
            frame.activeProjectPanel_ = 2;
            auto *tree = frame.workspace_->tree();
            const auto selectProject = [&](size_t index,bool directory = false,size_t rootIndex = 0) {
                wxTreeItemIdValue cookie;
                auto item = tree->GetFirstChild(tree->GetRootItem(),cookie);
                while (index--) item = tree->GetNextSibling(item);
                if (directory) {
                    item = tree->GetFirstChild(item,cookie);
                    while (rootIndex--) item = tree->GetNextSibling(item);
                }
                tree->SelectItem(item);
            };
            class SidebarPrompt final : public wxModalDialogHook {
            public:
                std::string directory,value,initial;
                int count = 0;
                int Enter(wxDialog *dialog) override {
                    ++count;
                    if (auto *folders = dynamic_cast<wxDirDialog *>(dialog)) {
                        folders->SetPath(wxString::FromUTF8(directory)); return wxID_OK;
                    }
                    auto *name = dynamic_cast<wxTextEntryDialog *>(dialog);
                    require(name && (initial.empty() || name->GetValue() == wxString::FromUTF8(initial)),
                        "sidebar rename reads the selected sidebar name rather than the other panel");
                    name->SetValue(wxString::FromUTF8(value)); return wxID_OK;
                }
            } prompt;
            prompt.directory = added.u8string(); prompt.Register();
            selectProject(0); frame.workspace_->dispatchProjectCommand(CmdProjectAddRoot);
            require(frame.workspace_->workspace().projects()[0].roots.size() == 2 &&
                frame.workspace_->workspace().projects()[1].roots.size() == 1 &&
                other->workspace().projects().size() == 3 && other->selectedProject() == 2,
                "actual sidebar directory command uses its own selected project while the other panel has a larger index");
            selectProject(0,true,1); frame.workspace_->dispatchProjectCommand(CmdProjectRemoveRoot);
            require(frame.workspace_->workspace().projects()[0].roots.size() == 1 &&
                fs::exists(added) && other->selectedProject() == 2,
                "sidebar directory removal preserves directories and the unrelated panel selection");
            selectProject(1); prompt.initial = "Sidebar second"; prompt.value = "Sidebar renamed";
            frame.workspace_->dispatchProjectCommand(CmdProjectRename);
            require(frame.workspace_->workspace().projects()[1].name == "Sidebar renamed" &&
                other->workspace().projects()[2].name == "Other panel third",
                "sidebar rename changes only the selected sidebar project");
            prompt.initial.clear(); prompt.value = "Sidebar created";
            frame.workspace_->dispatchProjectCommand(CmdProjectNew); prompt.Unregister();
            require(prompt.count == 3 && frame.workspace_->workspace().projects().size() == 3 &&
                frame.workspace_->workspace().projects()[2].name == "Sidebar created" &&
                other->workspace().projects().size() == 3,
                "sidebar new-project command preserves the independent project panel");
            selectProject(2); frame.workspace_->dispatchProjectCommand(CmdProjectRemove);
            require(frame.workspace_->workspace().projects().size() == 2 &&
                other->workspace().projects()[2].name == "Other panel third",
                "removing an empty sidebar project does not remove the selected other-panel project");
            selectProject(1,true); frame.workspace_->dispatchProjectCommand(CmdFindInProject);
            wxMenu sidebarMenu; frame.workspace_->buildProjectMenu(sidebarMenu);
            require(sidebarMenu.FindItem(CmdFindInProject)->GetItemLabel() == "Translated sidebar file search" &&
                sidebarMenu.FindItem(CmdProjectRemoveRoot)->GetItemLabel() == "Translated remove sidebar directory" &&
                sidebarMenu.FindItem(CmdProjectAddRoot)->GetItemLabel() == "Translated add sidebar directory" &&
                tree->GetItemText(tree->GetRootItem()) == "Translated workspace root" &&
                frame.workspace_->GetLayoutDirection() == wxLayout_RightToLeft,
                "actual sidebar menu uses original folder workspace resource IDs and interface language");
            auto *directory = dynamic_cast<wxComboBox *>(frame.search_->FindWindowByName("search_directory",frame.search_));
            if (directory) std::fprintf(stderr,"[sidebar-search] actual=%s selected=%s expected=%s\n",
                directory->GetValue().utf8_string().data(),frame.workspace_->selectedDirectory().c_str(),second.u8string().c_str());
            require(directory && directory->GetValue() == wxString::FromUTF8(frame.workspace_->selectedDirectory()) &&
                fs::equivalent(fs::u8path(U(directory->GetValue())),second),
                "sidebar search opens file search for the selected sidebar directory");
            frame.search_->Hide();
            const auto saved = root/"sidebar-export.xml";
            int dialogs = 0;
            frame.fileDialogHandler_ = [&](const WorkflowDialogRequest &) {
                ++dialogs; WorkflowDialogResult result; result.accepted = true; result.paths = {saved.u8string()}; return result;
            };
            frame.workspace_->dispatchProjectCommand(CmdWorkspaceSave);
            Workspace exported;
            require(exported.load(saved.u8string(),error) && exported.projects().size() == 2 &&
                exported.projects()[1].name == "Sidebar renamed" && exported.projects()[1].roots.size() == 1 &&
                fs::equivalent(fs::u8path(exported.projects()[1].roots[0]),second),
                "sidebar save serializes its own complete workspace rather than the other panel");
            require(frame.workspace_->renameProject(1,"Temporary sidebar"),"change the sidebar before its import command");
            frame.workspace_->dispatchProjectCommand(CmdWorkspaceImport);
            require(dialogs == 2 && frame.workspace_->workspace().projects()[1].name == "Sidebar renamed" &&
                other->workspace().projects()[2].name == "Other panel third" && other->selectedProject() == 2,
                "sidebar import restores only its workspace and preserves all independent project panel state");
            frame.fileDialogHandler_ = {};
        }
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
            CustomLanguage language; language.name="Manual UDL"; language.extensions="unmatched"; language.keywords="a";
            require(frame.app_.setCustomLanguages({language}),"install a manual language for actual ordinary and paged menus");
            awaitDiskEditorFrame(*disk);
            frame.SelectDocument(originalDoc);
            views->primary()->send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>("a manual ordinary"));
            const auto automaticPath=root/"automatic-ordinary.unmatched",automaticDiskPath=root/"automatic-paged.unmatched";
            require(writeFileAtomic(automaticPath.u8string(),"a automatic ordinary",error) &&
                writeFileAtomic(automaticDiskPath.u8string(),"a automatic paged",error),"prepare files that automatically detect the original UDL");
            frame.OpenInput(automaticPath.u8string()); const auto automaticDocument=frame.SelectedId();
            auto *automaticDisk=frame.OpenDiskEditor(automaticDiskPath.u8string(),false); awaitDiskEditorFrame(*automaticDisk);
            require(automaticDocument!=originalDoc && frame.app_.syntaxForDocument(automaticDocument).custom &&
                frame.app_.syntaxForDocument(automaticDocument).custom->name==language.name &&
                automaticDisk->syntaxConfiguration().custom && automaticDisk->syntaxConfiguration().custom->name==language.name,
                "real ordinary and paged filenames detect the UDL before any manual menu choice");
            struct LanguageHook final : wxModalDialogHook {
                int count=0;
                int Enter(wxDialog *dialog) override {
                    auto *choice=dynamic_cast<wxSingleChoiceDialog *>(dialog);
                    require(choice && choice->GetLayoutDirection()==wxLayout_RightToLeft,
                        "ordinary and paged manual UDL menus open the actual picker in the interface direction");
                    choice->SetSelection(0); ++count; return wxID_OK;
                }
            } picker;
            const auto choose=[&] {
                wxCommandEvent event(wxEVT_MENU,CmdChooseCustomLanguage); frame.GetEventHandler()->ProcessEvent(event);
            };
            frame.SelectDocument(originalDoc); picker.Register(); choose();
            int pagedId=0;
            for (const auto &[id,document] : frame.diskDocs_) if (document==disk) pagedId=id;
            require(pagedId!=0,"actual paged document has a tab identity");
            frame.SelectDocument(pagedId); choose(); picker.Unregister(); awaitDiskEditorFrame(*disk);
            require(picker.count==2 && frame.app_.syntaxForDocument(originalDoc).custom &&
                disk->syntaxConfiguration().custom && disk->syntaxConfiguration().custom->name==language.name,
                "ordinary and paged menu choices retain the same manual UDL despite unmatched filename extensions");
            frame.SelectDocument(originalDoc);
            frame.customLanguages_->synchronize(true);
            auto *list=dynamic_cast<wxListBox *>(frame.customLanguages_->FindWindow("udl_languages"));
            if (!list) for (auto *child : frame.customLanguages_->GetChildren())
                if (auto *box=dynamic_cast<wxListBox *>(child)) list=box;
            require(list!=nullptr,"actual UDL panel exposes its installed definition");
            list->SetSelection(1); wxCommandEvent selected(wxEVT_LISTBOX,list->GetId()); selected.SetInt(1);
            list->GetEventHandler()->ProcessEvent(selected);
            auto *name=dynamic_cast<wxTextCtrl *>(frame.customLanguages_->FindWindow("udl_field_0"));
            require(name!=nullptr,"actual UDL panel exposes the rename field");
            name->SetValue("Renamed manual UDL");
            auto *extensions=dynamic_cast<wxTextCtrl *>(frame.customLanguages_->FindWindow("udl_field_1"));
            require(extensions!=nullptr,"actual UDL panel exposes its extensions field");
            extensions->SetValue("changedunmatched");
            require(frame.customLanguages_->flush(),"publish a manual UDL rename through its actual panel");
            awaitDiskEditorFrame(*disk); awaitDiskEditorFrame(*automaticDisk);
            require(frame.app_.syntaxForDocument(originalDoc).custom->name=="Renamed manual UDL" &&
                disk->syntaxConfiguration().custom && disk->syntaxConfiguration().custom->name=="Renamed manual UDL" &&
                disk->sessionState().syntax.custom->name=="Renamed manual UDL" &&
                disk->editor()->send(SCI_GETSTYLEAT,0)==2 &&
                frame.app_.syntaxForDocument(automaticDocument).custom &&
                frame.app_.syntaxForDocument(automaticDocument).custom->name=="Renamed manual UDL" &&
                automaticDisk->syntaxConfiguration().custom && automaticDisk->syntaxConfiguration().custom->name=="Renamed manual UDL",
                "panel rename updates manual and automatically detected ordinary/paged languages even when the original filename stops matching");
            struct RemovalHook final : wxModalDialogHook {
                int count=0,action=wxID_NO;
                int Enter(wxDialog *dialog) override {
                    auto *notice=dynamic_cast<wxMessageDialog *>(dialog);
                    require(notice && notice->GetTitle()=="Translated UDL removal" &&
                        notice->GetMessage()=="Remove translated language?" &&
                        notice->GetLayoutDirection()==wxLayout_RightToLeft,
                        "actual UDL removal uses the original translated confirmation and RTL");
                    ++count; return action;
                }
            } removal;
            const auto remove=[&] {
                auto *button=frame.customLanguages_->FindWindow("udl_action_删除");
                require(button!=nullptr,"actual UDL pane exposes its removal action");
                wxCommandEvent event(wxEVT_BUTTON,button->GetId()); button->GetEventHandler()->ProcessEvent(event);
            };
            removal.Register(); remove();
            require(removal.count==1 && list->GetSelection()==1 &&
                disk->syntaxConfiguration().custom->name=="Renamed manual UDL",
                "declining actual UDL removal preserves the inactive paged language");
            removal.action=wxID_YES; remove(); removal.Unregister(); awaitDiskEditorFrame(*disk); awaitDiskEditorFrame(*automaticDisk);
            const auto templateName=frame.app_.customLanguageTemplate().name;
            const auto &syntax=disk->syntaxConfiguration();
            require(removal.count==2 && list->GetSelection()==0 && frame.app_.customLanguages().empty() &&
                frame.app_.syntaxForDocument(originalDoc).custom->name==templateName &&
                syntax.custom && syntax.custom->name==templateName &&
                disk->sessionState().syntax.custom->name==templateName &&
                frame.app_.syntaxForDocument(automaticDocument).custom->name==templateName &&
                automaticDisk->syntaxConfiguration().custom && automaticDisk->syntaxConfiguration().custom->name==templateName &&
                std::find(syntax.properties.begin(),syntax.properties.end(),
                    std::make_pair(std::string("notepadsharp.udl.template"),std::string("1")))!=syntax.properties.end(),
                "confirmed panel removal resets manual and detected ordinary, inactive paged and session languages to the explicit temporary template");
        }
        {
            const auto one=root/"finder-open-one.txt",two=root/"finder-open-two.txt";
            require(writeFileAtomic(one.u8string(),"first finder source",error) &&
                writeFileAtomic(two.u8string(),"second finder source",error),"prepare real files for Finder open-paths menu");
            SearchResult hit; hit.path=one.u8string(); hit.label="finder-open-one.txt"; hit.line=1; hit.snippet="first finder source";
            auto other=hit; other.path=two.u8string(); other.label="finder-open-two.txt"; other.snippet="second finder source";
            const auto documentsBefore=frame.app_.documents().size();
            frame.results_->setResults("搜索：open paths",{hit,other,hit},false);
            frame.results_->resultControl()->SendMsg(SCI_SELECTALL);
            const auto action=[&](SearchResultsPanel *panel,const wxString &label) {
                wxMenu menu; panel->buildMenu(menu); const auto id=menu.FindItem(label);
                require(id!=wxNOT_FOUND,"actual main-window Finder provides its translated context action");
                wxCommandEvent event(wxEVT_MENU,id); menu.GetEventHandler()->ProcessEvent(event);
            };
            action(frame.results_,"Translated open paths");
            const auto documents=frame.app_.documents();
            const auto contains=[&](const fs::path &path) {
                return std::any_of(documents.begin(),documents.end(),[&](const auto &doc) {
                    std::error_code error;
                    return !doc.path.empty() && fs::equivalent(fs::u8path(doc.path),path,error) && !error;
                });
            };
            require(documents.size()==documentsBefore+2 &&
                contains(one) && contains(two),
                "real Finder open-paths menu opens each selected file once through the normal document workflow");
            frame.SelectDocument(originalDoc);
            const auto original=frame.app_.settings();
            const auto settingsPath=mainState/"settings.nsp",retained=mainState/"retained-finder-settings.nsp";
            fs::rename(settingsPath,retained); fs::create_directory(settingsPath);
            action(frame.results_,"Translated wrap");
            require(frame.app_.settings().finderWrap==original.finderWrap &&
                frame.results_->resultControl()->SendMsg(SCI_GETWRAPMODE)==(original.finderWrap ? SC_WRAP_WORD : SC_WRAP_NONE),
                "failed actual Finder preference save keeps both global settings and native wrap mode unchanged");
            fs::remove(settingsPath); fs::rename(retained,settingsPath);
            action(frame.results_,"Translated wrap"); action(frame.results_,"Translated purge");
            EditorSettings saved;
            require(loadSettings(settingsPath.u8string(),saved) && saved.finderWrap==!original.finderWrap &&
                saved.finderPurge==!original.finderPurge && frame.app_.settings().finderWrap==saved.finderWrap &&
                frame.app_.settings().finderPurge==saved.finderPurge,
                "actual primary Finder wrap and purge menus publish the shared settings file and live application state");
            auto *independent=frame.CreateResultFinder(); independent->setResults("搜索：temporary",{hit},false);
            wxMenu temporary; independent->buildMenu(temporary);
            require(!temporary.IsEnabled(temporary.FindItem("Translated clear results")) &&
                !temporary.IsEnabled(temporary.FindItem("Translated purge")),
                "actual independently docked Finder disables primary-only clear and purge commands");
            action(independent,"Translated wrap");
            const auto localWrap=independent->resultControl()->SendMsg(SCI_GETWRAPMODE);
            require(frame.app_.setSettings(original) && independent->resultControl()->SendMsg(SCI_GETWRAPMODE)==localWrap,
                "global preference restoration retains a real independent Finder's local wrap choice");
            action(independent,"Translated close results");
            require(frame.resultFinders_.empty(),"actual independent Finder close removes its pane through the normal window lifecycle");
            frame.results_->clearHistory();
        }
        {
            struct HelpHook final : wxModalDialogHook {
                int entered = 0;
                int Enter(wxDialog *dialog) override {
                    auto *message = dynamic_cast<wxMessageDialog *>(dialog);
                    require(message && message->GetTitle() == "Translated column mode" &&
                        message->GetMessage() == "Use translated column selections" &&
                        message->GetLayoutDirection() == wxLayout_RightToLeft,
                        "real column-mode help uses original message language and RTL");
                    ++entered; return wxID_OK;
                }
            } help;
            help.Register(); wxCommandEvent event(wxEVT_MENU,CmdColumnModeTip); frame.GetEventHandler()->ProcessEvent(event);
            require(help.entered == 1,"real column-mode help menu displays its native message");
        }
        {
            const auto initial = root/"directory-initial",selected = root/"directory-selected";
            fs::create_directories(initial); fs::create_directories(selected);
            struct DirectoryHook final : wxModalDialogHook {
                std::string message,selected,initial;
                int action = wxID_CANCEL,entered = 0;
                int Enter(wxDialog *dialog) override {
                    auto *directory = dynamic_cast<wxDirDialog *>(dialog);
                    require(directory && directory->GetMessage() == W(message) &&
                        directory->GetLayoutDirection() == wxLayout_RightToLeft &&
                        (initial.empty() || fs::equivalent(fs::u8path(U(directory->GetPath())),fs::u8path(initial))),
                        "actual directory chooser uses original language, RTL and initial directory");
                    if (!selected.empty()) directory->SetPath(W(selected));
                    ++entered; return action;
                }
            } choose;
            choose.message = "Translated search directory"; choose.Register();
            require(frame.promptDirectory().empty(),"cancelled translated search directory preserves cancellation");
            choose.selected = selected.u8string(); choose.action = wxID_OK;
            require(frame.promptDirectory() == selected.u8string(),"translated search directory returns the selected path");
            FindRequest seed; seed.find = "retained"; seed.directory = initial.u8string();
            frame.search_->ShowFolder(seed,false,false);
            auto *directory = dynamic_cast<wxComboBox *>(frame.search_->FindWindowByName("search_directory",frame.search_));
            auto *browse = frame.search_->FindWindowByName("search_browse",frame.search_);
            require(directory && browse,"search directory has a directly usable graphical browse action");
            directory->SetValue(W(initial.u8string())); choose.initial = initial.u8string();
            wxCommandEvent click(wxEVT_BUTTON,browse->GetId()); browse->GetEventHandler()->ProcessEvent(click);
            require(directory->GetValue() == W(selected.u8string()),"translated Find-in-Files browse updates the real directory field");
            choose.initial = selected.u8string(); choose.action = wxID_CANCEL;
            browse->GetEventHandler()->ProcessEvent(click);
            require(directory->GetValue() == W(selected.u8string()),"cancelled Find-in-Files browse preserves its existing directory");
            frame.search_->Hide();
            choose.initial.clear(); choose.message = "Translated workspace directory"; choose.action = wxID_OK;
            wxCommandEvent workspace(wxEVT_MENU,CmdWorkspace); frame.GetEventHandler()->ProcessEvent(workspace);
            require(!frame.workspace_->folder().empty() &&
                fs::equivalent(fs::u8path(frame.workspace_->folder()),selected) && choose.entered == 5,
                "translated workspace directory menu applies the chosen folder through the existing workspace flow");
        }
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
                if (!message || message->GetTitle() != wxString::FromUTF8(title) ||
                    message->GetMessage() != wxString::FromUTF8(body) || message->GetLayoutDirection() != wxLayout_RightToLeft)
                    std::fprintf(stderr,"[native-message] number=%d expected-title=%s actual-title=%s direction=%d\n",
                        enters,title.c_str(),dialog->GetTitle().utf8_string().data(),dialog->GetLayoutDirection());
                require(message != nullptr && message->GetTitle() == wxString::FromUTF8(title) &&
                    message->GetMessage() == wxString::FromUTF8(body) &&
                    message->GetLayoutDirection() == wxLayout_RightToLeft,
                    "actual native confirmation uses correct original title body and RTL");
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
        require(hook.enters == 4,"all four initial message windows were observed");
        auto detection = frame.app_.settings(); detection.fileAutoReload = false;
        require(frame.app_.setSettings(detection),"enable explicit external reload confirmation");
        hook.title = "Translated reload"; hook.body = "Reload "+filename+"?"; hook.action = wxID_NO;
        require(!frame.app_.approveExternalReload(filename,false),"translated external reload rejection preserves the buffer");
        hook.action = wxID_YES;
        require(frame.app_.approveExternalReload(filename,false),"translated external reload approval returns actionable yes");
        hook.title = "Translated dirty reload"; hook.body = "Lose changes in "+filename+"?"; hook.action = wxID_NO;
        require(!frame.app_.approveExternalReload(filename,true),"dirty external reload uses the distinct original warning");
        hook.title = "Translated missing manual"; hook.body = "Keep placeholders for "+filename+"?"; hook.action = wxID_YES;
        require(frame.askKeepAbsentSessionFiles(filename,true),"manual missing session uses the original translated path");
        hook.title = "Translated missing automatic"; hook.body = "Keep previous placeholders?"; hook.action = wxID_NO;
        require(!frame.askKeepAbsentSessionFiles(filename,false),"automatic missing session uses its independent original warning");
        hook.title = "Translated overwrite"; hook.body = "Overwrite "+filename+"?"; hook.action = wxID_NO;
        require(!frame.askOverwriteExternal(nativeMessage(frame.app_.settings(),"ConfirmOverwriteExternal",
            "default","default",0,&filename)),"additional overwrite translation preserves rejection");
        hook.title = "Translated missing file"; hook.body = "Keep contents of "+filename+"?"; hook.action = wxID_YES;
        require(frame.app_.approveExternalFileRetention(filename),"original missing-file warning returns the keep decision");
        hook.title = "Translated explicit reload"; hook.body = "Discard changes and reload?"; hook.action = wxID_NO;
        awaitDiskEditorFrame(*disk);
        require(!disk->editor()->send(SCI_GETREADONLY),"paged editor is ready for an actual edit before reload");
        disk->editor()->send(SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("!"));
        disk->dispatchCommand(CmdReload);
        if (!disk->hasUnsavedChanges() || disk->busy())
            std::fprintf(stderr,"[native-paged-reload] dirty=%d busy=%d readonly=%ld status=%s\n",
                disk->hasUnsavedChanges(),disk->busy(),static_cast<long>(disk->editor()->send(SCI_GETREADONLY)),
                U(disk->statusText()).c_str());
        require(disk->hasUnsavedChanges() && !disk->busy(),"translated paged explicit reload rejection preserves the dirty page");
        const auto reloadFile = root/"explicit-native-reload.txt";
        require(writeFileAtomic(reloadFile.u8string(),"source",error),"write ordinary explicit reload fixture");
        frame.app_.openPath(reloadFile.u8string());
        const auto reloadId = frame.app_.activeDocument();
        frame.send(reloadId,SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("!"));
        frame.app_.onCommand(CmdReload);
        require(frame.app_.activeText() == "source!" && frame.send(reloadId,SCI_GETMODIFY,0,0),
            "actual ordinary reload uses translated original warning and preserves edits when rejected");
        hook.title = "Translated overwrite"; hook.body = "Overwrite "+reloadFile.u8string()+"?"; hook.action = wxID_NO;
        require(writeFileAtomic(reloadFile.u8string(),"external change",error),"modify saved file outside the editor");
        frame.app_.onCommand(CmdSave);
        std::string diskContents;
        require(frame.app_.activeText() == "source!" && readFileBounded(reloadFile.u8string(),1024,diskContents,error) &&
            diskContents == "external change",
            "actual translated overwrite rejection preserves both editor draft and external file");
        require(hook.enters == 14,"all translated reload missing session overwrite and paged messages were exercised");
        hook.title = "NotepadSharp"; hook.body = "Generic error 中文😀"; hook.action = wxID_OK;
        frame.alert(hook.body);
        awaitDiskEditorFrame(*disk);
        const auto oldAnchor = disk->selectionAnchor(),oldCaret = disk->selectionCaret();
        disk->setSelection(0,0);
        awaitDiskEditorFrame(*disk);
        require(disk->selectionAnchor() == disk->selectionCaret() && !disk->binaryMode(),
            "paged empty-selection error fixture waits for its dirty-page commit");
        DiskSearchRequest invalidRange; invalidRange.pattern = "x"; invalidRange.inSelection = true;
        hook.title = "分页编辑"; hook.body = "请先选择文本范围。";
        disk->search(invalidRange,false,false);
        disk->setSelection(oldAnchor,oldCaret);
        awaitDiskEditorFrame(*disk);
        require(hook.enters == 16,"generic main and real paged error windows preserve their text and use interface RTL");
        for (const bool paged : {false,true}) {
            const auto missingPath = (root/(paged ? "删除-分页.txt" : "删除-普通.txt")).u8string();
            require(writeFileAtomic(missingPath,"retained source",error),"write actual missing-file decision source");
            DiskEditorFrame *missingDisk = nullptr;
            if (paged) {
                missingDisk = frame.OpenDiskEditor(missingPath,false);
                awaitDiskEditorFrame(*missingDisk);
            } else frame.app_.openPath(missingPath);
            const int missingId = frame.SelectedId();
            frame.TransferView(true);
            if (paged) awaitDiskEditorFrame(*missingDisk);
            auto *missingViews = frame.Views(missingId);
            missingViews->primary()->send(SCI_SETSEL,1,4);
            missingViews->secondary()->send(SCI_SETSEL,2,5);
            auto *activeView = missingViews->activeView();
            activeView->send(SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("!"));
            const auto retainedText = activeView->GetText();
            const auto retainedAnchor = activeView->send(SCI_GETANCHOR),retainedCaret = activeView->send(SCI_GETCURRENTPOS);
            require(fs::remove(fs::u8path(missingPath)),"remove real source outside the editor");
            hook.title = "Translated missing file"; hook.body = "Keep contents of "+missingPath+"?"; hook.action = wxID_YES;
            const int beforeKeep = hook.enters;
            if (paged) missingDisk->pollExternalChanges(true); else frame.app_.pollFiles();
            require(hook.enters == beforeKeep+1 && frame.clones_.count(missingId) &&
                activeView->GetText() == retainedText && activeView->send(SCI_GETANCHOR) == retainedAnchor &&
                activeView->send(SCI_GETCURRENTPOS) == retainedCaret &&
                (paged ? missingDisk->hasUnsavedChanges() : [&] {
                    const auto documents = frame.app_.documents();
                    return std::any_of(documents.begin(),documents.end(),
                        [&](const auto &doc) { return doc.id == missingId && doc.modified; });
                }()),
                "missing-file Yes retains dirty contents and directional selections in both real views");
            if (paged) missingDisk->pollExternalChanges(true); else frame.app_.pollFiles();
            require(hook.enters == beforeKeep+1,"retained missing version does not repeatedly ask");
            require(writeFileAtomic(missingPath,"reappeared source",error),"restore source for a second actual deletion");
            hook.title = "Translated dirty reload"; hook.body = "Lose changes in "+missingPath+"?"; hook.action = wxID_YES;
            if (paged) {
                missingDisk->pollExternalChanges(true);
                awaitDiskEditorFrame(*missingDisk);
            } else frame.app_.pollFiles();
            require(hook.enters == beforeKeep+2,"reappearing source asks before replacing retained dirty text");
            frame.Views(missingId)->activeView()->send(SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("!"));
            require(fs::remove(fs::u8path(missingPath)),"remove source again before choosing close");
            hook.title = "Translated missing file"; hook.body = "Keep contents of "+missingPath+"?"; hook.action = wxID_NO;
            if (paged) {
                missingDisk->pollExternalChanges(true);
                wxTheApp->ProcessPendingEvents();
            } else frame.app_.pollFiles();
            require(hook.enters == beforeKeep+3 && !frame.docs_.count(missingId) && !frame.diskDocs_.count(missingId) &&
                !frame.clones_.count(missingId) && !frame.PageInGroup(missingId,frame.tabGroups_[0]) &&
                !frame.PageInGroup(missingId,frame.tabGroups_[1]) && !fs::exists(fs::u8path(missingPath)),
                "missing-file No closes both actual views without a second save prompt or recreating the source");
        }
        hook.title = "Translated document save"; hook.body = "Save changes in "+filename+"?";
        for (const auto &choice : {std::pair<int,SaveChoice>{wxID_CANCEL,SaveChoice::Cancel},
            {wxID_NO,SaveChoice::Discard},{wxID_YES,SaveChoice::Save}}) {
            hook.action = choice.first;
            require(frame.askSave(filename) == choice.second,"ordinary native save retains all three original results");
        }
        hook.body = "Save changes in "+diskPath.u8string()+"?";
        for (const int action : {wxID_CANCEL,wxID_NO,wxID_YES}) {
            hook.action = action;
            bool accepted = false;
            disk->prepareShutdown([&](bool value) { accepted = value; });
            awaitDiskEditorFrame(*disk);
            require(accepted == (action != wxID_CANCEL) &&
                (action != wxID_CANCEL || disk->hasUnsavedChanges()),
                "paged native save keeps cancel, discard and actual save behavior");
            disk->cancelShutdown();
        }
        require(!disk->hasUnsavedChanges(),"paged native save approval writes the dirty source and reaches a clean state");
        hook.Unregister();
        WorkflowDialogRequest request;
        frame.fileDialogHandler_ = [&](const auto &value) { request = value; return WorkflowDialogResult{}; };
        frame.promptOpenPath(); require(request.title == "Open & files","actual open dialog receives purified translated menu title");
        frame.promptOpenPaths(); require(request.title == "Open & files" && request.multiple,"multiple open uses the same translated title");
        frame.promptSavePath("copy.txt"); require(request.title == "Translated save as" && request.save,"actual save dialog uses translated save-as title");
        frame.promptSavePath("copy.txt",CmdSaveCopy);
        require(request.title == "Translated save copy","actual copy dialog retains its independent translated menu title");
        frame.promptOpenSessionPath(); require(request.title == "Translated load session","actual load session title uses original menu");
        frame.promptSaveSessionPath("session.nss"); require(request.title == "Translated save session","actual save session title uses original menu");
        frame.fileDialogHandler_ = {};
        struct EncodingHook final : wxModalDialogHook {
            bool reload = true; int enters = 0,action = wxID_CANCEL;
            std::string selected;
            int Enter(wxDialog *dialog) override {
                auto *choice = dynamic_cast<wxSingleChoiceDialog *>(dialog);
                require(choice && dialog->GetTitle() == (reload ? "Translated decode" : "Translated encode") &&
                    dialog->GetLayoutDirection() == wxLayout_RightToLeft,
                    "actual ordinary and paged encoding windows share translated title and RTL");
                if (!selected.empty()) {
                    const auto &names = TextEncoding::choices();
                    const auto at = std::find(names.begin(),names.end(),selected);
                    require(at != names.end(),"requested test encoding exists");
                    choice->SetSelection(static_cast<int>(at-names.begin()));
                }
                if (action == wxID_OK) { wxCommandEvent accepted(wxEVT_BUTTON,wxID_OK); choice->OnOK(accepted); }
                ++enters; return action;
            }
        } encodingHook;
        encodingHook.Register();
        require(frame.promptEncoding("Windows-1252",true).empty(),"translated ordinary decode cancellation returns no encoding");
        encodingHook.reload = false;
        require(frame.promptEncoding("UTF-16 LE",false).empty(),"translated ordinary conversion cancellation returns no encoding");
        encodingHook.reload = true;
        const auto oldEncoding = disk->document()->encoding();
        disk->dispatchCommand(CmdReopenEncoding);
        require(disk->document()->encoding() == oldEncoding,"translated paged decode cancellation preserves the encoding");
        encodingHook.reload = false; disk->dispatchCommand(CmdEncodingChoose);
        require(disk->document()->encoding() == oldEncoding && encodingHook.enters == 4,
            "all four encoding entry points preserve their cancel result");
        const auto charsetFile = root/"native-charset-save.txt";
        require(writeFileAtomic(charsetFile.u8string(),"café\n",error),"write actual charset warning fixture");
        frame.app_.openPath(charsetFile.u8string());
        encodingHook.reload = true; encodingHook.action = wxID_OK; encodingHook.selected = "Windows-1252";
        frame.app_.onCommand(CmdReopenEncoding);
        require(frame.app_.activeText() == "cafÃ©\n","actual encoding choice establishes an explicit original charset");
        encodingHook.Unregister();
        const auto charsetId = frame.app_.activeDocument();
        frame.send(charsetId,SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("!"));
        hook.Register(); hook.title = "Translated save charset"; hook.body = "Save current charset changes?"; hook.action = wxID_NO;
        frame.app_.onCommand(static_cast<Command>(nppCommandId(45008)));
        require(frame.app_.activeText() == "cafÃ©\n!" && readFileBounded(charsetFile.u8string(),1024,diskContents,error) &&
            diskContents == "café\n",
            "actual original charset save rejection preserves edited buffer and source bytes");
        hook.action = wxID_YES; frame.app_.onCommand(static_cast<Command>(nppCommandId(45008)));
        require(frame.app_.activeText() == "café\n!" && readFileBounded(charsetFile.u8string(),1024,diskContents,error) &&
            diskContents == "café\n!" &&
            frame.app_.documentEncoding(charsetId) == "UTF-8",
            "actual original charset approval saves source then reloads and changes the mode");
        int windowsCharset = 0;
        for (int id = 45020;id <= 45068;++id) {
            const auto action = nppEncodingCommand(nppCommandId(id),frame.app_.settings());
            if (action.reload && action.encoding == "Windows-1252") windowsCharset = nppCommandId(id);
        }
        require(windowsCharset,"original Windows-1252 charset command exists");
        for (const bool paged : {false,true}) {
            const auto undoFile = (root/(paged ? "saved-undo-paged.txt" : "saved-undo-ordinary.txt")).u8string();
            require(writeFileAtomic(undoFile,"café\n",error),"write actual saved charset undo source");
            DiskEditorFrame *undoDisk = nullptr;
            if (paged) {
                undoDisk = frame.OpenDiskEditor(undoFile,false);
                awaitDiskEditorFrame(*undoDisk);
            } else frame.app_.openPath(undoFile);
            const int undoId = frame.SelectedId();
            const auto execute = [&](int command) {
                if (paged) {
                    undoDisk->dispatchCommand(command);
                    awaitDiskEditorFrame(*undoDisk);
                } else frame.app_.onCommand(static_cast<Command>(command));
            };
            const auto canUndo = [&] {
                return frame.Views(undoId)->activeView()->send(SCI_CANUNDO) ||
                    (paged && undoDisk->document()->undoCount());
            };
            execute(windowsCharset);
            require(frame.Views(undoId)->activeView()->GetText() == "cafÃ©\n",
                "original charset command rereads real source into the legacy interpretation");
            frame.Views(undoId)->activeView()->send(SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("!"));
            execute(CmdSave);
            require(canUndo() && !(paged ? undoDisk->hasUnsavedChanges() : frame.send(undoId,SCI_GETMODIFY,0,0)),
                "saved charset document has real undo history at a clean savepoint");
            const auto beforeLoss = hook.enters;
            hook.title = "Translated lose undo"; hook.body = "Lose saved undo history?"; hook.action = wxID_NO;
            execute(nppCommandId(45008));
            require(hook.enters == beforeLoss+1 && canUndo() &&
                frame.Views(undoId)->activeView()->GetText() == "cafÃ©\n!",
                "declining clean charset mode change retains saved undo history and text");
            hook.action = wxID_YES; execute(nppCommandId(45008));
            require(hook.enters == beforeLoss+2 && !canUndo() &&
                frame.Views(undoId)->activeView()->GetText() == "café\n!",
                "accepting charset mode change clears both native and persisted document undo");
            execute(CmdSave);
            frame.Views(undoId)->activeView()->send(SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("+"));
            execute(CmdSave);
            require(canUndo(),"newly saved Unicode editing has independent real undo history");
            hook.action = wxID_NO; execute(windowsCharset);
            require(hook.enters == beforeLoss+3 && canUndo() &&
                frame.Views(undoId)->activeView()->GetText() == "café\n!+",
                "entering explicit charset also asks before losing saved Unicode undo");
            hook.action = wxID_YES; execute(windowsCharset);
            require(hook.enters == beforeLoss+4 && !canUndo() &&
                frame.Views(undoId)->activeView()->GetText() == "cafÃ©\n!+",
                "approved explicit charset rereads source and retires previous saved history");
            frame.Views(undoId)->activeView()->send(SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("?"));
            hook.title = "Translated save charset"; hook.body = "Save current charset changes?"; hook.action = wxID_NO;
            execute(windowsCharset);
            require(hook.enters == beforeLoss+5 && readFileBounded(undoFile,1024,diskContents,error) &&
                diskContents == "café\n!+" && frame.Views(undoId)->activeView()->GetText() == "cafÃ©\n!+?",
                "declining dirty charset reload preserves source and editor draft");
            hook.action = wxID_YES; execute(windowsCharset);
            require(hook.enters == beforeLoss+6 && !canUndo() &&
                readFileBounded(undoFile,1024,diskContents,error) && diskContents == "café\n!+?",
                "approved dirty charset reload saves once and rereads without a duplicate undo prompt");
        }
        hook.Unregister();
        auto ltr = frame.app_.settings(); ltr.dialogTranslations.at("@NativeLanguage").attributes["RTL"] = "no";
        require(frame.app_.setSettings(ltr) && frame.GetLayoutDirection() == wxLayout_LeftToRight &&
            fresh->primary()->send(SCI_GETBIDIRECTIONAL) == SC_BIDIRECTIONAL_R2L,
            "switching interface back to LTR retains existing document direction");
        require(preview.GetLayoutDirection()==wxLayout_LeftToRight &&
            previewRefresh->GetScreenPosition().x<previewSave->GetScreenPosition().x && preview.exportHtml()==previewHtml,
            "actual settings publication restores the open preview's LTR geometry and complete rendered document");
        frame.app_.checkpoint();
        for (const auto &doc : frame.app_.documents()) frame.send(doc.id,SCI_SETSAVEPOINT,0,0);
        require(frame.app_.onCloseRequested(),"translated native windows finish without leaving a pending save prompt");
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
