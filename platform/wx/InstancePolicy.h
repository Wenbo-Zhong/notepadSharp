#pragma once
#include "StartupOptions.h"
#include "WorkflowFiles.h"

namespace notepadsharp::wxui {

inline bool useInstancePreference(const StartupOptions &options) {
    return !options.multiInstance && !options.noSession && !options.exportFunctionList &&
           !options.quickPrint && !options.help;
}

inline void applyInstancePreference(StartupOptions &options,int mode,const std::string &sessionExtension) {
    if (!useInstancePreference(options) || (mode != 1 && mode != 2)) return;
    // Keep an explicitly requested session separate from both the running
    // editor and its saved snapshot. Use the same suffix rules as routeOpen.
    const bool session = !options.files.empty() && (options.openSession ||
        std::any_of(options.files.begin(),options.files.end(),[&](const StartupFile &file) {
            return matchesWorkflowExtension(file.path,sessionExtension);
        }));
    if (session) options.noSession = true;
    // For ordinary launches in mode 2, App::acquireStateLock already limits
    // automatic session restore and save to the first instance.
    options.multiInstance = mode == 2 || session;
}

} // namespace notepadsharp::wxui
