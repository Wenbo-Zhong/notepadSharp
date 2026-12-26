#pragma once

inline void runRunDialogTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    const auto root = temp/"run-dialog"; fs::create_directories(root);
    {
        std::string error;
    {
        TestHost host; host.configPath = (root/"macro-save-transaction").u8string();
        App app(host); host.observer = &app; app.start();
        require(app.setSettings(app.settings()),"initialize macro save settings");
        app.onCommand(CmdMacroStart); host.type('a'); app.onCommand(CmdMacroStop);
        const auto settings = fs::u8path(host.configPath)/"settings.nsp";
        const auto backup = fs::u8path(host.configPath)/"settings-backup";
        const auto macros = fs::u8path(host.configPath)/"macros.nsl";
        const auto receipt = fs::u8path(host.configPath)/"macros.nsl.hmac";
        fs::rename(settings,backup); fs::create_directory(settings);
        const bool firstFailed = !app.saveNamedMacroShortcut("保存😀","Ctrl+O",error);
        fs::remove(settings); fs::rename(backup,settings);
        require(firstFailed && !fs::exists(macros) && !fs::exists(receipt) &&
            app.macroNames().empty() && app.settings().importedShortcuts.empty(),
            "failed first macro save restores absence of library receipt and shortcut");
        require(app.saveNamedMacroShortcut("保存😀","Ctrl+O",error),
            ("save a recorded macro with a valid conflicting shortcut: "+error).c_str());
        EditorSettings persisted;
        std::vector<MacroStep> steps;
        require(loadSettings(settings.u8string(),persisted) &&
            persisted.importedShortcuts.back().macro == "保存😀" &&
            persisted.importedShortcuts.back().keys == std::vector<std::string>{"Ctrl+O"} &&
            app.namedMacro("保存😀",steps) && steps.size() == 1 && steps[0].text == "a",
            "macro steps trusted library and persisted shortcut agree");
        std::string oldLibrary,oldReceipt;
        require(readFileBounded(macros.u8string(),1024*1024,oldLibrary,error) &&
            readFileBounded(receipt.u8string(),256,oldReceipt,error),"capture saved macro publication");
        app.onCommand(CmdMacroStart); host.type('b'); app.onCommand(CmdMacroStop);
        fs::rename(settings,backup); fs::create_directory(settings);
        const bool updateFailed = !app.saveNamedMacroShortcut("保存😀","Ctrl+F12",error);
        fs::remove(settings); fs::rename(backup,settings);
        std::string currentLibrary,currentReceipt;
        require(updateFailed && readFileBounded(macros.u8string(),1024*1024,currentLibrary,error) &&
            readFileBounded(receipt.u8string(),256,currentReceipt,error) &&
            currentLibrary == oldLibrary && currentReceipt == oldReceipt &&
            app.namedMacro("保存😀",steps) && steps[0].text == "a" &&
            app.settings().importedShortcuts.back().keys == std::vector<std::string>{"Ctrl+O"},
            "failed macro update restores exact previous library receipt steps and binding");
        require(app.saveNamedMacroShortcut("保存😀",{},error) &&
            app.settings().importedShortcuts.empty() && app.macroNames().size() == 1 &&
            app.namedMacro("保存😀",steps) && steps[0].text == "b",
            "updating a macro without a shortcut clears its old binding and replaces its steps");
        require(app.saveNamedMacroShortcut("删除😀","Ctrl+F12",error),"save a macro to verify deleting its shortcut");
        require(readFileBounded(macros.u8string(),1024*1024,oldLibrary,error) &&
            readFileBounded(receipt.u8string(),256,oldReceipt,error),"capture the library before deleting its macro");
        fs::rename(settings,backup); fs::create_directory(settings);
        const bool deleteFailed = !app.deleteNamedMacro("删除😀");
        fs::remove(settings); fs::rename(backup,settings);
        require(deleteFailed && readFileBounded(macros.u8string(),1024*1024,currentLibrary,error) &&
            readFileBounded(receipt.u8string(),256,currentReceipt,error) &&
            currentLibrary == oldLibrary && currentReceipt == oldReceipt &&
            app.namedMacro("删除😀",steps) &&
            app.settings().importedShortcuts.back().macro == "删除😀",
            "failed macro deletion restores its exact library receipt and shortcut");
        require(app.deleteNamedMacro("删除😀") && app.macroNames() == std::vector<std::string>{"保存😀"} &&
            app.settings().importedShortcuts.empty() && loadSettings(settings.u8string(),persisted) &&
            persisted.importedShortcuts.empty() && app.namedMacro("保存😀",steps),
            "successful macro deletion removes only its binding and preserves the other trusted macro");
    }
    {
        MainFrame frame((root/"macro-save-ui").u8string(),false); frame.Show(); frame.timer_.Stop();
        struct Close { MainFrame &frame; ~Close() { frame.closing_ = true; } } close{frame};
        const auto menu = [&](int id) { wxCommandEvent event(wxEVT_MENU,id); frame.GetEventHandler()->ProcessEvent(event); };
        auto language = frame.app_.settings();
        language.dialogTranslations["@NativeLanguage"].attributes["RTL"] = "yes";
        language.dialogTranslations["ShortcutMapperSubDialg"].attributes["title"] = "Translated macro save";
        language.dialogTranslations["ShortcutMapperSubDialg"].items[5006] = "Translated macro name";
        language.dialogTranslations["ShortcutMapperSubDialg"].items[1] = "Translated macro accept";
        language.dialogTranslations["ShortcutMapperSubDialg"].items[2] = "Translated macro cancel";
        require(frame.app_.setSettings(language),"install original macro save dialog language");
        for (int side = 0;side < 2;++side) {
            if (side) {
                const auto file = root/"macro-save-page.txt";
                require(writeFileAtomic(file.u8string(),"page",error),"create actual paged macro save fixture");
                auto *disk = frame.OpenDiskEditor(file.u8string(),false); require(disk,"open paged macro save fixture");
                awaitDiskEditorFrame(*disk);
            }
            menu(CmdMacroStart);
            if (side) frame.ActiveDisk()->views()->activeView()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("paged"));
            else frame.send(frame.app_.activeDocument(),SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("ordinary"));
            menu(CmdMacroStop);
            require(frame.app_.recordedMacro().size() == 1,"record the actual editor before its macro save command");
            std::exception_ptr failure;
            frame.CallAfter([&] {
                ShortcutSaveDialog *dialog = nullptr;
                try {
                    for (auto *child : frame.GetChildren()) if ((dialog = dynamic_cast<ShortcutSaveDialog *>(child))) break;
                    require(dialog && dialog->IsModal() && dialog->GetName() == "macro_save" &&
                        dialog->GetTitle() == "Translated macro save" &&
                        dialog->GetLayoutDirection() == wxLayout_RightToLeft &&
                        dialog->FindWindow(wxID_OK)->GetLabel() == "Translated macro accept" &&
                        dialog->FindWindow(wxID_CANCEL)->GetLabel() == "Translated macro cancel",
                        "ordinary and paged menu routes share the original translated shortcut save dialog");
                    auto *name = dynamic_cast<wxTextCtrl *>(dialog->FindWindowByName("run_save_name",dialog));
                    auto *key = dynamic_cast<wxChoice *>(dialog->FindWindowByName("run_save_key",dialog));
                    auto *ctrl = dynamic_cast<wxCheckBox *>(dialog->FindWindowByName("run_save_ctrl",dialog));
                    require(name && key && ctrl,"macro save provides actual name and shortcut controls");
                    name->SetValue(side ? "分页😀" : "普通😀"); key->SetStringSelection(side ? "F12" : "F11");
                    ctrl->SetValue(true);
                    wxCommandEvent changed(wxEVT_CHOICE,key->GetId()); key->GetEventHandler()->ProcessEvent(changed);
                    wxCommandEvent save(wxEVT_BUTTON,wxID_OK); dialog->GetEventHandler()->ProcessEvent(save);
#ifndef __WXMSW__
                    require(!dialog->IsModal(),"accepting the macro closes the modal dialog");
#endif
                    // wxMSW leaves the nested modal loop after this callback returns.
                    require(!dialog->IsShown() && dialog->GetReturnCode() == wxID_OK,
                        "accepting the macro publishes its shortcut and closes the dialog");
                } catch (...) { failure = std::current_exception(); if (dialog && dialog->IsModal()) dialog->EndModal(wxID_CANCEL); }
            });
            menu(CmdMacroName); if (failure) std::rethrow_exception(failure);
            std::vector<MacroStep> steps;
            require(frame.app_.namedMacro(side ? "分页😀" : "普通😀",steps) && steps.size() == 1 &&
                steps[0].text == (side ? "paged" : "ordinary") &&
                frame.app_.settings().importedShortcuts.back().keys ==
                    std::vector<std::string>{side ? "Ctrl+F12" : "Ctrl+F11"},
                "actual macro save persists the selected ordinary or paged recording and shortcut");
            const auto named = std::find_if(frame.macroCommands_.begin(),frame.macroCommands_.end(),
                [&](const auto &entry) { return entry.second == (side ? "分页😀" : "普通😀"); });
            require(named != frame.macroCommands_.end() && frame.macroMenu_ &&
                frame.macroMenu_->FindItem(named->first)->GetItemLabel().EndsWith(side ? "\tCtrl+F12" : "\tCtrl+F11"),
                "saved macros appear directly in the original macro menu with their winning shortcut");
            auto *view = side ? frame.ActiveDisk()->views()->activeView() :
                frame.docs_.at(frame.app_.activeDocument())->activeView();
            view->send(SCI_SETSEL,0,view->send(SCI_GETLENGTH));
            wxKeyEvent replay(wxEVT_KEY_DOWN); replay.m_keyCode = side ? WXK_F12 : WXK_F11;
            replay.SetControlDown(true); replay.SetEventObject(view);
            require(view->GetEventHandler()->ProcessEvent(replay) && !replay.GetSkipped(),
                "newly saved macro shortcut is consumed by the actual editor");
            wxTheApp->ProcessPendingEvents();
            if (side) awaitDiskEditorFrame(*frame.ActiveDisk());
            std::string text(static_cast<size_t>(view->send(SCI_GETLENGTH))+1,0);
            view->send(SCI_GETTEXT,text.size(),reinterpret_cast<intptr_t>(text.data())); text.pop_back();
            require(text == (side ? "paged" : "ordinary"),"newly saved macro shortcut replays the selected editor recording");
            view->send(SCI_SETSEL,0,view->send(SCI_GETLENGTH)); menu(named->first);
            if (side) awaitDiskEditorFrame(*frame.ActiveDisk());
            text.assign(static_cast<size_t>(view->send(SCI_GETLENGTH))+1,0);
            view->send(SCI_GETTEXT,text.size(),reinterpret_cast<intptr_t>(text.data())); text.pop_back();
            require(text == (side ? "paged" : "ordinary"),"named macro menu item runs directly in the selected editor");
        }
        auto multipleBindings = frame.app_.settings();
        ImportedShortcut alternate; alternate.macro = "普通😀"; alternate.keys = {"F9"};
        multipleBindings.importedShortcuts.push_back(alternate);
        require(frame.app_.setSettings(multipleBindings),"install an additional shortcut for the same saved macro");
        const auto ordinary = std::find_if(frame.macroCommands_.begin(),frame.macroCommands_.end(),
            [](const auto &entry) { return entry.second == "普通😀"; });
        require(ordinary != frame.macroCommands_.end() &&
            frame.macroMenu_->FindItem(ordinary->first)->GetItemLabel().EndsWith("\tCtrl+F11"),
            "multiple macro bindings retain the original first primary key and its matching route");
        const auto namesBefore = frame.app_.macroNames();
        require(frame.app_.saveNamedMacroShortcut("Name & value","Ctrl+O",error),
            "save a named macro with a conflicting original menu key");
        const auto named = std::find_if(frame.macroCommands_.begin(),frame.macroCommands_.end(),
            [](const auto &entry) { return entry.second == "Name & value"; });
        require(named != frame.macroCommands_.end() &&
            frame.macroMenu_->FindItem(named->first)->GetItemLabelText() == "Name & value (Ctrl+O)" &&
            !frame.macroMenu_->FindItem(named->first)->GetItemLabel().Contains("\t"),
            "macro menu preserves literal ampersands and shows a losing shortcut without registering a native equivalent");
        require(frame.app_.deleteNamedMacro("Name & value") && frame.app_.macroNames() == namesBefore &&
            frame.macroCommands_.size() == namesBefore.size() &&
            std::none_of(frame.macroCommands_.begin(),frame.macroCommands_.end(),
                [](const auto &entry) { return entry.second == "Name & value"; }),
            "deleting a macro refreshes the live menu and preserves every other entry");
    }
    {
        MainFrame frame((root/"macro-save-ui").u8string(),false); frame.Show(); frame.timer_.Stop();
        struct Close { MainFrame &frame; ~Close() { frame.closing_ = true; } } close{frame};
        require(frame.macroCommands_.size() == 2 && frame.app_.macroNames() == std::vector<std::string>{"普通😀","分页😀"},
            "restart restores both saved macros directly in the original macro menu");
        for (const auto &[id,name] : frame.macroCommands_)
            require(frame.macroMenu_->FindItem(id)->GetItemLabel().EndsWith(name == "普通😀" ? "\tCtrl+F11" : "\tCtrl+F12"),
                "restored macro menu labels agree with the persisted winning bindings");
    }
    }
    const auto click = [](wxWindow *window,int id) {
        wxCommandEvent event(wxEVT_BUTTON,id); window->GetEventHandler()->ProcessEvent(event);
    };
    {
        wxFrame parent(nullptr,wxID_ANY,"Shortcut acceptance"); parent.Show();
        const std::vector<ShortcutCommand> commands = {{CmdSave,"Save","Ctrl+S"},{CmdOpen,"Open","Ctrl+O"}};
        EditorSettings settings;
        settings.dialogTranslations["ShortcutMapperSubDialg"].items[5012] = "Translated conflict";
        SettingsDialog dialog(&parent,settings,commands,"快捷键"); dialog.Show();
        auto *list = dynamic_cast<wxListBox *>(dialog.FindWindowByName("shortcut_commands",&dialog));
        auto *key = dynamic_cast<wxTextCtrl *>(dialog.FindWindowByName("shortcut_key",&dialog));
        auto *warning = dynamic_cast<wxStaticText *>(dialog.FindWindowByName("shortcut_conflict",&dialog));
        auto *assign = dialog.FindWindowByName("shortcut_apply",&dialog);
        require(list && key && warning && assign,"shortcut settings exposes editor and conflict feedback");
        list->SetSelection(0); key->SetValue("Ctrl+O");
        require(warning->GetLabel().Contains("Translated conflict"),"shortcut conflict is shown while editing");
        click(assign,assign->GetId());
        require(dialog.result().shortcuts.at(CmdSave) == "Ctrl+O","shortcut mapper applies valid conflicting binding");
        const auto path = root/"conflicting-settings.nsp";
        EditorSettings reopened;
        require(saveSettings(path.u8string(),dialog.result()) && loadSettings(path.u8string(),reopened) &&
            reopened.shortcuts.at(CmdSave) == "Ctrl+O","shortcut mapper conflict survives settings reload");
        wxKeyEvent event(wxEVT_KEY_DOWN); event.m_keyCode='O'; event.SetControlDown(true);
        int winner = 0;
        require(routeEditorShortcut(commands,reopened,event,[&](int id) { winner = id; }) && winner == CmdOpen,
            "original menu list order wins independently of command enumeration order");
        key->SetValue("");
        click(assign,assign->GetId());
        require(dialog.result().shortcuts.at(CmdSave).empty() && warning->GetLabel().empty(),
            "clearing a conflicting binding disables it and removes the warning");
        dialog.Hide();
        ShortcutSaveDialog save(&parent,settings,[](const auto &,const auto &,std::string &) { return true; },
            [](const std::string &key) { return key == "Ctrl+O" ? wxString("Run conflict") : wxString(); });
        auto *name = dynamic_cast<wxTextCtrl *>(save.FindWindowByName("run_save_name",&save));
        auto *ctrl = dynamic_cast<wxCheckBox *>(save.FindWindowByName("run_save_ctrl",&save));
        auto *choice = dynamic_cast<wxChoice *>(save.FindWindowByName("run_save_key",&save));
        auto *status = dynamic_cast<wxStaticText *>(save.FindWindowByName("run_save_status",&save));
        name->SetValue("Conflicting command"); ctrl->SetValue(true); choice->SetStringSelection("O");
        wxCommandEvent changed(wxEVT_CHOICE,choice->GetId()); choice->GetEventHandler()->ProcessEvent(changed);
        require(save.FindWindow(wxID_OK)->IsEnabled() && status->GetLabel() == "Run conflict",
            "Run Save warns about a conflict while keeping valid Save enabled");
    }
    {
        wxFrame parent(nullptr,wxID_ANY,"Run acceptance"); parent.Show();
        std::string executed,savedName,savedKey,savedCommand;
        bool acceptSave = true;
        RunDialog dialog(&parent,[&](const std::string &command,std::string &error) {
            if (command == "bad" || command == "BAD") { error = "fixture launch failed"; return false; }
            executed = command; return true;
        },[&](const std::string &command,const std::string &name,const std::string &key,std::string &error) {
            savedCommand = command; savedName = name; savedKey = key;
            if (!acceptSave) { error = "fixture keeps Save open"; return false; }
            return true;
        });
        dialog.Configure({}); dialog.Show();
        auto *command = dynamic_cast<wxComboBox *>(dialog.FindWindowByName("run_command",&dialog));
        auto *status = dynamic_cast<wxStaticText *>(dialog.FindWindowByName("run_status",&dialog));
        require(command && status && !dialog.IsModal(),"original Run is a command-only modeless window");
        command->SetValue("zeta"); click(&dialog,wxID_OK);
        require(executed == "zeta" && !dialog.IsShown() && command->GetCount() == 1,
            "unnamed command runs, enters history and hides the window");
        dialog.Show(); command->SetValue("alpha"); click(&dialog,wxID_OK);
        dialog.Show(); command->SetValue("zeta"); click(&dialog,wxID_OK);
        require(command->GetCount() == 2 && command->GetString(0) == "alpha",
            "Run history stays sorted and rejects exact duplicates");
        dialog.Show(); command->SetValue("ZETA"); click(&dialog,wxID_OK);
        require(executed == "ZETA" && command->GetCount() == 2 && command->GetValue() == "zeta",
            "original case-insensitive history reselects the existing spelling after executing typed command");
        dialog.selectProgram("bad"); dialog.Show(); click(&dialog,wxID_OK);
        require(dialog.IsShown() && command->GetValue() == "bad" &&
            command->FindString("bad",true) == wxNOT_FOUND && !status->GetLabel().empty(),
            ("failed launch keeps input open and removes its failed history entry; shown="+
                std::to_string(dialog.IsShown())+" input="+std::string(command->GetValue().utf8_string())+
                " match="+std::to_string(command->FindString("bad",true))+
                " status="+std::string(status->GetLabel().utf8_string())).c_str());
        dialog.selectProgram("bad"); command->SetValue("BAD"); click(&dialog,wxID_OK);
        require(dialog.IsShown() && command->GetValue() == "BAD" && command->FindString("bad",false) == wxNOT_FOUND,
            "original failed-command removal uses the same case-insensitive full-string matching");
        dialog.selectProgram("/path with spaces/program");
        require(command->GetValue() == "\"/path with spaces/program\"",
            "browser selection quotes a spaced executable path");
        for (size_t n = 0;n < RunDialog::variables.size();++n) {
            command->SetValue("command "); dialog.insertVariable(n);
            require(command->GetValue() == "command $("+wxString::FromUTF8(RunDialog::variables[n])+")",
                "all eleven original variable actions append an exact placeholder");
        }
        command->SetValue("alpha");
        std::exception_ptr failure;
        dialog.CallAfter([&] {
            ShortcutSaveDialog *save = nullptr;
            try {
                for (auto *child : dialog.GetChildren()) if ((save = dynamic_cast<ShortcutSaveDialog *>(child))) break;
                require(save && save->IsModal(),"Save opens original modal name and shortcut window");
                auto *name = dynamic_cast<wxTextCtrl *>(save->FindWindowByName("run_save_name",save));
                auto *key = dynamic_cast<wxChoice *>(save->FindWindowByName("run_save_key",save));
                auto *ctrl = dynamic_cast<wxCheckBox *>(save->FindWindowByName("run_save_ctrl",save));
                require(name && key && ctrl,"Save exposes name, modifier and key controls");
                require(key->GetCount() == 102 && key->GetString(1) == "Backspace" &&
                    key->FindString("Numpad 9") != wxNOT_FOUND && key->FindString("Num +") != wxNOT_FOUND &&
                    key->FindString("F24") != wxNOT_FOUND && key->FindString("\\") != wxNOT_FOUND,
                    "Save exposes original standard key ordering, keypad, navigation and punctuation");
                require(!save->FindWindow(wxID_OK)->IsEnabled(),"empty original name disables Save");
                click(save,wxID_OK); require(save->IsModal(),"empty name keeps Save open");
                name->SetValue("Saved alpha"); key->SetStringSelection("A");
                wxCommandEvent choice(wxEVT_CHOICE,key->GetId()); key->GetEventHandler()->ProcessEvent(choice);
                require(!save->FindWindow(wxID_OK)->IsEnabled(),"unmodified alphabetic key disables original Save");
                auto *shift = dynamic_cast<wxCheckBox *>(save->FindWindowByName("run_save_shift",save));
                require(shift != nullptr,"Save exposes Shift modifier"); shift->SetValue(true);
                wxCommandEvent shiftEvent(wxEVT_CHECKBOX,shift->GetId()); shift->GetEventHandler()->ProcessEvent(shiftEvent);
                click(save,wxID_OK);
                require(!save->FindWindow(wxID_OK)->IsEnabled() && savedName.empty(),
                    "Shift-only alphabetic key cannot save or replace original command");
                shift->SetValue(false); ctrl->SetValue(true);
                wxCommandEvent ctrlEvent(wxEVT_CHECKBOX,ctrl->GetId()); ctrl->GetEventHandler()->ProcessEvent(ctrlEvent);
                require(save->FindWindow(wxID_OK)->IsEnabled(),"Ctrl makes original alphabetic shortcut valid");
                acceptSave = false;
                for (const auto &[label,code] : std::initializer_list<std::pair<const char *,int>>{
                    {"Backspace",WXK_BACK},{"Left",WXK_LEFT},{"Numpad 9",WXK_NUMPAD9},
                    {"Num +",WXK_ADD},{"Num /",WXK_DIVIDE},{"F24",WXK_F24},{"\\",'\\'},{";",';'},{"~",'`'}}) {
                    key->SetStringSelection(label); click(save,wxID_OK); wxAcceleratorEntry entry;
                    require(save->IsModal() && shortcutEntry(wxString::FromUTF8(savedKey),wxID_ANY,entry) &&
                        entry.GetFlags() == wxACCEL_CTRL && entry.GetKeyCode() == code,
                        "actual Save serializes special and punctuation keys without losing key code");
                }
                acceptSave = true; key->SetStringSelection("F12"); click(save,wxID_OK);
            } catch (...) { failure = std::current_exception(); if (save && save->IsModal()) save->EndModal(wxID_CANCEL); }
        });
        click(&dialog,wxID_SAVE); if (failure) std::rethrow_exception(failure);
        require(savedCommand == "alpha" && savedName == "Saved alpha" && savedKey == "Ctrl+F12" && dialog.IsShown(),
            "Save records command and chosen shortcut without running or hiding Run");
        click(&dialog,wxID_CANCEL); dialog.Show();
        require(command->GetValue() == "alpha","modeless Run retains input when reopened");
        EditorSettings language;
        language.dialogTranslations["Run"].attributes["title"] = "Translated Run";
        language.dialogTranslations["Run"].items[1] = "Translated execute";
        language.dialogTranslations["@NativeLanguage"].attributes["RTL"] = "yes";
        dialog.Configure(language);
        require(dialog.GetTitle() == "Translated Run" && dialog.FindWindow(wxID_OK)->GetLabel() == "Translated execute" &&
            dialog.GetLayoutDirection() == wxLayout_RightToLeft,"Run uses original dialog language and RTL");
        dialog.Hide();
    }
    {
        MainFrame frame((root/"main-state").u8string(),false); frame.Show();
        struct Clean {
            MainFrame &frame;
            ~Clean() { for (const auto &doc : frame.app_.documents()) frame.send(doc.id,SCI_SETSAVEPOINT,0,0); }
        } clean{frame};
        const auto menu = [&](int id) { wxCommandEvent event(wxEVT_MENU,id); frame.GetEventHandler()->ProcessEvent(event); };
        menu(CmdExternalTools);
        require(frame.runDialog_ && frame.runDialog_->IsShown() && !frame.runDialog_->IsModal() &&
            frame.runMenu_->FindItem(CmdManageExternalTools),"F5 route opens Run and exposes separate command manager");
        click(frame.runDialog_,wxID_CANCEL); menu(CmdExternalTools);
        require(frame.runDialog_->IsShown(),"F5 reopens the retained Run window");
        auto liveLanguage = frame.app_.settings();
        liveLanguage.dialogTranslations["Run"].attributes["title"] = "Live Run language";
        require(frame.app_.setSettings(liveLanguage) && frame.runDialog_->GetTitle() == "Live Run language" &&
            frame.runDialog_->IsShown(),"visible modeless Run adopts runtime language changes");
        std::string error;
        const auto executable = std::string(wxStandardPaths::Get().GetExecutablePath().utf8_string());
        const std::string command = "\""+executable+"\" --external-tool-fixture \"$(CURRENT_LINE)\"";
        const auto initialSettings = root/"main-state/settings.nsp",initialBackup = root/"main-state/first-save-settings-backup";
        require(!fs::exists(fs::u8path(frame.ToolSettingsPath())) &&
            !fs::exists(fs::u8path(frame.ToolSettingsPath()+".hmac")),"first Run Save begins without tool or trust files");
        fs::rename(initialSettings,initialBackup); fs::create_directory(initialSettings);
        const bool firstFailed = !frame.SaveRunCommand(command,"Failed first save","Ctrl+Alt+F12",error);
        fs::remove(initialSettings); fs::rename(initialBackup,initialSettings);
        require(firstFailed && !fs::exists(fs::u8path(frame.ToolSettingsPath())) &&
            !fs::exists(fs::u8path(frame.ToolSettingsPath()+".hmac")) && frame.tools_.tools.empty() &&
            frame.app_.settings().importedShortcuts.empty(),
            "failed first Run Save restores absence of both tool and trust files");
        const bool savedFixture = frame.SaveRunCommand(command,"Saved fixture","Ctrl+Alt+F12",error);
        require(savedFixture,("save named command and shortcut atomically: "+error).c_str());
        require(frame.tools_.tools.size() == 1 && frame.tools_.tools[0].commandLine == command &&
            frame.app_.settings().importedShortcuts.back().tool == "Saved fixture" && frame.VerifyTools(),
            "menu model, shortcut and trusted tool configuration agree after Save");
        auto *savedItem = frame.runMenu_->FindItem(frame.runCommands_.begin()->first);
        require(savedItem && savedItem->GetItemLabel().EndsWith("\tCtrl+Alt+F12"),
            "saved Run menu item displays its actual assigned shortcut");
        std::vector<std::string> openedFiles,openedUrls;
        frame.fileLauncher_ = [&](bool reveal,const std::string &path,std::string &) {
            require(!reveal,"Run opens file rather than revealing it"); openedFiles.push_back(path); return true;
        };
        frame.webLauncher_ = [&](const std::string &url,const std::string &browser,std::string &) {
            require(browser.empty(),"Run uses default URL handler"); openedUrls.push_back(url); return true;
        };
        ExternalTool association; association.name = "association"; association.commandLine = "present";
        const auto document = root/"document with spaces.txt";
        require(writeFileAtomic(document.u8string(),"file",error),"write native association fixture");
        ToolInvocation invocation; invocation.argv = {document.filename().u8string()}; invocation.directory = root.u8string();
        require(frame.LaunchRunInvocation(association,invocation,error) && openedFiles.back() == document.u8string(),
            "Run opens nonexecutable document relative to requested working directory");
        invocation.argv = {root.u8string()};
        require(frame.LaunchRunInvocation(association,invocation,error) && openedFiles.back() == root.u8string(),
            "Run opens directories through native file association");
        invocation.argv = {"https://example.invalid/run"};
        require(frame.LaunchRunInvocation(association,invocation,error) && openedUrls.back() == invocation.argv.front(),
            "Run opens an URL through native default browser routing");
        invocation.argv = {"mailto:fixture@example.invalid"};
        require(frame.LaunchRunInvocation(association,invocation,error) && openedUrls.back() == invocation.argv.front(),
            "Run preserves original protocol handlers without requiring slash syntax");
        invocation.argv = {document.u8string(),"extra"};
        frame.associationLauncher_ = [&](const auto &target,const auto &arguments,const auto &directory,std::string &) {
            return target == document.u8string() && arguments == std::vector<std::string>{"extra"} && directory == root.u8string();
        };
        require(frame.LaunchRunInvocation(association,invocation,error),
            "default association receives every additional argument and requested directory");
        frame.associationLauncher_ = {};
        frame.fileLauncher_ = {}; frame.webLauncher_ = {};
        ToolSettings persistedTools; EditorSettings persistedSettings;
        require(loadToolSettings(frame.ToolSettingsPath(),persistedTools) &&
            loadSettings((root/"main-state/settings.nsp").u8string(),persistedSettings) &&
            persistedTools.tools.size() == 1 && persistedSettings.importedShortcuts.back().keys ==
                std::vector<std::string>{"Ctrl+Alt+F12"},"command and shortcut survive disk reload");
        require(!frame.SaveRunCommand(command,"Saved fixture","",error),"duplicate name preserves original tool");
        require(!frame.SaveRunCommand(command,"Plain letter","A",error) &&
            !frame.SaveRunCommand(command,"Shift letter","Shift+A",error) && frame.tools_.tools.size() == 1,
            "actual save entry rejects original combinations that would consume ordinary typing");
        std::string before,beforeReceipt;
        require(readFileBounded(frame.ToolSettingsPath(),1000000,before,error),"capture tool settings before publication failure");
        require(readFileBounded(frame.ToolSettingsPath()+".hmac",256,beforeReceipt,error),
            "capture exact trust receipt before publication failure");
        const auto settingsPath = root/"main-state/settings.nsp",backup = root/"main-state/settings-backup";
        fs::rename(settingsPath,backup); fs::create_directory(settingsPath);
        const bool failed = !frame.SaveRunCommand(command,"Failed publication","Ctrl+Alt+F11",error);
        fs::remove(settingsPath); fs::rename(backup,settingsPath);
        std::string after,afterReceipt;
        require(failed && !error.empty() && readFileBounded(frame.ToolSettingsPath(),1000000,after,error) &&
            readFileBounded(frame.ToolSettingsPath()+".hmac",256,afterReceipt,error) &&
            before == after && beforeReceipt == afterReceipt && frame.tools_.tools.size() == 1 && frame.VerifyTools() &&
            frame.app_.settings().importedShortcuts.size() == persistedSettings.importedShortcuts.size(),
            "failed settings write restores tool bytes, trust, menu and shortcut state");
        auto *input = dynamic_cast<wxComboBox *>(frame.runDialog_->FindWindowByName("run_command",frame.runDialog_));
        const int active = frame.app_.activeDocument();
        frame.send(active,SCI_SETTEXT,0,reinterpret_cast<intptr_t>("first\nsecond\nthird"));
        frame.send(active,SCI_GOTOPOS,6,0);
        input->SetValue(command); click(frame.runDialog_,wxID_OK);
        require(!frame.runDialog_->IsShown(),"real unnamed Run launches an actual child and hides on success");
        ToolOutputFrame *output = nullptr;
        for (auto *child : frame.GetChildren()) if (auto *candidate = dynamic_cast<ToolOutputFrame *>(child)) output = candidate;
        require(output && output->started(),"real Run reaches shared output process");
        auto *stdoutEditor = dynamic_cast<EditorBridge *>(output->FindWindowByName("tool_stdout",output));
        require(stdoutEditor,"real Run exposes process output");
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while (stdoutEditor->send(SCI_GETLENGTH) == 0 && std::chrono::steady_clock::now() < deadline) {
            wxYieldIfNeeded(); std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        char bytes[32]{};
        stdoutEditor->send(SCI_GETTEXT,sizeof(bytes),reinterpret_cast<intptr_t>(bytes));
        require(std::string(bytes).find("1:1\n") != std::string::npos,
            ("modeless Run expands original zero-based current line after document navigation; output="+
                std::string(bytes)).c_str());
        output->Destroy(); wxYieldIfNeeded();
        require(frame.SaveRunCommand(command,"Conflict","Ctrl+O",error) && frame.tools_.tools.size() == 2,
            "original Run permits saving a conflicting shortcut");
        wxKeyEvent openKey(wxEVT_KEY_DOWN); openKey.m_keyCode='O'; openKey.SetControlDown(true);
        int winner = 0;
        require(routeEditorShortcut(frame.keyboardShortcuts_,openKey,[&](int id) { winner = id; }) && winner == CmdOpen,
            "installed editor route chooses menu Open over the conflicting saved Run");
        require(loadToolSettings(frame.ToolSettingsPath(),persistedTools) &&
            loadSettings((root/"main-state/settings.nsp").u8string(),persistedSettings) &&
            persistedTools.tools.size() == 2 && persistedSettings.importedShortcuts.back().keys ==
                std::vector<std::string>{"Ctrl+O"},
            "conflicting Run shortcut survives settings and tool reload");
        auto candidate = frame.app_.settings();
        candidate.shortcuts[CmdPostIt] = "";
        MacroStep step; step.message = SCI_REPLACESEL; step.text = "macro won";
        require(frame.app_.saveNamedMacro("Shortcut macro",{step}),"save executable macro for shortcut priority");
        ImportedShortcut run,macro,editor;
        run.tool = "Saved fixture"; run.keys = {"F12"};
        macro.macro = "Shortcut macro"; macro.keys = {"F12"};
        editor.message = SCI_CHARLEFT; editor.keys = {"F12"};
        candidate.importedShortcuts.insert(candidate.importedShortcuts.end(),{run,editor,macro});
        require(frame.app_.setSettings(candidate),"install conflicting macro, Run and editor keys");
        frame.send(active,SCI_SETTEXT,0,reinterpret_cast<intptr_t>(""));
        wxKeyEvent priorityKey(wxEVT_KEY_DOWN); priorityKey.m_keyCode=WXK_F12;
        const auto dispatch = [&](int id) { menu(id); };
        require(routeEditorShortcut(frame.keyboardShortcuts_,priorityKey,dispatch) &&
            frame.app_.activeText() == "macro won","macro wins over Run and editor independent of XML category order");
        frame.send(active,SCI_SETTEXT,0,reinterpret_cast<intptr_t>(""));
        auto *ordinaryView = frame.docs_.at(active)->activeView();
        wxKeyEvent actualMacroKey(wxEVT_KEY_DOWN); actualMacroKey.m_keyCode = WXK_F12;
        actualMacroKey.SetEventObject(ordinaryView);
        require(ordinaryView->GetEventHandler()->ProcessEvent(actualMacroKey) && !actualMacroKey.GetSkipped(),
            "ordinary editor consumes the winning macro key");
        wxTheApp->ProcessPendingEvents();
        require(frame.app_.activeText() == "macro won","ordinary editor keyboard executes the winning macro");
        const auto aliasPath = root/"shortcut-alias.txt";
        require(writeFileAtomic(aliasPath.u8string(),"alias target\n",error),"write paged shortcut fixture");
        auto *disk = frame.OpenDiskEditor(aliasPath.u8string(),false);
        require(disk,"open real paged shortcut target");
        const auto pageDeadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while (disk->busy() && std::chrono::steady_clock::now() < pageDeadline) {
            wxYieldIfNeeded(); wxTheApp->ProcessPendingEvents();
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        require(!disk->busy(),"paged shortcut target finishes loading");
        candidate.importedShortcuts.back().keys = {"Ctrl+Insert"};
        require(frame.app_.setSettings(candidate),"install macro conflict with original Copy alternate key");
        disk->setSelection(0,5);
        auto *diskView = disk->views()->activeView();
        wxKeyEvent copyKey(wxEVT_KEY_DOWN); copyKey.m_keyCode = WXK_INSERT; copyKey.SetControlDown(true);
        copyKey.SetEventObject(diskView);
        require(diskView->GetEventHandler()->ProcessEvent(copyKey) && !copyKey.GetSkipped(),
            "paged editor consumes menu Copy alternate key before the conflicting macro");
        wxTheApp->ProcessPendingEvents();
        while (disk->busy() && std::chrono::steady_clock::now() < pageDeadline) {
            wxYieldIfNeeded(); wxTheApp->ProcessPendingEvents();
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        require(!disk->busy() && !disk->hasUnsavedChanges(),"paged alternate key did not run the losing editing macro");
        wxTextDataObject copied;
        require(wxTheClipboard->Open(),"read real paged Copy clipboard");
        const bool obtained = wxTheClipboard->GetData(copied); wxTheClipboard->Close();
        require(obtained && copied.GetText() == "alias","paged menu alternate key reaches actual Copy operation");
        const auto slotsPath = root/"independent-copy.xml";
        require(writeFileAtomic(slotsPath.u8string(),R"XML(<NotepadPlus><InternalCommands>
            <Shortcut id="42002" Ctrl="no" Alt="no" Shift="no" Key="0"/>
            <Shortcut id="42002" nth="1" Ctrl="yes" Alt="yes" Shift="yes" Key="121"/>
            </InternalCommands></NotepadPlus>)XML",error),"write paged independent Copy keys");
        NppImportReport slotsReport;
        require(frame.importNppConfiguration(slotsPath.u8string(),slotsReport,error),
            "GUI imports both original menu shortcut slots");
        require(frame.MenuBar()->FindItem(CmdCopy)->GetItemLabel().AfterFirst('\t') == "Ctrl+Alt+Shift+F10",
            "menu displays the last original Copy slot");
        const auto copies = std::count_if(frame.shortcutCommands_.begin(),frame.shortcutCommands_.end(),
            [](const auto &command) { return command.id == CmdCopy; });
        require(copies == 2,"settings exposes two independently editable original Copy rows");
        wxKeyEvent retiredCopy(wxEVT_KEY_DOWN); retiredCopy.m_keyCode = WXK_INSERT;
        retiredCopy.SetControlDown(true); retiredCopy.SetEventObject(diskView);
        int copyWinner = 0;
        require(routeEditorShortcut(frame.keyboardShortcuts_,retiredCopy,[&](int id) { copyWinner = id; }) &&
            !copyWinner,"disabled first Copy key is retired without disabling the second");
        disk->setSelection(6,12);
        wxKeyEvent secondCopy(wxEVT_KEY_DOWN); secondCopy.m_keyCode = WXK_F10;
        secondCopy.SetControlDown(true); secondCopy.SetAltDown(true); secondCopy.SetShiftDown(true);
        secondCopy.SetEventObject(diskView);
        require(diskView->GetEventHandler()->ProcessEvent(secondCopy) && !secondCopy.GetSkipped(),
            "paged editor handles reassigned second Copy slot");
        wxTheApp->ProcessPendingEvents();
        while (disk->busy() && std::chrono::steady_clock::now() < pageDeadline) {
            wxYieldIfNeeded(); wxTheApp->ProcessPendingEvents();
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        require(!disk->busy() && wxTheClipboard->Open(),"read reassigned Copy result");
        const bool copiedSecond = wxTheClipboard->GetData(copied); wxTheClipboard->Close();
        require(copiedSecond && copied.GetText() == "target",
            "reassigned second slot performs actual paged Copy with first slot disabled");
        require(frame.app_.setSettings(candidate),"restore shortcut priority fixture after independent slot test");
        candidate.shortcuts[CmdFind] = "";
        require(frame.app_.setSettings(candidate),"disable original paged find key");
        wxKeyEvent disabledFind(wxEVT_KEY_DOWN); disabledFind.m_keyCode = 'F'; disabledFind.SetControlDown(true);
        disabledFind.SetEventObject(diskView);
        struct FindHook final : wxModalDialogHook {
            int shown = 0;
            int Enter(wxDialog *) override { ++shown; return wxID_CANCEL; }
        } findHook;
        findHook.Register();
        const bool findHandled = diskView->GetEventHandler()->ProcessEvent(disabledFind);
        findHook.Unregister();
        require(findHandled && !disabledFind.GetSkipped() && !findHook.shown,
            "disabled key is suppressed before the paged document local find handler");
        frame.SelectDocument(active);
        candidate.importedShortcuts.back().keys = {"F12"};
        candidate.shortcuts[CmdNew] = "F12";
        require(frame.app_.setSettings(candidate),"add menu to existing macro, Run and editor conflict");
        const auto count = frame.app_.documents().size();
        require(routeEditorShortcut(frame.keyboardShortcuts_,priorityKey,dispatch) &&
            frame.app_.documents().size() == count+1,"menu command wins over macro, Run and editor");
        candidate = frame.app_.settings();
        ImportedShortcut moved; moved.message = SCI_LINEUP; moved.keys = {"Down"};
        candidate.importedShortcuts.push_back(moved);
        require(frame.app_.setSettings(candidate),"install conflict with an untouched native editor key");
        wxKeyEvent downKey(wxEVT_KEY_DOWN); downKey.m_keyCode=WXK_DOWN; winner = 0;
        require(!routeEditorShortcut(frame.keyboardShortcuts_,downKey,[&](int id) { winner = id; }) && !winner,
            "earlier original Scintilla command retains its native key over a later imported command");
        const auto xmlPath = root/"conflicting-shortcuts.xml";
        require(writeFileAtomic(xmlPath.u8string(),R"XML(<NotepadPlus><InternalCommands>
            <Shortcut id="41006" Ctrl="yes" Alt="yes" Shift="no" Key="123"/>
            <Shortcut id="41002" Ctrl="yes" Alt="yes" Shift="no" Key="123"/>
            </InternalCommands></NotepadPlus>)XML",error),"write original conflicting shortcut configuration");
        NppImportReport report;
        require(frame.importNppConfiguration(xmlPath.u8string(),report,error),
            "original GUI import accepts valid conflicting shortcuts");
        priorityKey.SetControlDown(true); priorityKey.SetAltDown(true); winner = 0;
        require(routeEditorShortcut(frame.keyboardShortcuts_,priorityKey,[&](int id) { winner = id; }) && winner == CmdOpen,
            "imported conflicts resolve by original menu order, not XML order");
        require(!frame.MenuBar()->FindItem(CmdSave)->GetItemLabel().Contains("\t") &&
            frame.MenuBar()->FindItem(CmdOpen)->GetItemLabel().Contains("\t"),
            "native menu exposes only the winning key equivalent while retaining the losing key as text");
        for (const auto &doc : frame.app_.documents()) frame.send(doc.id,SCI_SETSAVEPOINT,0,0);
        require(frame.app_.onCloseRequested(),"Run test closes cleanly"); frame.finishSessionReplacement({});
    }
    std::puts("Run dialog parity tests passed");
}
