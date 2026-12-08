#pragma once
#include "Settings.h"
#include "WorkflowDialog.h"
#include <functional>

namespace notepadsharp::wxui {
using FileDialogHandler = std::function<WorkflowDialogResult(const WorkflowDialogRequest &)>;
using SaveDialogSettings = std::function<bool(const EditorSettings &)>;
using FileDialogError = std::function<void(const std::string &)>;

// Both editor paths use the same directory policy and canceled-dialog state.
WorkflowDialogResult chooseWorkflowFile(wxWindow *parent,WorkflowDialogRequest request,
    EditorSettings settings,const std::string &currentFile,
    const SaveDialogSettings &saveSettings,const FileDialogError &reportError,
    const FileDialogHandler &handler = {});
} // namespace notepadsharp::wxui
