#pragma once

inline void runRunDialogTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    const auto root = temp/"run-dialog"; fs::create_directories(root);
    const auto click = [](wxWindow *window,int id) {
        wxCommandEvent event(wxEVT_BUTTON,id); window->GetEventHandler()->ProcessEvent(event);
    };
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
            RunSaveDialog *save = nullptr;
            try {
                for (auto *child : dialog.GetChildren()) if ((save = dynamic_cast<RunSaveDialog *>(child))) break;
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
        require(frame.SaveRunCommand(command,"Saved fixture","Ctrl+Alt+F12",error),"save named command and shortcut atomically");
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
        require(!frame.SaveRunCommand(command,"Conflict","Ctrl+O",error) && frame.tools_.tools.size() == 1,
            "conflicting shortcut refuses Save without adding a command");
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
        for (const auto &doc : frame.app_.documents()) frame.send(doc.id,SCI_SETSAVEPOINT,0,0);
        require(frame.app_.onCloseRequested(),"Run test closes cleanly"); frame.finishSessionReplacement({});
    }
    std::puts("Run dialog parity tests passed");
}
