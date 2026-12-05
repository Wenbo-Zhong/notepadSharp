#include "PlatformTrash.h"
#ifdef _WIN32
#include <windows.h>
#include <shobjidl.h>
#include <filesystem>

bool platformTrash(const std::string &path,std::string &error,std::string *trashedPath) {
    const HRESULT init = CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    struct Uninit { bool owned; ~Uninit() { if (owned) CoUninitialize(); } } uninit{SUCCEEDED(init)};
    if (FAILED(init) && init != RPC_E_CHANGED_MODE) { error = "无法连接系统回收站。"; return false; }
    IFileOperation *operation = nullptr;
    IShellItem *item = nullptr;
    struct Release {
        IFileOperation *&operation; IShellItem *&item;
        ~Release() { if (item) item->Release(); if (operation) operation->Release(); }
    } release{operation,item};
    HRESULT result = CoCreateInstance(CLSID_FileOperation,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&operation));
    if (SUCCEEDED(result)) result = operation->SetOperationFlags(
        FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT | FOFX_RECYCLEONDELETE);
    if (SUCCEEDED(result)) result = SHCreateItemFromParsingName(std::filesystem::u8path(path).c_str(),nullptr,IID_PPV_ARGS(&item));
    if (SUCCEEDED(result)) result = operation->DeleteItem(item,nullptr);
    if (SUCCEEDED(result)) result = operation->PerformOperations();
    BOOL aborted = TRUE;
    if (SUCCEEDED(result)) result = operation->GetAnyOperationsAborted(&aborted);
    if (FAILED(result) || aborted) { error = "移入回收站失败，文件和编辑内容保留。"; return false; }
    if (trashedPath) trashedPath->clear();
    return true;
}
#else
#include <gio/gio.h>
bool platformTrash(const std::string &path,std::string &error,std::string *trashedPath) {
    GFile *file = g_file_new_for_path(path.c_str());
    GError *failure = nullptr;
    const bool ok = g_file_trash(file,nullptr,&failure);
    g_object_unref(file);
    if (!ok) error = "移入回收站失败："+std::string(failure ? failure->message : "系统未完成操作");
    if (failure) g_error_free(failure);
    if (ok && trashedPath) trashedPath->clear();
    return ok;
}
#endif
