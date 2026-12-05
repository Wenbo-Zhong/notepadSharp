#include "App.h"
#include "Scintilla.h"
#include "pugixml.hpp"
#include "NppCommands.h"
#include <charconv>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace {
bool integer(pugi::xml_node node,const char *name,int64_t &value) {
    const auto a = node.attribute(name);
    if (!a) return false;
    const std::string s = a.value();
    const auto result = std::from_chars(s.data(),s.data()+s.size(),value);
    return result.ec == std::errc{} && result.ptr == s.data()+s.size();
}
bool parseMacro(pugi::xml_node node,NamedMacro &out,std::string &error,const ResourceLimits &limits) {
    out.name = node.attribute("name").value();
    if (out.name.empty()) { error = "XML 宏缺少名称。"; return false; }
    FindRequest query; query.cancelled = false; query.unicode = false;
    bool initialized = false,flagsSet = false; int64_t flags = 0; uint64_t used = 0;
    const auto budget = ResourceLimits::mib(limits.macroMemoryMiB);
    for (const auto action : node.children()) {
        int64_t type = -1,message = -1,w = 0,l = 0;
        if (std::string(action.name()) != "Action" || !integer(action,"type",type) ||
            !integer(action,"message",message) || !integer(action,"wParam",w) || !integer(action,"lParam",l) ||
            message < 0 || message > UINT_MAX || w < -1 || (w >= 0 && static_cast<uint64_t>(w) > UINTPTR_MAX) ||
            l < INTPTR_MIN || l > INTPTR_MAX) { error = "XML 宏动作参数无效。"; return false; }
        const std::string text = action.attribute("sParam").value();
        MacroStep step;
        if (type == 0 || type == 1) {
            if (initialized || (type == 1 && !App::macroTextMessage(static_cast<unsigned>(message))) ||
                (type == 0 && (App::macroTextMessage(static_cast<unsigned>(message)) || !text.empty()))) {
                error = "XML 宏文本参数类型无效。"; return false;
            }
            step.message = static_cast<unsigned>(message); step.w = static_cast<uintptr_t>(w);
            step.l = static_cast<intptr_t>(l); step.text = text;
            // Notepad++ stores counted text as UTF-8; do not reuse a codepage-dependent count.
            if (type == 1 && (message == SCI_ADDTEXT || message == SCI_APPENDTEXT)) step.w = text.size();
        } else if (type == 2) {
            const auto command = nppCommandId(w); const auto editorMessage = nppEditorMessage(w);
            if (initialized || message || l || !text.empty() || (!command && !editorMessage)) {
                error = "XML 宏包含不支持的菜单动作："+std::to_string(w); return false;
            }
            step.kind = editorMessage ? 0 : 1; step.message = editorMessage ? editorMessage : command;
        } else if (type == 3) {
            // FindReplaceDlg_rc.h and FindReplaceDlg::execSavedCommand:
            // type 3 carries search command in message and integer value in lParam.
            if (w || (message != 1601 && message != 1602 && message != 1652 && message != 1653 && !text.empty())) {
                error = "XML 搜索宏参数无效。"; return false;
            }
            if (message == 1700) {
                if (initialized || l) { error = "XML 搜索宏初始化顺序无效。"; return false; }
                query = {}; query.cancelled = false; query.unicode = false; query.purge = false;
                initialized = true; flagsSet = false;
                continue;
            }
            if (!initialized) { error = "XML 搜索动作缺少初始化。"; return false; }
            if (message == 1601 || message == 1602 || message == 1652 || message == 1653) {
                if (l) { error = "XML 搜索文本携带无效指针。"; return false; }
                (message == 1601 ? query.find : message == 1602 ? query.replace :
                    message == 1652 ? query.filters : query.directory) = text; continue;
            }
            if (message == 1625) {
                if (l < 0 || l > 2) { error = "XML 搜索模式无效。"; return false; }
                query.extended = l == 1; query.regex = l == 2; continue;
            }
            if (message == 1702) {
                if (l < 0 || (l & ~2047)) {
                    error = "XML 搜索宏包含暂不支持的选项。"; return false;
                }
                flags = l;
                query.wholeWord = l & 1; query.matchCase = l & 2; query.inSelection = l & 128;
                query.purge = l & 4; query.markLine = l & 16; query.recursive = l & 32; query.hidden = l & 64;
                query.wrapAround = l & 256; query.backwards = !(l & 512); query.dotMatchesNewline = l & 1024;
                flagsSet = true; continue;
            }
            if (message != 1701 || !flagsSet) { error = "XML 搜索动作或执行顺序不支持："+std::to_string(message); return false; }
            switch (l) {
            case 1: query.action = query.backwards ? FindAction::Previous : FindAction::Next; break;
            case 1723: query.action = FindAction::Next; query.backwards = false; break;
            case 1721: query.action = FindAction::Previous; query.backwards = true; break;
            case 1608: query.action = FindAction::ReplaceOne; break;
            case 1609: query.action = FindAction::ReplaceAll; break;
            case 1614: query.action = FindAction::Count; break;
            case 1615: query.action = FindAction::MarkAll; break;
            case 1633: query.action = FindAction::ClearMarks; break;
            case 1641: query.action = FindAction::FindAllCurrent; break;
            case 1635: query.action = FindAction::ReplaceAllOpen; query.inSelection = false; break;
            case 1636: query.action = FindAction::FindAllOpen; query.inSelection = false; break;
            case 1656: query.action = FindAction::FindFiles; break;
            case 1660: query.action = FindAction::ReplaceFiles; break;
            case 1665: query.action = FindAction::ReplaceProjects; break;
            case 1666: query.action = FindAction::FindProjects; break;
            default: error = "XML 搜索宏执行动作暂不支持："+std::to_string(l); return false;
            }
            if (l == 1656 || l == 1660 || l == 1665 || l == 1666) {
                query.inSelection = false; query.wrapAround = true; query.backwards = false;
                if (l == 1665 || l == 1666) query.projectMask = static_cast<unsigned>((flags >> 7)&7);
            }
            step.kind = 2; step.query = query; initialized = false;
        } else { error = "XML 宏动作类型不支持："+std::to_string(type); return false; }
        if (step.memoryBytes() > budget-used) { error = "XML 宏超过内存预算。"; return false; }
        used += step.memoryBytes(); out.steps.push_back(std::move(step));
    }
    if (initialized || out.steps.empty() || !App::validateMacroSteps(out.steps,limits)) {
        error = "XML 宏动作不完整、无效或不支持。"; return false;
    }
    return true;
}
}
bool App::readMacroFile(const std::string &path,std::vector<NamedMacro> &macros,std::string &error,const ResourceLimits &limits) {
    std::error_code ec; const auto file = std::filesystem::u8path(path);
    const auto size = std::filesystem::file_size(file,ec);
    const auto budget = ResourceLimits::mib(limits.macroLibraryMiB);
    if (ec || size > budget) { error = "宏文件无法读取或超过设置中的文件预算。"; return false; }
    std::ifstream input(file,std::ios::binary);
    input >> std::ws;
    std::vector<NamedMacro> parsed;
    if (input.peek() != '<' && input.peek() != 0xef) {
        NamedMacro m; m.name = file.stem().u8string();
        if (!readMacroSteps(input,m.steps,limits)) { error = "宏包含无效、超出预算或不支持的动作。"; return false; }
        input >> std::ws;
        if (!input.eof() || m.steps.empty()) { error = "宏文件包含多余内容或没有动作。"; return false; }
        parsed.push_back(std::move(m));
    } else {
        pugi::xml_document xml;
        const auto loaded = xml.load(input,pugi::parse_default,pugi::encoding_utf8);
        const auto root = xml.child("NotepadPlus"); const auto list = root.child("Macros");
        if (!loaded || !root || !list || root.next_sibling() || list.next_sibling("Macros")) {
            error = "shortcuts.xml 缺少有效的 NotepadPlus/Macros。"; return false;
        }
        std::set<std::string> names; uint64_t used = 0;
        for (const auto node : list.children()) {
            NamedMacro m;
            if (std::string(node.name()) != "Macro" || !parseMacro(node,m,error,limits)) return false;
            if (!names.insert(m.name).second) { error = "XML 宏名称重复。"; return false; }
            used += sizeof(NamedMacro)+m.name.size()+1;
            for (const auto &s : m.steps) used += s.memoryBytes();
            if (used > budget) { error = "XML 宏库超过设置中的内存预算。"; return false; }
            parsed.push_back(std::move(m));
        }
        if (parsed.empty()) { error = "XML 宏库没有宏。"; return false; }
    }
    macros = std::move(parsed); return true;
}
