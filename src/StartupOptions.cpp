#include "StartupOptions.h"
#include <limits>
#include <charconv>
#include <map>
const char *startupHelpText() {
    return
        "notepadSharp [options] [files]\n\n"
        "--help                         显示本说明\n"
        "-multiInst                     独立启动（Windows 默认复用同配置窗口，-nosession 也独立）\n"
        "-nosession                     不恢复、写回上次会话\n"
        "-ro                            以用户只读方式打开输入文件\n"
        "-monitor                       只监视命令行指定的文件\n"
        "-monitoringMode                同时监视会话和后来打开的文件\n"
        "-fullReadOnly                  所有文档初始只读，可手动解除\n"
        "-fullReadOnlySavingForbidden    所有文档只读且禁止保存\n"
        "-export=functionList            导出 <文件名>.result.json 后退出\n"
        "-quickPrint                     直接打印输入文件后退出\n"
        "-notabbar                       隐藏标签栏\n"
        "-alwaysOnTop                    窗口保持置顶\n"
        "-nLINE -cCOLUMN                 行号、列号（从 1 开始），应用于所有输入文件\n"
        "-pUTF8_BYTE_POSITION            UTF-8 字节位置（从 0 开始），优先于行列\n"
        "-lLANGUAGE                      指定内置语言，如 -lcpp\n"
        "-udl=NAME                       指定已定义的自定义语言\n"
        "-xPOSITION -yPOSITION           窗口位置，可为负数\n"
        "-r                             递归打开目录或匹配通配符，如 *.cpp\n"
        "-openFoldersAsWorkspace         将目录作为工作区打开\n"
        "-openSession                    将输入文件作为会话载入\n"
        "-settingsDir=PATH               使用指定配置目录\n"
        "--state-dir PATH                同 -settingsDir=PATH\n"
        "-titleAdd=TEXT                  追加窗口标题\n"
        "--line N / --line=N             设置后续输入文件的行号\n"
        "--column N / --column=N         设置后续输入文件的列号\n"
        "--                             后续参数均按文件名处理（包括以 - 开头的文件）\n\n"
        "路径或名称含空格时使用引号。例如：\n"
        "notepadSharp -nosession -n12 -c3 \"example.cpp\"\n"
        "notepadSharp -export=functionList \"example.py\"\n"
        "notepadSharp -- \"-notes.txt\"\n";
}
namespace {
bool number(const std::string &s,uint64_t &value,bool zero = false) {
    if (s.empty()) return false;
    value = 0;
    for (char c : s) {
        if (c < '0' || c > '9' || value > (std::numeric_limits<uint64_t>::max()-(c-'0'))/10) return false;
        value = value*10+c-'0';
    }
    return zero || value != 0;
}
}
bool parseStartupOptions(const std::vector<std::string> &args,StartupOptions &options,std::string &error) {
    error.clear(); StartupOptions parsed;
    uint64_t line = 1,column = 1,originalLine = 0,originalColumn = 0,position = UINT64_MAX; bool literal = false;
    for (size_t i = 0;i < args.size();++i) {
        const auto &arg = args[i];
        if (arg == "--" && !literal) { literal = true; continue; }
        if (!literal && arg == "--state-dir") {
            if (++i >= args.size() || args[i].empty()) { error = "--state-dir 需要目录。"; return false; }
            parsed.stateDirectory = args[i]; continue;
        }
        if (!literal) {
            const std::map<std::string,bool *> flags = {
                {"-multiInst",&parsed.multiInstance},{"-nosession",&parsed.noSession},{"-ro",&parsed.readOnly},
                {"-monitor",&parsed.monitor},{"-notabbar",&parsed.hideTabbar},{"-alwaysOnTop",&parsed.alwaysOnTop},
                {"-monitoringMode",&parsed.monitoringMode},{"-fullReadOnly",&parsed.fullReadOnly},
                {"-fullReadOnlySavingForbidden",&parsed.savingForbidden},{"-export=functionList",&parsed.exportFunctionList},
                {"-quickPrint",&parsed.quickPrint},
                {"-r",&parsed.recursive},{"-openFoldersAsWorkspace",&parsed.foldersAsWorkspace},
                {"-openSession",&parsed.openSession},{"--help",&parsed.help}};
            if (const auto found = flags.find(arg);found != flags.end()) { *found->second = true; continue; }
            bool stringOption = false;
            for (const auto &entry : {std::pair<const char *,std::string *>{"-settingsDir=",&parsed.stateDirectory},
                {"-titleAdd=",&parsed.title},{"-udl=",&parsed.customLanguage}}) {
                const std::string prefix = entry.first;
                if (arg.compare(0,prefix.size(),prefix) == 0) {
                    *entry.second = arg.substr(prefix.size());
                    if (entry.second->empty()) { error = prefix+"需要非空内容。"; return false; }
                    stringOption = true; break;
                }
            }
            if (stringOption) continue;
            if (arg.size() > 2 && arg[0] == '-' && arg[1] == 'l') { parsed.language = arg.substr(2); continue; }
            if (arg.size() >= 2 && arg[0] == '-' && std::string("ncpxy").find(arg[1]) != std::string::npos) {
                auto value = arg.substr(2);
                if (value.empty() && ++i < args.size()) value = args[i];
                if (arg[1] == 'x' || arg[1] == 'y') {
                    int coordinate = 0;
                    const auto result = std::from_chars(value.data(),value.data()+value.size(),coordinate);
                    if (value.empty() || result.ec != std::errc{} || result.ptr != value.data()+value.size()) {
                        error = "窗口坐标需要整数。"; return false;
                    }
                    (arg[1] == 'x' ? parsed.x : parsed.y) = coordinate;
                    (arg[1] == 'x' ? parsed.hasX : parsed.hasY) = true;
                } else {
                    auto &target = arg[1] == 'n' ? originalLine : arg[1] == 'c' ? originalColumn : position;
                    if (!number(value,target,arg[1] == 'p') || target > INT64_MAX) { error = "行列或字节位置无效。"; return false; }
                }
                continue;
            }
        }
        if (!literal && (arg == "--line" || arg == "--column" || arg.compare(0,7,"--line=") == 0 ||
                         arg.compare(0,9,"--column=") == 0)) {
            const bool isLine = arg == "--line" || arg.compare(0,7,"--line=") == 0;
            std::string value;
            if (arg == "--line" || arg == "--column") {
                if (++i >= args.size()) { error = "行列选项需要正整数。"; return false; } value = args[i];
            } else value = arg.substr(arg[1] == '-' ? (isLine ? 7 : 9) : 2);
            if (!number(value,isLine ? line : column)) { error = "行列选项需要从 1 开始的正整数。"; return false; }
            continue;
        }
        if (!literal && !arg.empty() && arg[0] == '-') { error = "未知选项："+arg+"；特殊文件名请放在 -- 后。"; return false; }
        if (arg.empty() || arg.find('\0') != std::string::npos) { error = "文件路径无效。"; return false; }
        parsed.files.push_back({arg,line,column});
    }
    for (auto &file : parsed.files) {
        if (originalLine) file.line = originalLine;
        if (originalColumn) file.column = originalColumn;
        file.position = position;
    }
    options = std::move(parsed); return true;
}
