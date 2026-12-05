#include "WorkflowDialog.h"
#include "PlatformLaunch.h"
#include <wx/tokenzr.h>
#ifdef _WIN32
#include <shobjidl.h>
#include <shellapi.h>
#else
#include <wx/generic/filedlgg.h>
#include <gio/gio.h>
#include <gio/gdesktopappinfo.h>
#include "../../src/AssociatedArguments.h"
#endif

#ifdef _WIN32
namespace {
std::wstring wide(const std::string &text) { return wxString::FromUTF8(text).ToStdWstring(); }
std::string folderPath(IShellItem *item) {
    PWSTR path = nullptr; std::string result;
    if (item && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&path))) {
        result = wxString(path).ToStdString(); CoTaskMemFree(path);
    }
    return result;
}
class FolderEvents final : public IFileDialogEvents {
    ULONG references_ = 1;
public:
    std::string directory;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void **out) override {
        if (!out) return E_POINTER;
        *out = iid == IID_IUnknown || iid == IID_IFileDialogEvents ? static_cast<IFileDialogEvents *>(this) : nullptr;
        if (!*out) return E_NOINTERFACE;
        AddRef(); return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    ULONG STDMETHODCALLTYPE Release() override { const auto count = --references_; if (!count) delete this; return count; }
    HRESULT STDMETHODCALLTYPE OnFileOk(IFileDialog *) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnFolderChanging(IFileDialog *,IShellItem *) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnFolderChange(IFileDialog *dialog) override {
        IShellItem *folder = nullptr;
        if (SUCCEEDED(dialog->GetFolder(&folder))) { directory = folderPath(folder); folder->Release(); }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnSelectionChange(IFileDialog *) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnShareViolation(IFileDialog *,IShellItem *,FDE_SHAREVIOLATION_RESPONSE *response) override {
        *response = FDESVR_DEFAULT; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnTypeChange(IFileDialog *) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnOverwrite(IFileDialog *,IShellItem *,FDE_OVERWRITE_RESPONSE *response) override {
        *response = FDEOR_DEFAULT; return S_OK;
    }
};
std::wstring quoteArgument(const std::string &argument) {
    std::wstring result = L"\"",text = wide(argument); size_t slashes = 0;
    for (wchar_t c : text) {
        if (c == L'\\') { ++slashes; continue; }
        result.append(c == L'"' ? slashes*2+1 : slashes,L'\\'); slashes = 0; result += c;
    }
    result.append(slashes*2,L'\\'); result += L'"'; return result;
}
}
#endif

WorkflowDialogResult showWorkflowDialog(wxWindow *parent,const WorkflowDialogRequest &request) {
    WorkflowDialogResult result; result.directory = request.directory;
#ifdef _WIN32
    const auto initialized = CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    IFileDialog *dialog = nullptr;
    auto hr = CoCreateInstance(request.save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&dialog));
    if (SUCCEEDED(hr)) {
        FILEOPENDIALOGOPTIONS options = FOS_FORCEFILESYSTEM|FOS_NOCHANGEDIR|FOS_PATHMUSTEXIST;
        options |= request.save ? FOS_OVERWRITEPROMPT : FOS_FILEMUSTEXIST;
        if (request.multiple) options |= FOS_ALLOWMULTISELECT;
        dialog->SetOptions(options); dialog->SetTitle(wide(request.title).c_str());
        if (!request.name.empty()) dialog->SetFileName(wide(request.name).c_str());
        IShellItem *folder = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(wide(request.directory).c_str(),nullptr,IID_PPV_ARGS(&folder)))) {
            dialog->SetFolder(folder); folder->Release();
        }
        std::vector<std::wstring> owned;
        wxStringTokenizer tokens(wxString::FromUTF8(request.filter),"|");
        while (tokens.HasMoreTokens()) owned.push_back(tokens.GetNextToken().ToStdWstring());
        std::vector<COMDLG_FILTERSPEC> filters;
        for (size_t n = 0;n+1 < owned.size();n += 2) filters.push_back({owned[n].c_str(),owned[n+1].c_str()});
        if (!filters.empty()) dialog->SetFileTypes(filters.size(),filters.data());
        auto *events = new FolderEvents; events->directory = request.directory;
        DWORD cookie = 0;
        const bool subscribed = SUCCEEDED(dialog->Advise(events,&cookie));
        hr = dialog->Show(parent ? static_cast<HWND>(parent->GetHandle()) : nullptr);
        result.accepted = SUCCEEDED(hr);
        if (subscribed) { result.directory = events->directory; dialog->Unadvise(cookie); }
        if (result.accepted && request.multiple && !request.save) {
            IFileOpenDialog *open = nullptr; IShellItemArray *items = nullptr;
            if (SUCCEEDED(dialog->QueryInterface(IID_PPV_ARGS(&open)))) {
                if (SUCCEEDED(open->GetResults(&items))) {
                    DWORD count = 0; items->GetCount(&count);
                    for (DWORD n = 0;n < count;++n) {
                        IShellItem *item = nullptr;
                        if (SUCCEEDED(items->GetItemAt(n,&item))) { result.paths.push_back(folderPath(item)); item->Release(); }
                    }
                    items->Release();
                }
                open->Release();
            }
        } else if (result.accepted) {
            IShellItem *item = nullptr;
            if (SUCCEEDED(dialog->GetResult(&item))) { result.paths.push_back(folderPath(item)); item->Release(); }
        }
        events->Release(); dialog->Release();
    }
    if (FAILED(hr) && hr != HRESULT_FROM_WIN32(ERROR_CANCELLED)) result.error = "无法打开系统文件选择窗口。";
    if (SUCCEEDED(initialized)) CoUninitialize();
