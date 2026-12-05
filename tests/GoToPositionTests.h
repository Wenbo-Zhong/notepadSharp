#pragma once
#include "GoToDialog.h"
#include <wx/modalhook.h>

template<class Await>
inline void runGoToPositionTests(const std::filesystem::path &root,wxWindow *parent,const Await &await) {
    std::fprintf(stderr,"[goto-position] original UTF-8/CRLF boundaries and actual dialogs\n");
    struct Hook final : wxModalDialogHook {
        uint64_t value = 0,expectedCurrent = 0,expectedLength = 0;
        std::string text;
        bool offset = true,cancel = false,invalidFirst = false,checkNumbers = false;
        bool controls = true,numbers = true,validation = true,translated = true;
        int enters = 0;
        int Enter(wxDialog *window) override {
            auto *dialog = dynamic_cast<GoToDialog *>(window);
            if (!dialog) return wxID_NONE;
            ++enters;
            wxTheApp->CallAfter([this,dialog] {
                auto *mode = dynamic_cast<wxRadioBox *>(dialog->FindWindowByName("goto_mode",dialog));
                auto *input = dynamic_cast<wxTextCtrl *>(dialog->FindWindowByName("goto_value",dialog));
                auto *current = dynamic_cast<wxStaticText *>(dialog->FindWindowByName("goto_current",dialog));
                auto *maximum = dynamic_cast<wxStaticText *>(dialog->FindWindowByName("goto_maximum",dialog));
                controls = controls && mode && input && current && maximum && input->GetValue().empty();
                if (!controls) { dialog->EndModal(wxID_CANCEL); return; }
                mode->SetSelection(offset ? 1 : 0);
                wxCommandEvent change(wxEVT_RADIOBOX,mode->GetId()); change.SetEventObject(mode);
                mode->GetEventHandler()->ProcessEvent(change);
                if (checkNumbers) numbers = numbers &&
                    std::string(current->GetLabel().utf8_string()) == std::to_string(expectedCurrent) &&
                    std::string(maximum->GetLabel().utf8_string()) == std::to_string(expectedLength ? expectedLength-1 : 0);
                translated = translated && dialog->GetTitle() == "Translated Go To" && mode->GetString(1) == "Offset translated" &&
                    dialog->FindWindow(wxID_OK)->GetLabel() == "Jump translated";
                const auto accept = [&] {
                    wxCommandEvent ok(wxEVT_BUTTON,wxID_OK); ok.SetEventObject(dialog->FindWindow(wxID_OK));
                    dialog->GetEventHandler()->ProcessEvent(ok);
                };
                if (invalidFirst) {
                    input->ChangeValue("-1"); accept();
                    auto *error = dynamic_cast<wxStaticText *>(dialog->FindWindowByName("goto_error",dialog));
                    validation = validation && dialog->IsModal() && error && !error->GetLabel().empty();
                }
                if (cancel) { dialog->EndModal(wxID_CANCEL); return; }
                input->ChangeValue(wxString::FromUTF8(text.empty() ? std::to_string(value) : text)); accept();
            });
            return wxID_NONE;
        }
    } hook;
    hook.Register();
    EditorSettings settings;
    settings.dialogTranslations["GoToLine"].attributes["title"] = "Translated Go To";
    settings.dialogTranslations["GoToLine"].items[2008] = "Offset translated";
    settings.dialogTranslations["GoToLine"].items[1] = "Jump translated";
    {
        const auto state = root/"goto-main-state"; std::filesystem::create_directories(state);
        require(saveSettings((state/"settings.nsp").u8string(),settings),"save Go To window language fixture");
        MainFrame main(state.u8string()); main.Show();
        hook.value = 6; hook.invalidFirst = true; hook.checkNumbers = true;
        hook.expectedCurrent = 4; hook.expectedLength = 16;
        const auto request = main.promptGotoPosition(1,3,4,16);
        require(!request.cancelled && request.offset && request.position == 6 && hook.validation && hook.numbers &&
            hook.translated,"actual application Go To prompt uses translated resources, numbers and validation");
        hook.cancel = true; hook.invalidFirst = false;
        require(main.promptGotoPosition(1,3,4,16).cancelled,"actual application Go To cancellation has no request");
        hook.cancel = false; hook.checkNumbers = false;
    }
    struct GoToHost final : TestHost {
        GoToRequest promptGotoPosition(uint64_t line,uint64_t lines,uint64_t offset,uint64_t length) override {
            GoToDialog dialog(parent,line,lines,offset,length,observer->settings(),observer->gotoOffsetMode());
            dialog.ShowModal(); observer->rememberGotoOffsetMode(dialog.offsetMode()); return dialog.request();
        }
    } host;
    host.configPath = (root/"goto-macro-state").u8string();
    App app(host); host.observer = &app; app.start(); require(app.setSettings(settings),"apply Go To test language");
    const std::string text = u8"A中😀\r\nB\t文\n";
    host.text(text.c_str());
    std::vector<uint64_t> boundaries;
    for (uint64_t input = 0;input <= text.size()+1;++input) {
        const auto clamped = std::min<uint64_t>(input,text.size());
        boundaries.push_back(clamped ? host.sci(SCI_POSITIONAFTER,host.sci(SCI_POSITIONBEFORE,clamped)) : 0);
        uint64_t normalized = UINT64_MAX; std::string error;
        require(normalizeGoToOffset([&](uint64_t begin,size_t count,std::string &bytes,std::string &) {
            bytes = text.substr(begin,count); return true;
        },text.size(),input,normalized,error) && normalized == boundaries.back(),
            "shared offset normalization agrees with original Scintilla before/after pair");
    }
    uint64_t untouched = 77; std::string error;
    require(!normalizeGoToOffset([](uint64_t,size_t,std::string &,std::string &) { return false; },
        text.size(),2,untouched,error) && untouched == 77,"failed offset read preserves target");
    for (uint64_t input = 0;input < boundaries.size();++input) {
        hook.value = input; app.onCommand(CmdGoto);
        require(host.sci(SCI_GETCURRENTPOS) == static_cast<intptr_t>(boundaries[input]) &&
            host.sci(SCI_GETANCHOR) == host.sci(SCI_GETCURRENTPOS),"ordinary actual Go To normalizes scalar, CRLF and EOF");
    }
    hook.offset = false; hook.text = "2:5"; app.onCommand(CmdGoto);
    require(host.sci(SCI_GETCURRENTPOS) == host.sci(SCI_FINDCOLUMN,1,4),"ordinary Go To retains tab-aware line/column navigation");
    hook.text.clear(); hook.value = UINT64_MAX; app.onCommand(CmdGoto);
    require(host.sci(SCI_GETCURRENTPOS) == static_cast<intptr_t>(text.size()),"ordinary out-of-range line clamps to final line");
    hook.offset = true; hook.cancel = true;
    host.sci(SCI_SETSEL,1,8); app.onCommand(CmdGoto);
    require(host.sci(SCI_GETANCHOR) == 1 && host.sci(SCI_GETCURRENTPOS) == 8,"ordinary cancelled Go To retains selection");
    hook.cancel = false; hook.value = 6;
    app.onCommand(CmdMacroStart); app.onCommand(CmdGoto); app.onCommand(CmdMacroStop);
    require(app.saveNamedMacro("offset goto"),"save recorded ordinary offset macro");
    host.sci(SCI_GOTOPOS,0); require(app.runNamedMacro("offset goto") && host.sci(SCI_GETCURRENTPOS) == 8,
        "ordinary offset macro replays normalized target");
    for (const auto &codec : {"UTF-8","UTF-16 LE","UTF-16 BE"}) {
        std::string encoded;
        require(TextEncoding::encode(text,codec,encoded,error),"encode Go To paged fixture");
        const auto path = root/(std::string("goto-")+codec+".txt");
        require(writeFileAtomic(path.u8string(),encoded,error),"write Go To paged fixture");
        DiskEditorFrame frame(parent,path.u8string(),(root/(std::string("goto-cache-")+codec)).u8string(),
            false,false,0,1,&app);
        frame.Show(); await(frame);
        const auto expectedRaw = [&](uint64_t utf8) {
            std::string prefix;
            require(TextEncoding::encode(text.substr(0,utf8),codec,prefix,error),"encode expected Go To source position");
            return static_cast<uint64_t>(prefix.size());
        };
        for (uint64_t input = 0;input < boundaries.size();++input) {
            hook.value = input;
            if (!input) {
                auto *button = dynamic_cast<wxButton *>(frame.FindWindowByName("goto_position_button",&frame));
                require(button != nullptr,"paged toolbar exposes shared Go To entry");
                wxCommandEvent event(wxEVT_BUTTON,button->GetId()); button->GetEventHandler()->ProcessEvent(event);
            } else frame.dispatchCommand(CmdGoto);
            await(frame);
            require(frame.selectionCaret() == expectedRaw(boundaries[input]) &&
                frame.selectionRange().begin == frame.selectionRange().end,
                "paged actual Go To uses UTF-8 offsets with original source encoding");
        }
        hook.checkNumbers = true; hook.expectedCurrent = text.size(); hook.expectedLength = text.size();
        hook.cancel = true; frame.dispatchCommand(CmdGoto); await(frame);
        require(frame.selectionCaret() == expectedRaw(text.size()) && hook.numbers,"paged current and limit labels show UTF-8 coordinates");
        hook.checkNumbers = false; hook.cancel = false; hook.value = 6;
        frame.dispatchCommand(CmdMacroStart); frame.dispatchCommand(CmdGoto); await(frame);
        frame.dispatchCommand(CmdMacroStop);
        require(frame.macroSteps().size() == 1 && frame.macroSteps().front().kind == 4 &&
            frame.macroSteps().front().w == 1 && frame.macroSteps().front().l == 4,
            "paged offset macro records one normalized global line/column step");
        require(frame.saveNamedMacro("paged offset goto"),"save paged offset navigation macro");
        frame.navigate(0); await(frame);
        require(frame.runNamedMacro("paged offset goto"),"run paged offset navigation macro"); await(frame);
        require(frame.selectionCaret() == expectedRaw(8),"paged offset macro retains source-encoding mapping");
        frame.setSelection(expectedRaw(1),expectedRaw(8)); await(frame);
        hook.cancel = true; frame.dispatchCommand(CmdGoto); await(frame);
        require(frame.selectionRange().begin == expectedRaw(1) && frame.selectionRange().end == expectedRaw(8),
            "paged cancelled Go To preserves global selection");
        hook.cancel = false;
    }
    {
        const std::string large = std::string(70000,'a')+u8"\r\n中😀\r\nZ";
        std::string encoded;
        require(TextEncoding::encode(large,"UTF-16 LE",encoded,error),"encode cross-page Go To input");
        const auto path = root/"goto-cross-page.txt";
        require(writeFileAtomic(path.u8string(),encoded,error),"write cross-page Go To input");
        DiskEditorFrame frame(parent,path.u8string(),(root/"goto-cross-page-cache").u8string(),false,false,0,1,&app);
        frame.Show(); await(frame);
        for (const auto [input,normalized] : {std::pair<uint64_t,uint64_t>{70003,70005},{70006,70009},{70010,70011}}) {
            hook.value = input; frame.dispatchCommand(CmdGoto); await(frame);
            std::string prefix;
            require(TextEncoding::encode(large.substr(0,normalized),"UTF-16 LE",prefix,error) &&
                frame.selectionCaret() == prefix.size() && frame.page().begin > 65536,
                "actual offset dialog normalizes remote Unicode and CRLF beyond the initial page");
        }
    }
    require(hook.controls && hook.translated && hook.validation && hook.numbers && hook.enters >= 60,
        "all actual Go To controls and translated labels were exercised");
    std::puts("Go To position tests passed");
}
