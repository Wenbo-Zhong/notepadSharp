#include "FileWorkflow.h"
#include "WorkflowFiles.h"
#include "WxStrings.h"
#include <wx/confbase.h>
#include <wx/filefn.h>
#include <filesystem>
#include <utility>

namespace notepadsharp::wxui {
WorkflowDialogResult chooseWorkflowFile(wxWindow *parent,WorkflowDialogRequest request,
    EditorSettings settings,const std::string &currentFile,
    const SaveDialogSettings &saveSettings,const FileDialogError &reportError,
    const FileDialogHandler &handler) {
    request.directory = fileDialogDirectory(settings,currentFile,std::filesystem::current_path().u8string(),
        [](const std::string &path) { return U(wxExpandEnvVars(W(path))); });
    auto result = handler ? handler(request) : showWorkflowDialog(parent,request);
    if (!result.error.empty() && reportError) reportError(result.error);
    std::error_code ec;
    if (saveSettings && settings.openSaveDirectoryMode == 1 && !result.directory.empty() &&
        std::filesystem::is_directory(std::filesystem::u8path(result.directory),ec)) {
        auto updated = settings; updated.lastDialogDirectory = result.directory;
        if (saveSettings(updated)) wxSetWorkingDirectory(W(result.directory));
    }
    return result;
}
} // namespace notepadsharp::wxui