#else
    wxGenericFileDialog dialog(parent,wxString::FromUTF8(request.title),wxString::FromUTF8(request.directory),
        wxString::FromUTF8(request.name),wxString::FromUTF8(request.filter),
        request.save ? wxFD_SAVE|wxFD_OVERWRITE_PROMPT : wxFD_OPEN|wxFD_FILE_MUST_EXIST|(request.multiple ? wxFD_MULTIPLE : 0));
    result.accepted = dialog.ShowModal() == wxID_OK;
    result.directory = dialog.GetDirectory().ToStdString();
    if (result.accepted) {
        wxArrayString paths; dialog.GetPaths(paths);
        for (const auto &path : paths) result.paths.push_back(path.ToStdString());
    }
#endif
    return result;
}

bool launchAssociatedTarget(const std::string &target,const std::vector<std::string> &arguments,
    const std::string &directory,std::string &error) {
    error.clear();
    for (const auto &argument : arguments)
        if (argument.find('\0') != std::string::npos) { error = "启动参数不能包含 NUL。"; return false; }
    if (target.empty() || target.find('\0') != std::string::npos) { error = "默认关联目标无效。"; return false; }
#ifdef _WIN32
    std::wstring parameters;
    for (const auto &argument : arguments) { if (!parameters.empty()) parameters += L' '; parameters += quoteArgument(argument); }
    const auto file = wide(target),cwd = wide(directory);
    SHELLEXECUTEINFOW launch{}; launch.cbSize = sizeof(launch); launch.fMask = SEE_MASK_FLAG_NO_UI;
    launch.lpVerb = L"open"; launch.lpFile = file.c_str(); launch.lpParameters = parameters.c_str();
    launch.lpDirectory = cwd.empty() ? nullptr : cwd.c_str(); launch.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&launch)) return true;
    error = "无法启动默认关联程序（系统错误 "+std::to_string(GetLastError())+"）。"; return false;
#else
    GAppInfo *application = nullptr;
    const auto schemeEnd = target.find(':');
    if (schemeEnd != std::string::npos && schemeEnd > 1)
        application = g_app_info_get_default_for_uri_scheme(target.substr(0,schemeEnd).c_str());
    else {
        gboolean uncertain = FALSE;
        std::error_code ec;
        gchar *type = std::filesystem::is_directory(std::filesystem::u8path(target),ec) ?
            g_strdup("inode/directory") : g_content_type_guess(target.c_str(),nullptr,0,&uncertain);
        if (type) { application = g_app_info_get_default_for_type(type,FALSE); g_free(type); }
    }
    if (!application) { error = "系统没有为此目标配置默认程序："+target; return false; }
    const auto *command = g_app_info_get_commandline(application);
    int count = 0; gchar **parsed = nullptr; GError *failure = nullptr;
    if (!command || !g_shell_parse_argv(command,&count,&parsed,&failure)) {
        error = failure ? failure->message : "默认关联命令为空。";
        if (failure) g_error_free(failure);
        g_object_unref(application); return false;
    }
    AssociatedApplicationFields fields; fields.target = target;
    if (const auto *name = g_app_info_get_display_name(application)) fields.name = name;
    GFile *file = g_file_new_for_commandline_arg(target.c_str());
    if (gchar *path = g_file_get_path(file)) { fields.localFile = path; g_free(path); }
    g_object_unref(file);
    if (G_IS_DESKTOP_APP_INFO(application)) {
        auto *desktop = G_DESKTOP_APP_INFO(application);
        if (const auto *path = g_desktop_app_info_get_filename(desktop)) fields.desktopFile = path;
        if (gchar *icon = g_desktop_app_info_get_string(desktop,"Icon")) { fields.icon = icon; g_free(icon); }
    }
    std::vector<std::string> commandArguments,argv;
    for (int n = 0;n < count;++n) commandArguments.emplace_back(parsed[n]);
    const bool expanded = associatedApplicationArguments(commandArguments,fields,arguments,argv,error);
    g_strfreev(parsed); g_object_unref(application);
    return expanded && launchApplicationArguments(argv,error,directory);
#endif
}
