#pragma once
#include <cstdint>
#include <string>
#include <vector>
struct StartupFile {
    std::string path;
    uint64_t line = 1,column = 1;
    uint64_t position = UINT64_MAX;
};
struct StartupOptions {
    std::string stateDirectory,language,customLanguage,title;
    std::vector<StartupFile> files;
    bool noSession = false,multiInstance = false,readOnly = false,monitor = false,monitoringMode = false;
    bool fullReadOnly = false,savingForbidden = false,exportFunctionList = false,quickPrint = false;
    bool hideTabbar = false,alwaysOnTop = false,recursive = false,foldersAsWorkspace = false,openSession = false,help = false;
    int x = 0,y = 0;
    bool hasX = false,hasY = false;
};
// Original short flags apply to every input, regardless of argument order.
// Long position flags retain scoped behavior; -- preserves literal filenames.
bool parseStartupOptions(const std::vector<std::string> &args,StartupOptions &options,std::string &error);
const char *startupHelpText();
