#include "WorkflowDialog.h"
#import <Cocoa/Cocoa.h>
#include <wx/filename.h>
#include <wx/utils.h>
#include <wx/tokenzr.h>

namespace {
NSString *nativeString(const std::string &value) { return [NSString stringWithUTF8String:value.c_str()]; }
std::string stringValue(NSString *value) { return value ? std::string(value.UTF8String) : std::string(); }
}

WorkflowDialogResult showWorkflowDialog(wxWindow *,const WorkflowDialogRequest &request) {
    @autoreleasepool {
        WorkflowDialogResult result;
        NSSavePanel *panel = request.save ? [NSSavePanel savePanel] : [NSOpenPanel openPanel];
        panel.title = nativeString(request.title);
        panel.canCreateDirectories = YES;
        panel.directoryURL = [NSURL fileURLWithPath:nativeString(request.directory) isDirectory:YES];
        panel.nameFieldStringValue = nativeString(request.name);
        if (!request.save) {
            NSOpenPanel *open = (NSOpenPanel *)panel;
            open.canChooseFiles = YES; open.canChooseDirectories = NO;
            open.allowsMultipleSelection = request.multiple;
        }
        // The first filter is the preferred type. Empty means all file types.
        const auto first = request.filter.find('|'),last = first == std::string::npos ? first : request.filter.find('|',first+1);
        const auto patterns = first == std::string::npos ? "*" : request.filter.substr(first+1,last-first-1);
        NSMutableArray<NSString *> *extensions = [NSMutableArray array];
        wxStringTokenizer tokens(wxString::FromUTF8(patterns),";");
        bool all = false;
        while (tokens.HasMoreTokens()) {
            auto pattern = tokens.GetNextToken();
            if (pattern == "*" || pattern == "*.*") all = true;
            else if (pattern.StartsWith("*.")) [extensions addObject:nativeString(pattern.Mid(2).ToStdString())];
        }
        if (!all && extensions.count) panel.allowedFileTypes = extensions;
        panel.allowsOtherFileTypes = YES;
        result.accepted = [panel runModal] == NSModalResponseOK;
        // directoryURL remains the folder the user actually browsed on Cancel too.
        result.directory = stringValue(panel.directoryURL.path);
        if (result.accepted) {
            if (request.save) result.paths.push_back(stringValue(panel.URL.path));
            else for (NSURL *url in ((NSOpenPanel *)panel).URLs) result.paths.push_back(stringValue(url.path));
        }
        return result;
    }
}

bool launchAssociatedTarget(const std::string &target,const std::vector<std::string> &arguments,
    const std::string &,std::string &error) {
    @autoreleasepool {
        error.clear();
        if (target.empty() || target.find('\0') != std::string::npos) { error = "默认关联目标无效。"; return false; }
        NSMutableArray<NSString *> *parameters = [NSMutableArray array];
        for (const auto &value : arguments) {
            if (value.find('\0') != std::string::npos) { error = "启动参数不能包含 NUL。"; return false; }
            [parameters addObject:nativeString(value)];
        }
        const auto colon = target.find(':');
        NSURL *url = colon != std::string::npos && colon > 1 ?
            [NSURL URLWithString:nativeString(target)] : [NSURL fileURLWithPath:nativeString(target)];
        NSWorkspace *workspace = [NSWorkspace sharedWorkspace];
        NSURL *application = [workspace URLForApplicationToOpenURL:url];
        if (!url || !application) { error = "系统没有为此目标配置默认程序："+target; return false; }
        // Launch Services passes both the URL and argv to the associated application.
        NSError *failure = nil;
        NSRunningApplication *launched = [workspace openURLs:@[url] withApplicationAtURL:application
            options:NSWorkspaceLaunchDefault configuration:@{NSWorkspaceLaunchConfigurationArguments:parameters}
            error:&failure];
        if (launched) return true;
        error = failure ? stringValue(failure.localizedDescription) : "默认关联程序启动失败。";
        return false;
    }
}
