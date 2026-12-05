#pragma once
#include "CommandTrust.h"
#include "hmac.h"
#include "sha256.h"

inline void runCommandTrustTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    require(hmac<SHA256>("Hi There",std::string(20,'\x0b')) ==
        "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7",
        "configuration HMAC matches RFC 4231 SHA256 test vector");
    require(hmac<SHA256>("Test Using Larger Than Block-Size Key - Hash Key First",std::string(131,'\xaa')) ==
        "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54",
        "configuration HMAC hashes overlong keys before padding");
    const auto root = temp/"command-trust"; fs::remove_all(root); fs::create_directories(root);
    const auto path = (root/"工具.nst").u8string();
    std::string error,loaded;
    ToolSettings settings; ExternalTool tool;
    tool.name = "示例"; tool.executable = "echo"; tool.arguments = {"checked"};
    settings.tools.push_back(tool);
    require(saveToolSettings(path,settings,error,{},&loaded) &&
        CommandTrust::verify(path,loaded,1048576,error),"application-written tools are signed for this machine");
    ToolSettings reopened; std::string restarted;
    require(loadToolSettings(path,reopened,{},&restarted) && restarted == loaded &&
        CommandTrust::verify(path,restarted,1048576,error),"restart binds parsed commands to the same signed bytes");
    fs::remove(fs::u8path(path+".hmac"));
    require(!CommandTrust::verify(path,loaded,1048576,error),"missing trust record blocks execution");
    std::string bytes;
    require(readFileBounded(path,1048576,bytes,error) && CommandTrust::approve(path,bytes,error),
        "explicit review approves the exact file bytes");
    const auto original = bytes;
    bytes.replace(bytes.find("checked"),7,"changed");
    require(writeFileAtomic(path,bytes,error) && !CommandTrust::verify(path,loaded,1048576,error),
        "valid but externally changed tool configuration blocks cached execution");
    require(!CommandTrust::approve(path,original,error),"cannot approve an obsolete review snapshot");
    require(CommandTrust::approve(path,bytes,error) && !CommandTrust::verify(path,loaded,1048576,error),
        "signing a changed file cannot authorize stale commands already in memory");
    require(loadToolSettings(path,reopened,{},&restarted) &&
        reopened.tools.front().arguments == std::vector<std::string>{"changed"} &&
        CommandTrust::verify(path,restarted,1048576,error),"reloaded reviewed commands become executable");
    require(writeFileAtomic(path+".hmac","NotepadSharpCommandTrust1\n"+hmac<SHA256>(bytes,"another-machine")+"\n",error) &&
        !CommandTrust::verify(path,restarted,1048576,error),"signature from another machine is rejected");
    {
        TestHost h; h.configPath=(root/"macro-state").u8string(); App app(h); h.observer=&app; app.start();
        MacroStep step; step.message=SCI_REPLACESEL; step.text="first";
        require(app.saveNamedMacro("检查",{step}),"new macro library is signed after saving");
        h.text(""); require(app.runNamedMacro("检查") && h.text()=="first","signed macro executes");
        const auto macroPath=(fs::u8path(h.configPath)/"macros.nsl").u8string();
        fs::remove(fs::u8path(macroPath+".hmac"));
        h.text(""); std::vector<MacroStep> steps;
        require(!app.runNamedMacro("检查") && !app.namedMacro("检查",steps) && h.text().empty() &&
            h.lastAlert.find("确认宏与工具配置") != std::string::npos,
            "missing macro HMAC blocks both ordinary and paged named-macro entry points");
        require(!app.saveNamedMacro("其它",{step}),"saving a new macro cannot silently authorize old unreviewed commands");
        require(app.approveMacroLibrary(error),"explicit macro approval enables existing library");
        require(readFileBounded(macroPath,1048576,bytes,error),"read macro review snapshot");
        const auto old = bytes; bytes.replace(bytes.find("first"),5,"second");
        require(writeFileAtomic(macroPath,bytes,error) && !app.runNamedMacro("检查") &&
            !app.approveMacroLibrary(error,&old),"external edit blocks execution and obsolete approval");
        require(app.approveMacroLibrary(error,&bytes) && app.runNamedMacro("检查") && h.text()=="second",
            "approval reloads and executes the reviewed new macro, not the previous cached one");
        require(writeFileAtomic(macroPath,"broken",error) && !app.approveMacroLibrary(error) &&
            app.macroNames() == std::vector<std::string>{"检查"},
            "invalid edited macro cannot be approved and preserves the loaded library");
        require(writeFileAtomic(macroPath,bytes,error),"restore reviewed fixture for restart");
    }
    {
        TestHost h; h.configPath=(root/"macro-state").u8string(); App app(h); h.observer=&app; app.start();
        h.text(""); require(app.runNamedMacro("检查") && h.text()=="second",
            "reviewed macro signature and parsed contents survive application restart");
    }
}
