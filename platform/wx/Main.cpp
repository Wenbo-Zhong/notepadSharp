#include "MainFrame.h"
#include "WxStrings.h"
#include "StartupOptions.h"
#include "NativeMessageDialog.h"
#include <wx/dir.h>
#include <wx/filename.h>
#include <wx/stdpaths.h>
#include <cstdio>

namespace {
using notepadsharp::wxui::MainFrame;
using notepadsharp::wxui::U;
using notepadsharp::wxui::W;

class NotepadSharpApp final : public wxApp {
public: bool OnInit() override {
#if wxUSE_PRIVATE_FONTS
    auto resources=wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetPath();
#ifdef __APPLE__
    resources=wxStandardPaths::Get().GetResourcesDir();
    const auto fonts=resources+"/Fonts";
#else
    const auto fonts=resources+"/fonts";
#endif
    wxArrayString files;wxDir::GetAllFiles(fonts,&files,"*.ttf");
    for(const auto &file:files) wxFont::AddPrivateFont(file);
#endif
    std::vector<std::string> arguments; for (int i = 1;i < argc;++i) arguments.push_back(U(argv[i]));
    StartupOptions options; std::string error;
    if (!parseStartupOptions(arguments,options,error)) { showInterfaceMessage(nullptr,W(error),"启动参数",wxOK|wxICON_ERROR); return false; }
    if (options.help) {
        std::fputs(startupHelpText(),stdout);
        help_ = true; return true;
    }
    auto *frame=new MainFrame(options.stateDirectory,
        !options.noSession && !options.exportFunctionList && !options.quickPrint);SetTopWindow(frame);frame->Show();
    frame->ApplyStartup(options);
#ifdef __APPLE__
    for(const auto &file:pendingFiles_) frame->OpenInput(U(file));
    pendingFiles_.clear();
#endif
    return true;
}
    int OnRun() override { return help_ ? 0 : wxApp::OnRun(); }
private:
    bool help_ = false;
#ifdef __APPLE__
public:
    void MacOpenFile(const wxString &file) override {
        if(auto *frame=dynamic_cast<MainFrame*>(GetTopWindow())) frame->OpenInput(U(file));
        else pendingFiles_.push_back(file);
    }
    void MacOpenFiles(const wxArrayString &files) override { for(const auto &file:files) MacOpenFile(file); }
private:
    std::vector<wxString> pendingFiles_;
#endif
};
} // namespace

wxIMPLEMENT_APP(NotepadSharpApp);
