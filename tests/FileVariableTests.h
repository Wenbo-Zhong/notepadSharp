#pragma once
#include <filesystem>
#include "Tools.h"
#include "Printing.h"
#include <cstdio>
#include <vector>

inline void runFileVariableTests() {
    struct Example { std::string file,name,extension; };
    // Expected values come from the original WinAPI rules, not filesystem::stem.
    const std::vector<Example> examples = {
        {"file","file",""},{"file.cpp","file",".cpp"},{"file.test.cpp","file.test",".cpp"},
        {".profile","",".profile"},{".gitignore","",".gitignore"},{".profile.txt",".profile",".txt"},
        {"..profile",".",".profile"},{"...","..","."},{"file.","file","."},{"file..cpp","file.",".cpp"},
        {".","","."},{"..",".","."},
        {"draft.a b","draft.a b",""},{"draft.a b.txt","draft.a b",".txt"},
        {"draft. a","draft. a",""},{"draft.a  b","draft.a  b",""},
        {"sample with space.cpp","sample with space",".cpp"},{"sample with space","sample with space",""},
        {".配置","",".配置"},{"报告.最终 版","报告.最终 版",""},
        {"报告.最终 版.txt","报告.最终 版",".txt"},{"报告.最终.txt","报告.最终",".txt"},
        {"draft.a\tb","draft",".a\tb"},{"draft.a\u00a0b","draft",".a\u00a0b"},
        {"draft.a\u3000b","draft",".a\u3000b"}
    };
    namespace fs = std::filesystem;
    const auto parent = fs::path("parent.with.dots")/"directory with spaces";
    size_t failures = 0;
    for (bool saved : {false,true}) for (const auto &example : examples) {
        ToolContext context;
        context.bufferName = example.file; context.workspace = "unrelated-workspace";
        if (saved) context.file = (parent/fs::u8path(example.file)).u8string();
        const auto full = saved ? context.file : example.file;
        const auto directory = saved ? parent.u8string() : std::string();
        const std::vector<std::string> expected = {
            "program",full,example.file,example.name,example.extension,directory};
        ExternalTool tool; tool.name = "Original file variables";
        tool.commandLine = "program \"$(FULL_CURRENT_PATH)\" \"$(FILE_NAME)\" "
            "\"$(NAME_PART)\" \"$(EXT_PART)\" \"$(CURRENT_DIRECTORY)\"";
        ToolInvocation invocation; std::string error;
        const auto check = [&](bool passed,const char *entry) {
            if (passed) return;
            ++failures;
            std::fprintf(stderr,"[file-variable-parity] %s context=%s file=%s\n",
                entry,saved ? "file-path" : "unsaved",example.file.c_str());
        };
        check(expandTool(tool,context,invocation,error) && invocation.argv == expected,"Run command");
        tool.commandLine.clear(); tool.executable = "program";
        tool.arguments = {"$(FULL_CURRENT_PATH)","$(FILE_NAME)","$(NAME_PART)","$(EXT_PART)","$(CURRENT_DIRECTORY)"};
        check(expandTool(tool,context,invocation,error) && invocation.argv == expected,"structured tool");
        PrintContext print; print.file = full;
        check(print.expand("$(FULL_CURRENT_PATH)|$(FILE_NAME)|$(NAME_PART)|$(EXT_PART)|$(CURRENT_DIRECTORY)",1) ==
            wxString::FromUTF8(full+"|"+example.file+"|"+example.name+"|"+example.extension+"|"+directory),
            "print header/footer");
    }
    require(failures == 0,"original filename variables agree for Run, structured tools and printing");
    ToolContext context; context.file = (parent/".profile").u8string();
    ExternalTool native; native.name = "Native variables"; native.executable = "program";
    native.arguments = {"{name}","{stem}"};
    ToolInvocation invocation; std::string error;
    require(expandTool(native,context,invocation,error) &&
        invocation.argv == std::vector<std::string>{"program",".profile",".profile"},
        "native name and stem variables retain their existing dotfile semantics");
    context.file = (parent/"draft.a b").u8string();
    require(expandTool(native,context,invocation,error) &&
        invocation.argv == std::vector<std::string>{"program","draft.a b","draft"},
        "native stem variable retains its existing space semantics");
}
