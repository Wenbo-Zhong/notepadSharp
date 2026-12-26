#pragma once
#include "InstancePolicy.h"
#include <stdexcept>

inline void runInstancePolicyTests() {
    using namespace notepadsharp::wxui;
    const auto check = [](bool ok) {
        if (!ok) throw std::runtime_error("Startup instance preference failed");
    };
    const auto launch = [&](int mode,const std::vector<std::string> &args,const std::string &suffix = ".nss") {
        StartupOptions options;
        std::string error;
        check(parseStartupOptions(args,options,error));
        applyInstancePreference(options,mode,suffix);
        return options;
    };
    for (int mode : {-1,0,1,3}) {
        check(!launch(mode,{}).multiInstance);
        check(!launch(mode,{"file.txt"}).multiInstance);
    }
    check(!launch(0,{"shared.nss"}).multiInstance);
    check(!launch(1,{"session.nss"},"").multiInstance);
    check(!launch(1,{"session.nss.txt"}).multiInstance);
    auto session = launch(1,{"-settingsDir=配置 目录","-n10","中文.txt","session.NSS"},"nss");
    check(session.multiInstance && session.noSession && !session.openSession &&
          session.stateDirectory == "配置 目录" && session.files.size() == 2 && session.files[0].line == 10);
    session = launch(1,{"-openSession","old.xml"},"");
    check(session.openSession && session.multiInstance && session.noSession);
    check(launch(2,{}).multiInstance && !launch(2,{}).noSession);
    check(launch(2,{"ordinary.txt"}).multiInstance && !launch(2,{"ordinary.txt"}).noSession);
    for (int mode : {0,1,2}) {
        const auto independent = launch(mode,{"-multiInst","session.nss"});
        check(independent.multiInstance && !independent.noSession);
        const auto noSession = launch(mode,{"-nosession","session.nss"});
        check(noSession.noSession && !noSession.multiInstance);
        const auto print = launch(mode,{"-quickPrint","session.nss"});
        const auto functions = launch(mode,{"-export=functionList","session.nss"});
        check(print.quickPrint && !print.multiInstance && !print.noSession);
        check(functions.exportFunctionList && !functions.multiInstance && !functions.noSession);
    }
}
