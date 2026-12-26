#include "MainFrame.h"
#include "WxStrings.h"
#include "StartupOptions.h"
#include "NativeMessageDialog.h"
#ifdef _WIN32
#include "InstancePolicy.h"
#include "WindowsInstance.h"
#endif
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
    std::vector<std::string> arguments; for (int i = 1;i < argc;++i) arguments.push_back(U(argv[i]));
    StartupOptions options; std::string error;
    if (!parseStartupOptions(arguments,options,error)) { showInterfaceMessage(nullptr,W(error),"启动参数",wxOK|wxICON_ERROR); return false; }
    if (options.help) {
        std::fputs(startupHelpText(),stdout);
        exitImmediately_ = true; return true;
    }
#ifdef _WIN32
    if (notepadsharp::wxui::useInstancePreference(options)) {
        const auto directory = options.stateDirectory.empty() ?
            U(wxStandardPaths::Get().GetUserConfigDir()+"/NotepadSharp") : options.stateDirectory;
        EditorSettings settings;
        if (loadSettings((std::filesystem::u8path(directory)/"settings.nsp").u8string(),settings))
            notepadsharp::wxui::applyInstancePreference(options,settings.multiInstanceMode,settings.sessionExtension);
    }
    instance_ = std::make_unique<notepadsharp::wxui::WindowsInstance>();
    if (instance_->forwardOrListen(options)) {
        exitImmediately_ = true; return true;
    }
#endif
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
    const bool automation = options.exportFunctionList || options.quickPrint;
    auto *frame=new MainFrame(options.stateDirectory,!options.noSession && !automation);
    SetTopWindow(frame);
    if (!automation) frame->Show();
    frame->ApplyStartup(options);
#ifdef _WIN32
    wxWeakRef<MainFrame> editor(frame);
    instance_->listen([editor] {
        return editor && !editor->IsBeingDeleted() && editor->CanAcceptForwardedFiles();
    },[editor](const StartupOptions &request) {
        if (editor->IsIconized()) editor->Iconize(false);
        if (!editor->IsShown()) editor->Show();
        editor->Raise();
        if (!request.files.empty()) editor->ApplyStartup(request);
    });
#endif
#ifdef __APPLE__
    for(const auto &file:pendingFiles_) frame->OpenInput(U(file));
    pendingFiles_.clear();
#endif
    return true;
}
    int OnRun() override { return exitImmediately_ ? 0 : wxApp::OnRun(); }
#ifdef _WIN32
    int OnExit() override { instance_.reset(); return wxApp::OnExit(); }
#endif
private:
    bool exitImmediately_ = false;
#ifdef _WIN32
    std::unique_ptr<notepadsharp::wxui::WindowsInstance> instance_;
#endif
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
