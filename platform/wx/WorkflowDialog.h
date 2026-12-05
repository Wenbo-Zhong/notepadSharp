#pragma once
#include <wx/wx.h>
#include <string>
#include <vector>

struct WorkflowDialogRequest {
    std::string title,directory,name,filter;
    bool save = false,multiple = false;
};
struct WorkflowDialogResult {
    std::vector<std::string> paths;
    std::string directory,error;
    bool accepted = false;
};
WorkflowDialogResult showWorkflowDialog(wxWindow *parent,const WorkflowDialogRequest &request);
bool launchAssociatedTarget(const std::string &target,const std::vector<std::string> &arguments,
    const std::string &directory,std::string &error);
