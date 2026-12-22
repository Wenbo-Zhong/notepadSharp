#include "Tools.h"
#include "AtomicFile.h"
#include "CommandTrust.h"
#include "TextEncoding.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>

OriginalFileNameParts originalFileNameParts(const std::string &fileName) {
    // PathFindExtensionW/PathCchFindExtension treat a leading dot as an extension
    // and clear the candidate only on an ASCII space or Windows path separator.
    size_t extension = std::string::npos;
    for (size_t i = 0;i < fileName.size();++i) {
        if (fileName[i] == '.') extension = i;
        else if (fileName[i] == ' ' || fileName[i] == '\\') extension = std::string::npos;
    }
    if (extension == std::string::npos) return {fileName,{}};
    return {fileName.substr(0,extension),fileName.substr(extension)};
}

namespace {
bool validText(const std::string &text,size_t maximum,bool singleLine = false) {
    std::string bytes,error;
    return text.size() <= maximum && text.find('\0') == std::string::npos &&
           (!singleLine || text.find_first_of("\r\n") == std::string::npos) &&
           TextEncoding::encode(text,"UTF-8",bytes,error);
}
bool expand(const std::string &source,const ToolContext &context,std::string &result,std::string &error,
            size_t maximum,bool original = false) {
    const auto path = std::filesystem::u8path(context.file),app = std::filesystem::u8path(context.appPath);
    const auto dir = context.file.empty() ? context.workspace : path.parent_path().u8string();
    const auto buffer = std::filesystem::u8path(context.file.empty() ? context.bufferName : context.file);
    const auto parts = originalFileNameParts(buffer.filename().u8string());
    const std::map<std::string,std::string> values = {
        {"file",context.file},{"dir",dir},{"name",path.filename().u8string()},{"stem",path.stem().u8string()},
        {"workspace",context.workspace},{"selection",context.selection},
        {"line",std::to_string(context.line)},{"column",std::to_string(context.column)},
        {"FULL_CURRENT_PATH",buffer.u8string()},{"CURRENT_DIRECTORY",buffer.parent_path().u8string()},
        {"FILE_NAME",buffer.filename().u8string()},{"NAME_PART",parts.name},
        {"EXT_PART",parts.extension},
        {"CURRENT_WORD",context.selection.empty() ? context.word : context.selection},{"CURRENT_LINESTR",context.lineText},
        {"CURRENT_LINE",std::to_string(context.line ? context.line-1 : 0)},
        {"CURRENT_COLUMN",std::to_string(context.column ? context.column-1 : 0)},
        {"NPP_DIRECTORY",app.parent_path().u8string()},{"NPP_FULL_FILE_PATH",context.appPath}
    };
    std::string input;
    // Notepad++ expands Windows environment variables before its own variables.
    for (size_t i = 0;i < source.size();) {
        if (original && source[i] == '%') {
            const auto end = source.find('%',i+1);
            if (end != std::string::npos) {
                const auto key = source.substr(i+1,end-i-1);
                if (const char *value = std::getenv(key.c_str())) input += value;
                else input.append(source,i,end-i+1);
                i = end+1;
            } else input += source[i++];
        } else input += source[i++];
        if (input.size() > maximum) { error = "工具命令超过配置的展开预算。"; return false; }
    }
    for (size_t i = 0; i < input.size();) {
        const char c = input[i++];
        const bool npp = c == '$' && i < input.size() && input[i] == '(';
        if (npp || (!original && c == '{' && (i == input.size() || input[i] != '{'))) {
            if (npp) ++i;
            const auto end = input.find(npp ? ')' : '}',i);
            const auto key = end == std::string::npos ? std::string() : input.substr(i,end-i);
            const auto value = values.find(key);
            if (original && npp && (end == std::string::npos || value == values.end())) {
                // Original Run preserves unrecognized text and resumes at '('.
                result += c; --i;
            } else {
              if (end == std::string::npos) { error = "工具参数包含未闭合占位符。"; return false; }
              if (value == values.end()) { error = "未知工具占位符："+key+"。"; return false; }
              if (key == "selection" && (context.selectionTooLarge || context.selectionUnsupported)) {
                error = "选区占位符需要预算内的一个普通选区。"; return false;
              }
              if ((key == "CURRENT_WORD" && (context.selectionTooLarge || context.selectionUnsupported ||
                (context.selection.empty() && context.wordTooLarge))) || (key == "CURRENT_LINESTR" && context.lineTooLarge)) {
                error = "当前单词或行超过工具输入预算，请在设置中调整。"; return false;
              }
              if (context.file.empty() && (key == "file" || key == "name" || key == "stem")) {
                error = "此工具需要先保存当前文件。"; return false;
              }
              if (key == "workspace" && context.workspace.empty()) { error = "此工具需要先打开文件夹工作区。"; return false; }
              result += value->second; i = end+1;
            }
        } else if (!original && (c == '{' || c == '}') && i < input.size() && input[i] == c) {
            result += c; ++i;
        } else if (!original && c == '}') { error = "字面花括号请写为 {{ 或 }}。"; return false; }
        else result += c;
        if (result.size() > maximum) { error = "工具命令超过配置的展开预算。"; return false; }
    }
    if (!validText(result,maximum)) { error = "工具参数不能包含 NUL 或无效 UTF-8。"; return false; }
    return true;
}
bool commandArguments(const std::string &line,std::vector<std::string> &argv,std::string &error,
                      bool requireProgram = true) {
    size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        if (i == line.size()) break;
        bool quoted = false;
        std::string value;
        while (i < line.size() && (quoted || (line[i] != ' ' && line[i] != '\t'))) {
            size_t slashes = 0;
            while (i < line.size() && line[i] == '\\') { ++slashes; ++i; }
            if (i < line.size() && line[i] == '"') {
                value.append(slashes/2,'\\');
                if (slashes%2) { value += '"'; ++i; }
                else if (quoted && i+1 < line.size() && line[i+1] == '"') { value += '"'; i += 2; }
                else { quoted = !quoted; ++i; }
            } else {
                value.append(slashes,'\\');
                if (i < line.size() && (quoted || (line[i] != ' ' && line[i] != '\t'))) value += line[i++];
            }
        }
        if (quoted) { error = "原版工具命令行包含未闭合引号。"; return false; }
        argv.push_back(std::move(value));
    }
    if (requireProgram && (argv.empty() || argv.front().empty())) { error = "工具程序路径为空。"; return false; }
    return true;
}
}
void toolContextText(const std::string &text,size_t caret,ToolContext &context,const ResourceLimits &limits) {
    caret = std::min(caret,text.size());
    const auto before = caret ? text.find_last_of("\r\n",caret-1) : std::string::npos;
    const size_t start = before == std::string::npos ? 0 : before+1;
    context.lineCaretBytes = caret-start;
    const auto after = text.find_first_of("\r\n",caret);
    size_t end = after == std::string::npos ? text.size() : after+1;
    if (after != std::string::npos && text[after] == '\r' && end < text.size() && text[end] == '\n') ++end;
    const auto maximum = ResourceLimits::mib(limits.toolInputMiB);
    context.lineTooLarge = end-start > maximum;
    if (!context.lineTooLarge) context.lineText = text.substr(start,end-start);
    const auto word = [](unsigned char c) { return c >= 128 || std::isalnum(c) || c == '_'; };
    size_t a = caret,b = caret;
    while (a && word(static_cast<unsigned char>(text[a-1]))) --a;
    while (b < text.size() && word(static_cast<unsigned char>(text[b]))) ++b;
    context.wordTooLarge = b-a > maximum;
    if (!context.wordTooLarge) context.word = text.substr(a,b-a);
}
bool validateToolSettings(const ToolSettings &settings,const ResourceLimits &limits) {
    if (!validateResourceLimits(limits)) return false;
    const auto maximum = ResourceLimits::mib(limits.externalSettingsMiB);
    const auto &p = settings.print;
    if (settings.tools.size() > maximum/sizeof(ExternalTool) || p.paper < 1 || p.paper > 150 ||
        p.left < 0 || p.top < 0 || p.right < 0 || p.bottom < 0 ||
        p.left > 100 || p.top > 100 || p.right > 100 || p.bottom > 100) return false;
    if (p.colourMode < 0 || p.colourMode > 4) return false;
    for (const auto *band : {&p.header,&p.footer}) {
        if (band->size < 0 || band->size > 200 || band->style < 0 || band->style > 3 ||
            !validText(band->font,maximum,true) || !validText(band->left,maximum,true) ||
            !validText(band->middle,maximum,true) || !validText(band->right,maximum,true) ||
            band->font.size()+band->left.size()+band->middle.size()+band->right.size() > maximum/2) return false;
    }
    std::set<std::string> names;
    uint64_t total = 0;
    for (const auto &tool : settings.tools) {
        if (tool.name.empty() || (tool.executable.empty() && tool.commandLine.empty()) ||
            (!tool.commandLine.empty() && (!tool.executable.empty() || !tool.arguments.empty())) ||
            !validText(tool.name,maximum,true) || !validText(tool.executable,maximum,true) ||
            !validText(tool.directory,maximum,true) || !validText(tool.commandLine,maximum,true) ||
            !validText(tool.folder,maximum,true) || tool.arguments.size() > maximum/sizeof(std::string) ||
            !names.insert(tool.name).second) return false;
        total += sizeof(tool)+tool.name.size()+tool.executable.size()+tool.directory.size()+tool.commandLine.size()+tool.folder.size();
        for (const auto &argument : tool.arguments) {
            if (!validText(argument,maximum,true)) return false;
            total += sizeof(argument)+argument.size();
        }
        if (total > maximum) return false;
    }
    return true;
}
bool loadToolSettings(const std::string &path,ToolSettings &settings,const ResourceLimits &limits,std::string *loadedSignature) {
    std::string bytes,error;
    if (!readFileBounded(path,ResourceLimits::mib(limits.externalSettingsMiB)*2,bytes,error) ||
        !parseToolSettings(bytes,settings,limits)) return false;
    if (loadedSignature) *loadedSignature = CommandTrust::signature(bytes);
    return true;
}
bool parseToolSettings(const std::string &bytes,ToolSettings &settings,const ResourceLimits &limits) {
    const auto maximum = ResourceLimits::mib(limits.externalSettingsMiB);
    if (bytes.size() > maximum*2) return false;
    std::istringstream in(bytes);
    std::string magic; std::getline(in,magic);
    ToolSettings value; size_t count = 0;
    auto &p = value.print;
    if ((magic != "NotepadSharpTools1" && magic != "NotepadSharpTools2" && magic != "NotepadSharpTools3" && magic != "NotepadSharpTools4") ||
        !(in >> p.paper >> p.landscape >> p.left >> p.top >> p.right >> p.bottom)) return false;
    if (magic != "NotepadSharpTools1" && !(in >> p.syntaxColours)) return false;
    if (magic == "NotepadSharpTools4") {
        if (!(in >> p.lineNumbers >> p.formFeedPageBreak >> p.colourMode)) return false;
        for (auto *band : {&p.header,&p.footer})
            if (!(in >> std::quoted(band->left) >> std::quoted(band->middle) >> std::quoted(band->right) >>
                std::quoted(band->font) >> band->style >> band->size)) return false;
    }
    if (!(in >> count) || count > maximum/sizeof(ExternalTool)) return false;
    for (size_t i = 0; i < count; ++i) {
        ExternalTool tool; size_t arguments;
        if (!(in >> std::quoted(tool.name) >> std::quoted(tool.executable) >> std::quoted(tool.directory))) return false;
        if ((magic == "NotepadSharpTools3" || magic == "NotepadSharpTools4") &&
            !(in >> std::quoted(tool.commandLine) >> std::quoted(tool.folder))) return false;
        if (!(in >> arguments) || arguments > maximum/sizeof(std::string)) return false;
        for (size_t j = 0; j < arguments; ++j) {
            std::string argument; if (!(in >> std::quoted(argument))) return false;
            tool.arguments.push_back(std::move(argument));
        }
        value.tools.push_back(std::move(tool));
    }
    in >> std::ws;
    if (!in.eof() || !validateToolSettings(value,limits)) return false;
    settings = std::move(value); return true;
}
bool serializeToolSettings(const ToolSettings &settings,std::string &bytes,std::string &error,const ResourceLimits &limits) {
    error.clear();
    if (!validateToolSettings(settings,limits)) { error = "工具配置无效或超过资源预算。"; return false; }
    std::ostringstream out;
    const auto &p = settings.print;
    out << "NotepadSharpTools4\n" << p.paper << ' ' << p.landscape << ' ' << p.left << ' ' << p.top << ' '
        << p.right << ' ' << p.bottom << ' ' << p.syntaxColours << '\n'
        << p.lineNumbers << ' ' << p.formFeedPageBreak << ' ' << p.colourMode << '\n';
    for (const auto *band : {&p.header,&p.footer})
        out << std::quoted(band->left) << ' ' << std::quoted(band->middle) << ' ' << std::quoted(band->right) << ' '
            << std::quoted(band->font) << ' ' << band->style << ' ' << band->size << '\n';
    out << settings.tools.size() << '\n';
    for (const auto &tool : settings.tools) {
        out << std::quoted(tool.name) << ' ' << std::quoted(tool.executable) << ' ' << std::quoted(tool.directory) << ' '
            << std::quoted(tool.commandLine) << ' ' << std::quoted(tool.folder) << '\n' << tool.arguments.size() << '\n';
        for (const auto &argument : tool.arguments) out << std::quoted(argument) << '\n';
    }
    bytes = out.str(); return true;
}
bool saveToolSettings(const std::string &path,const ToolSettings &settings,std::string &error,const ResourceLimits &limits,std::string *savedSignature) {
    std::string bytes;
    if (!serializeToolSettings(settings,bytes,error,limits)) return false;
    if (!writeFileAtomic(path,bytes,error) || !CommandTrust::approve(path,bytes,error)) return false;
    if (savedSignature) *savedSignature = CommandTrust::signature(bytes);
    return true;
}
bool expandTool(const ExternalTool &tool,const ToolContext &context,ToolInvocation &invocation,std::string &error,const ResourceLimits &limits) {
    error.clear();
    ToolSettings settings; settings.tools.push_back(tool);
    if (!validateToolSettings(settings,limits)) { error = "工具配置无效或超过资源预算。"; return false; }
    const auto maximum = ResourceLimits::kib(limits.externalCommandKiB);
    ToolInvocation result;
    if (!tool.commandLine.empty()) {
        // RunDlg extracts the executable before expanding its variables. An
        // expanded path containing spaces must still remain one executable.
        const auto start = tool.commandLine.find_first_not_of(" \t");
        size_t end = start;
        bool quoted = false;
        if (start != std::string::npos) {
            for (;end < tool.commandLine.size();++end) {
                if (tool.commandLine[end] == '"') quoted = !quoted;
                if (!quoted && (tool.commandLine[end] == ' ' || tool.commandLine[end] == '\t')) break;
            }
        }
        std::vector<std::string> executable;
        if (start == std::string::npos ||
            !commandArguments(tool.commandLine.substr(start,end-start),executable,error)) {
            if (error.empty()) error = "工具程序路径为空。";
            return false;
        }
        std::string program,arguments;
        if (!expand(executable.front(),context,program,error,maximum,true) || program.empty()) {
            if (error.empty()) error = "工具程序路径为空。";
            return false;
        }
        result.argv.push_back(std::move(program));
        if (!expand(tool.commandLine.substr(end),context,arguments,error,maximum,true) ||
            !commandArguments(arguments,result.argv,error,false)) return false;
    } else {
        std::string executable;
        if (!expand(tool.executable,context,executable,error,maximum) || executable.empty()) return false;
        result.argv.push_back(std::move(executable));
        for (const auto &argument : tool.arguments) {
            std::string value; if (!expand(argument,context,value,error,maximum)) return false;
            result.argv.push_back(std::move(value));
        }
    }
    uint64_t total = result.argv.size()*sizeof(std::string);
    for (const auto &value : result.argv) total += value.size()+1;
    if (total > maximum) { error = "工具命令超过配置的展开预算。"; return false; }
    if (!expand(tool.directory,context,result.directory,error,maximum,!tool.commandLine.empty())) return false;
    invocation = std::move(result); return true;
}
