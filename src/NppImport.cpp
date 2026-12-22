#include "NppImport.h"
#include "NppSearchHistory.h"
#include "DialogTranslations.h"
#include "NppCommands.h"
#include "NppMenus.h"
#include "App.h"
#include "AtomicFile.h"
#include "TextEncoding.h"
#include "TabColours.h"
#include "Toolbar.h"
#include "DocumentNames.h"
#include "pugixml.hpp"
#include <charconv>
#include <filesystem>
#include <map>
#include <set>
#include <algorithm>
#include <sstream>
#include <tuple>

namespace {
template<class T> bool number(pugi::xml_node node,const char *name,T &v,int64_t fallback = 0) {
    const auto a = node.attribute(name);
    if (!a) { v = fallback; return true; }
    const std::string s = a.value();
    const auto r = std::from_chars(s.data(),s.data()+s.size(),v);
    return !s.empty() && r.ec == std::errc{} && r.ptr == s.data()+s.size();
}
bool flag(pugi::xml_node node,const char *name,bool &v) {
    const auto a = node.attribute(name);
    if (!a) { v = false; return true; }
    const std::string s = a.value();
    if (s != "yes" && s != "no") return false;
    v = s == "yes"; return true;
}
bool xmlFile(const std::string &path,const ResourceLimits &limits,pugi::xml_document &xml,std::string &error) {
    std::string bytes;
    if (!readFileBounded(path,ResourceLimits::mib(limits.sessionMetadataMiB),bytes,error)) return false;
    const auto parsed = xml.load_buffer(bytes.data(),bytes.size());
    if (!parsed || !xml.child("NotepadPlus") || bytes.find("<!DOCTYPE") != std::string::npos) {
        error = "原版配置 XML 格式无效。"; return false;
    }
    return true;
}
std::string relocatedPath(std::string path,const std::filesystem::path &directory) {
    if (path.empty()) return {};
#ifndef _WIN32
    std::replace(path.begin(),path.end(),'\\','/');
    const bool windows = path.size() > 2 && path[1] == ':';
#else
    const bool windows = false;
#endif
    auto p = std::filesystem::u8path(path);
    std::error_code ec;
    if (!windows && p.is_absolute()) return p.lexically_normal().u8string();
    const auto relative = directory/p;
    if (!windows && std::filesystem::is_regular_file(relative,ec)) return relative.lexically_normal().u8string();
    const auto moved = directory/p.filename();
    if (std::filesystem::is_regular_file(moved,ec)) return moved.u8string();
    const auto backup = directory/"backup"/p.filename();
    if (std::filesystem::is_regular_file(backup,ec)) return backup.u8string();
    return windows ? moved.u8string() : relative.lexically_normal().u8string();
}
std::string keyName(int64_t key) {
    if ((key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z')) return std::string(1,static_cast<char>(key));
    if (key >= 0x70 && key <= 0x87) return "F"+std::to_string(key-0x6f);
    if (key >= 0x60 && key <= 0x69) return "KP_"+std::to_string(key-0x60);
    static const std::map<int,std::string> names = {
        {8,"Back"},{9,"Tab"},{13,"Return"},{19,"Pause"},{20,"Capital"},{27,"Esc"},{32,"Space"},
        {33,"PgUp"},{34,"PgDn"},{35,"End"},{36,"Home"},{37,"Left"},{38,"Up"},{39,"Right"},{40,"Down"},
        {45,"Insert"},{46,"Delete"},{106,"KP_Multiply"},{107,"KP_Add"},{109,"KP_Subtract"},
        {110,"KP_Decimal"},{111,"KP_Divide"},{186,";"},{187,"="},{188,","},{189,"-"},
        {190,"."},{191,"/"},{192,"`"},{219,"["},{220,"\\"},{221,"]"},{222,"'"}};
    const auto it = names.find(static_cast<int>(key)); return it == names.end() ? "" : it->second;
}
bool key(pugi::xml_node n,std::vector<std::string> &keys) {
    bool ctrl,alt,shift; int64_t code;
    if (!number(n,"Key",code,-1) || code < 0 || code > 255 ||
        !flag(n,"Ctrl",ctrl) || !flag(n,"Alt",alt) || !flag(n,"Shift",shift)) return false;
    if (!code) return true;
    const auto name = keyName(code); if (name.empty()) return false;
    std::string text = ctrl ? "Ctrl+" : "";
    if (alt) text += "Alt+"; if (shift) text += "Shift+";
    keys.push_back(text+name); return true;
}
}
bool readNppHistory(pugi::xml_node history,const std::string &directory,
    EditorSettings &settings,std::vector<std::string> &files,std::string &error) {
    auto candidate = settings;
    int count = candidate.recentFileCount,length = -1;
    bool submenu = false;
    if (!number(history,"nbMaxFile",count,candidate.recentFileCount) ||
        !number(history,"customLength",length,-1) || !flag(history,"inSubMenu",submenu)) {
        error = "原版最近文件显示设置无效。"; return false;
    }
    candidate.recentFileCount = std::clamp(count,0,recentFileMaximum);
    candidate.recentFileLength = std::clamp(length,-1,259);
    candidate.recentFilesInSubMenu = submenu;
    std::vector<std::string> result;
    size_t entries = 0;
    // Original XML is oldest first. Each add promotes an existing file.
    for (auto item : history.children("File")) {
        const std::string original = item.attribute("filename").value();
        if (original.empty()) continue;
        if (++entries > recentFileMaximum) break;
        if (original.size() > 32768 || original.find('\0') != std::string::npos) {
            error = "原版最近文件路径无效。"; return false;
        }
        const auto path = relocatedPath(original,std::filesystem::u8path(directory));
        std::error_code presentError;
        if (candidate.checkHistoryFiles && !std::filesystem::is_regular_file(std::filesystem::u8path(path),presentError)) continue;
        result.erase(std::remove_if(result.begin(),result.end(),[&](const auto &old) {
            std::error_code ec;
            return old == path || std::filesystem::equivalent(std::filesystem::u8path(old),std::filesystem::u8path(path),ec);
        }),result.end());
        if (candidate.recentFileCount) result.insert(result.begin(),path);
        if (result.size() > size_t(candidate.recentFileCount)) result.resize(candidate.recentFileCount);
    }
    settings = std::move(candidate); files = std::move(result); return true;
}
bool validImportedShortcutMessage(unsigned message) {
    // A key never supplies pointers, coordinates, or search arguments.
    if (App::macroTextMessage(message) || message == SCI_GOTOPOS || message == SCI_GOTOLINE ||
        message == SCI_SEARCHNEXT || message == SCI_SEARCHPREV || message == SCI_SETSELECTIONMODE ||
        message == SCI_SETVIRTUALSPACEOPTIONS) return false;
    switch (message) {
    case SCI_CLEARALL: case SCI_ZOOMIN: case SCI_ZOOMOUT: case SCI_SETZOOM:
    case SCI_LINESJOIN: case SCI_SCROLLCARET: case SCI_MOVECARETINSIDEVIEW:
    case SCI_SWAPMAINANCHORCARET: case SCI_ROTATESELECTION:
    case SCI_HOMEWRAP: case SCI_HOMEWRAPEXTEND: case SCI_VCHOMEDISPLAY: case SCI_VCHOMEDISPLAYEXTEND:
    case SCI_STUTTEREDPAGEUP: case SCI_STUTTEREDPAGEUPEXTEND:
    case SCI_STUTTEREDPAGEDOWN: case SCI_STUTTEREDPAGEDOWNEXTEND:
        return true;
    default: break;
    }
    MacroStep step; step.message = message;
    return message == SCI_UNDO || message == SCI_REDO || App::validateMacroSteps({step});
}
bool readNppConfiguration(const std::string &path,EditorSettings &settings,std::string &error,
    ToolSettings *tools,NppImportReport *report) {
    error.clear();
    pugi::xml_document xml; if (!xmlFile(path,settings.resources,xml,error)) return false;
    auto candidate = settings; const auto root = xml.child("NotepadPlus");
    auto candidateTools = tools ? *tools : ToolSettings{};
    std::vector<std::string> runNames;
    if (auto commands = root.child("UserDefinedCommands")) {
        if (!tools) { error = "此配置包含 Run 工具，请从主窗口配置导入入口导入工具库。"; return false; }
        for (auto n : commands.children()) {
            ExternalTool tool; tool.name = n.attribute("name").value();
            tool.commandLine = n.text().get(); tool.folder = n.attribute("FolderName").value();
            if (std::string(n.name()) != "Command" || tool.name.empty() || tool.commandLine.empty() ||
                std::find(runNames.begin(),runNames.end(),tool.name) != runNames.end()) {
                error = "原版 Run 工具名称或命令无效。"; return false;
            }
            runNames.push_back(tool.name);
            auto found = std::find_if(candidateTools.tools.begin(),candidateTools.tools.end(),
                [&](const auto &t) { return t.name == tool.name; });
            if (found == candidateTools.tools.end()) candidateTools.tools.push_back(std::move(tool));
            else *found = std::move(tool);
        }
        if (!validateToolSettings(candidateTools,settings.resources)) { error = "原版 Run 工具超过配置资源预算。"; return false; }
    }
    if (!root.child("UserDefinedCommands")) {
        if (tools) for (const auto &tool : tools->tools) runNames.push_back(tool.name);
        else for (const auto &binding : settings.importedShortcuts)
            if (!binding.tool.empty()) runNames.push_back(binding.tool);
    }
    bool found = false;
    NppImportReport migration;
    if (auto history = root.child("FindHistory")) {
        if (!readNppSearchHistory(history,migration.searchHistory,migration.preferences,error)) return false;
        migration.searchHistoryPresent = true; found = true;
    }
    if (auto language = root.child("Native-Langue")) {
        found = true; candidate.menuTranslations.clear(); candidate.commandTranslations.clear();
        candidate.submenuTranslations.clear();
        candidate.interfaceLanguage = language.attribute("name").value();
        const auto main = language.child("Menu").child("Main");
        for (auto item : main.child("Entries").children("Item")) {
            const int id = nppMenuIdentity(item.attribute("menuId").value());
            if (id >= 0 && item.attribute("name")) {
                candidate.menuTranslations[id] = item.attribute("name").value(); ++migration.preferences;
            }
        }
        for (auto item : main.child("SubEntries").children("Item")) {
            const std::string key = item.attribute("subMenuId").value();
            if (key.empty() || !item.attribute("name")) { error = "原版界面语言子菜单无效。"; return false; }
            candidate.submenuTranslations[key] = item.attribute("name").value(); ++migration.preferences;
        }
        for (auto item : main.child("Commands").children("Item")) {
            int64_t original = -1;
            if (!number(item,"id",original,-1) || original < 0 || !item.attribute("name")) {
                error = "原版界面语言命令无效。"; return false;
            }
            if (const auto id = nppMenuCommand(original)) {
                std::string text = item.attribute("name").value();
                if (id == CmdAbout || id == CmdCheckUpdate) {
                    const auto brand = text.find("Notepad++");
                    if (brand != std::string::npos) text.replace(brand,9,"NotepadSharp");
                }
                candidate.commandTranslations[id] = std::move(text); ++migration.preferences;
            }
        }
        if (!importNativeLanguageTranslations(language,candidate,migration.preferences,error)) return false;
    }
    if (auto languages = root.child("Languages")) {
        found = true;
        std::vector<std::pair<std::string,std::string>> extensions;
        std::set<std::string> seen;
        for (auto node : languages.children()) {
            const auto name = languagePreferenceIdentity(node.attribute("name").value());
            int tab = -1; bool backspace = false;
            if (std::string(node.name()) != "Language" || languageChoiceForIdentity(name) < 0 ||
                !seen.insert(name).second || !number(node,"tabSettings",tab,-1) || tab < -1 || tab > 255 ||
                !flag(node,"backspaceUnindent",backspace)) {
                error = "原版逐语言设置无效："+name; return false;
            }
            candidate.languageIndent[name] = {tab != -1 ? tab&0x7f : 0,tab == -1 || !(tab&0x80),backspace};
            extensions.emplace_back(name,node.attribute("ext").value());
            migration.preferences += 4;
            LanguageDefinition definition;
            definition.lineComment = node.attribute("commentLine").value();
            definition.blockOpen = node.attribute("commentStart").value();
            definition.blockClose = node.attribute("commentEnd").value();
            for (const auto &words : node.children()) {
                const int group = languageKeywordGroup(words.attribute("name").value());
                if (std::string(words.name()) != "Keywords" || group < 0) {
                    error = "原版语言关键字组无效或不支持："+name+"/"+words.attribute("name").value(); return false;
                }
                for (const auto &child : words.children()) if (child.type() == pugi::node_element) {
                    error = "原版语言关键字组必须为文本："+name+"/"+words.attribute("name").value(); return false;
                }
                // Original loader ignores empty repetitions; later nonempty groups replace earlier ones.
                const std::string text = words.text().as_string();
                if (!text.empty()) definition.keywords[group] = text;
                ++migration.preferences;
            }
            candidate.languageDefinitions[name] = std::move(definition); migration.preferences += 3;
        }
        // Supplied entries keep their original order. Languages not present in a partial import survive.
        for (const auto &entry : candidate.defaultLanguageExtensions)
            if (!seen.count(entry.first)) extensions.push_back(entry);
        candidate.defaultLanguageExtensions = std::move(extensions);
    }
    if (auto styles = root.child("LexerStyles")) {
        found = true;
        std::vector<std::pair<std::string,std::string>> extensions;
        std::set<std::string> seen;
        for (auto node : styles.children("LexerType")) {
            if (!node.attribute("ext")) continue;
            const auto name = languagePreferenceIdentity(node.attribute("name").value());
            if (languageChoiceForIdentity(name) < 0 || !seen.insert(name).second) {
                error = "原版自定义扩展名语言无效："+name; return false;
            }
            extensions.emplace_back(name,node.attribute("ext").value()); ++migration.preferences;
        }
        for (const auto &entry : candidate.userLanguageExtensions)
            if (!seen.count(entry.first)) extensions.push_back(entry);
        candidate.userLanguageExtensions = std::move(extensions);
        migration.omitted.push_back("LexerStyles/样式（请通过设置中的导入主题入口导入外观）");
    }
    if (auto configs = root.child("GUIConfigs")) {
        if (!readNppPreferences(configs,candidate,migration,error,tools ? &candidateTools : nullptr)) return false;
        found = found || migration.preferences != 0;
    }
    if (auto node = root.child("ColumnEditor")) {
        found = true;
        auto &column = candidate.columnEditor;
        if (node.attribute("choice")) column.numbers = std::string(node.attribute("choice").value()) != "text";
        if (auto text = node.child("text")) {
            const std::string value = text.attribute("content").value();
            if (!value.empty()) column.text = value;
            if (auto number = node.child("number")) {
                for (const auto &[key,target] : std::vector<std::pair<const char *,int32_t *>>{
                    {"initial",&column.initial},{"increase",&column.increase},{"repeat",&column.repeat}}) {
                    // Original persistence reads decimal attributes and ignores negative values.
                    const auto value = number.attribute(key).as_llong(-1);
                    if (value >= 0 && value <= INT32_MAX) *target = int32_t(value);
                }
                if (auto format = number.attribute("formatChoice")) {
                    const std::string value = format.value();
                    column.format = value == "hex" ? 1 : value == "oct" ? 2 : value == "bin" ? 3 :
                        value == "hexuc" ? 4 : 0;
                }
                if (auto leading = number.attribute("leadingChoice")) {
                    const std::string value = leading.value();
                    column.leading = value == "zeros" ? 1 : value == "spaces" ? 2 : 0;
                }
            }
        }
        ++migration.preferences;
    }
    if (auto history = root.child("History")) {
        found = true; migration.history = true;
        const auto directory = std::filesystem::absolute(std::filesystem::u8path(path)).parent_path().u8string();
        if (!readNppHistory(history,directory,candidate,migration.recentFiles,error)) return false;
        migration.preferences += 3;
    }
    if (root.child("InternalCommands") || root.child("ScintillaKeys") || root.child("Macros") || root.child("UserDefinedCommands")) {
        found = true; candidate.importedShortcuts.clear();
        std::set<std::tuple<int,unsigned,int>> targets;
        for (const char *group : {"InternalCommands","ScintillaKeys"}) {
            for (auto n : root.child(group).children()) {
                ImportedShortcut binding; int64_t id = -1,menu = 0,nth = 0;
                const bool scint = std::string(group) == "ScintillaKeys";
                if (std::string(n.name()) != (scint ? "ScintKey" : "Shortcut") ||
                    !number(n,scint ? "ScintID" : "id",id,-1) ||
                    (scint && (!number(n,"menuCmdID",menu,-1) || menu < 0)) ||
                    (!scint && !number(n,"nth",nth,0))) {
                    error = "原版快捷键参数无效。"; return false;
                }
                binding.command = nppCommandId(scint ? menu : id);
                binding.message = scint && !binding.command ? static_cast<unsigned>(id) : nppEditorMessage(id);
                if (!scint && binding.command) {
                    binding.nth = nth == 1 ? 1 : 0;
                    if (binding.nth == 1 && id != 42001 && id != 42002 && id != 42005) {
                        error = "原版命令没有第二条快捷键："+std::to_string(id); return false;
                    }
                }
                if (scint && menu) {
                    static const std::map<int64_t,unsigned> redirects = {
                        {42007,SCI_SELECTALL},{42006,SCI_CLEAR},{42003,SCI_UNDO},{42004,SCI_REDO},
                        {44023,SCI_ZOOMIN},{44024,SCI_ZOOMOUT},{44033,SCI_SETZOOM},{42010,SCI_LINEDUPLICATE}};
                    const auto redirect = redirects.find(menu);
                    if (redirect == redirects.end() || redirect->second != static_cast<unsigned>(id)) {
                        error = "编辑器快捷键的菜单重定向不匹配。"; return false;
                    }
                }
                if ((!binding.command && (!binding.message || !validImportedShortcutMessage(binding.message))) ||
                    (scint && (id < 0 || id > UINT_MAX)) || !key(n,binding.keys) ||
                    !targets.emplace(binding.command,binding.message,binding.nth).second) {
                    error = "原版快捷键包含无效或不支持的命令："+std::to_string(id); return false;
                }
                for (auto next : n.children()) {
                    if (!scint || std::string(next.name()) != "NextKey" || !key(next,binding.keys)) {
                        error = "原版快捷键附加绑定无效。"; return false;
                    }
                }
                if (binding.command && binding.nth != 1)
                    candidate.shortcuts[binding.command] = binding.keys.empty() ? "" : binding.keys[0];
                candidate.importedShortcuts.push_back(std::move(binding));
            }
        }
        for (auto macro : root.child("Macros").children("Macro")) {
            ImportedShortcut binding; binding.macro = macro.attribute("name").value();
            if (binding.macro.empty() || !key(macro,binding.keys)) { error = "原版宏快捷键无效。"; return false; }
            candidate.importedShortcuts.push_back(std::move(binding));
        }
        for (auto command : root.child("UserDefinedCommands").children("Command")) {
            ImportedShortcut binding; binding.tool = command.attribute("name").value();
            if (!key(command,binding.keys)) { error = "原版 Run 工具快捷键无效。"; return false; }
            candidate.importedShortcuts.push_back(std::move(binding));
        }
        if (root.child("PluginCommands").first_child()) {
            error = "此配置包含尚不支持迁移的插件快捷键。"; return false;
        }
    }
    for (const char *menuName : {"ScintillaContextMenu","TabContextMenu"}) if (auto menu = root.child(menuName)) {
        const bool tab = std::string(menuName) == "TabContextMenu";
        found = true; migration.contextMenus = true;
        (tab ? candidate.customTabContextMenu : candidate.customContextMenu) = true;
        auto &menuItems = tab ? candidate.tabContextMenu : candidate.contextMenu; menuItems.clear();
        // English resource names from Notepad_plus.rc, including nested menus.
        // Numeric IDs remain available for translated menus.
        static const std::map<std::pair<std::string,std::string>,int> names = {
#include "OriginalMenuNames.inc"
            {{"File","New"},41001},
            {{"File","Open..."},41002},
            {{"File","Reload from Disk"},41014},
            {{"File","Save"},41006},
            {{"File","Save As..."},41008},
            {{"File","Save a Copy As..."},41015},
            {{"File","Save All"},41007},
            {{"File","Rename..."},41017},
            {{"File","Close"},41003},
            {{"File","Close All"},41004},
            {{"File","Close All but Active Document"},41005},
            {{"File","Close All to the Left"},41009},
            {{"File","Close All to the Right"},41018},
            {{"File","Move to Recycle Bin"},41016},
            {{"File","Load Session..."},41012},
            {{"File","Save Session..."},41013},
            {{"File","Print..."},41010},
            {{"File","Exit"},41011},
            {{"File","Restore Recent Closed File"},41021},
            {{"Edit","Undo"},42003},
            {{"Edit","Redo"},42004},
            {{"Edit","Cut"},42001},
            {{"Edit","Copy"},42002},
            {{"Edit","Paste"},42005},
            {{"Edit","Delete"},42006},
            {{"Edit","Select All"},42007},
            {{"Edit","Copy Current Full File path"},42029},
            {{"Edit","Copy Current Filename"},42030},
            {{"Edit","Copy Current Dir. Path"},42031},
            {{"Edit","Increase Line Indent"},42008},
            {{"Edit","Decrease Line Indent"},42009},
            {{"Edit","UPPERCASE"},42016},
            {{"Edit","lowercase"},42017},
            {{"Edit","Duplicate Current Line"},42010},
            {{"Edit","Remove Duplicate Lines"},42079},
            {{"Edit","Remove Consecutive Duplicate Lines"},42077},
            {{"Edit","Move Up Current Line"},42014},
            {{"Edit","Move Down Current Line"},42015},
            {{"Edit","Remove Empty Lines"},42055},
            {{"Edit","Remove Empty Lines (Containing Blank characters)"},42056},
            {{"Edit","Reverse Line Order"},42083},
            {{"Edit","Sort Lines Lexicographically Ascending"},42059},
            {{"Edit","Sort Lines Lex. Ascending Ignoring Case"},42080},
            {{"Edit","Sort Lines As Integers Ascending"},42061},
            {{"Edit","Sort Lines As Decimals (Dot) Ascending"},42065},
            {{"Edit","Sort Lines By Length Ascending"},42104},
            {{"Edit","Sort Lines Lexicographically Descending"},42060},
            {{"Edit","Sort Lines Lex. Descending Ignoring Case"},42081},
            {{"Edit","Sort Lines As Integers Descending"},42062},
            {{"Edit","Sort Lines As Decimals (Dot) Descending"},42066},
            {{"Edit","Sort Lines By Length Descending"},42105},
            {{"Edit","Toggle Single Line Comment"},42022},
            {{"Edit","Function Completion"},50000},
            {{"Edit","Word Completion"},50001},
            {{"Edit","Function Parameters Hint"},50002},
            {{"Edit","Function Parameters Previous Hint"},50010},
            {{"Edit","Function Parameters Next Hint"},50011},
            {{"Edit","Path Completion"},50006},
            {{"Edit","Windows (CR LF)"},45001},
            {{"Edit","Unix (LF)"},45002},
            {{"Edit","Macintosh (CR)"},45003},
            {{"Edit","Trim Trailing Space"},42024},
            {{"Edit","Trim Leading Space"},42042},
            {{"Edit","Trim Leading and Trailing Space"},42043},
            {{"Edit","EOL to Space"},42044},
            {{"Edit","Trim both and EOL to Space"},42045},
            {{"Edit","TAB to Space"},42046},
            {{"Edit","Space to TAB (All)"},42054},
            {{"Edit","Space to TAB (Leading)"},42053},
            {{"Edit","Ignore Case & Whole Word"},42090},
            {{"Edit","Column Editor..."},42034},
            {{"Edit","Read-Only on Current Document"},42028},
            {{"Search","Find..."},43001},
            {{"Search","Find in Files..."},43013},
            {{"Search","Find Next"},43002},
            {{"Search","Find Previous"},43010},
            {{"Search","Replace..."},43003},
            {{"Search","Next Search Result"},43046},
            {{"Search","Previous Search Result"},43047},
            {{"Search","Go to..."},43004},
            {{"Search","Go to Matching Brace"},43009},
            {{"Search","Select All In-between {} [] or ()"},43053},
            {{"Search","Mark..."},43054},
            {{"Search","Clear all Styles"},43032},
            {{"Search","Toggle Bookmark"},43005},
            {{"Search","Next Bookmark"},43006},
            {{"Search","Previous Bookmark"},43007},
            {{"Search","Clear All Bookmarks"},43008},
            {{"Search","Cut Bookmarked Lines"},43018},
            {{"Search","Copy Bookmarked Lines"},43019},
            {{"Search","Paste to (Replace) Bookmarked Lines"},43020},
            {{"Search","Remove Bookmarked Lines"},43021},
            {{"Search","Remove Non-Bookmarked Lines"},43051},
            {{"Search","Inverse Bookmarks"},43050},
            {{"View","Always on Top"},44034},
            {{"View","Toggle Full Screen Mode"},44032},
            {{"View","Show Space and Tab"},44025},
            {{"View","Show End of Line"},44026},
            {{"View","Zoom In (Ctrl+Mouse Wheel Up)"},44023},
            {{"View","Zoom Out (Ctrl+Mouse Wheel Down)"},44024},
            {{"View","Restore Default Zoom"},44033},
            {{"View","Next Tab"},44095},
            {{"View","Previous Tab"},44096},
            {{"View","Word wrap"},44022},
            {{"View","Hide Lines"},44042},
            {{"View","Fold All"},44010},
            {{"View","Unfold All"},44029},
            {{"View","Fold Current Level"},44030},
            {{"View","Unfold Current Level"},44031},
            {{"View","Summary..."},44049},
            {{"View","Pin Tab"},44048},
            {{"View","Project Panel 1"},44081},
            {{"View","Project Panel 2"},44082},
            {{"View","Project Panel 3"},44083},
            {{"View","Folder as Workspace"},44085},
            {{"View","Document Map"},44080},
            {{"View","Document List"},44070},
            {{"View","Function List"},44084},
            {{"View","Move to Other View"},10001},
            {{"View","Clone to Other View"},10002},
            {{"View","Switch to Other View"},44072},
            {{"View","Synchronize Vertical Scrolling"},44035},
            {{"Encoding","Convert to UTF-8"},45010},
            {{"Encoding","Convert to UTF-8-BOM"},45011},
            {{"Encoding","Convert to UTF-16 BE BOM"},45012},
            {{"Encoding","Convert to UTF-16 LE BOM"},45013},
            {{"Macro","Start Recording"},42018},
            {{"Macro","Stop Recording"},42019},
            {{"Macro","Playback"},42021},
            {{"Macro","Save Current Recorded Macro..."},42025},
            {{"Macro","Run a Macro Multiple Times..."},42032},
            {{"Run","Run..."},49000}};
        for (auto n : menu.children()) {
            ContextMenuItem item; int64_t id = -1;
            if (std::string(n.name()) != "Item" || !number(n,"id",id,-1)) { error = "右键菜单项无效。"; return false; }
            if (id < 0) {
                const auto equal = [](const std::string &a,const std::string &b) {
                    return a.size() == b.size() && std::equal(a.begin(),a.end(),b.begin(),[](char x,char y) {
                        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c+'a'-'A') : c; };
                        return lower(x) == lower(y);
                    });
                };
                auto it = std::find_if(names.begin(),names.end(),[&](const auto &entry) {
                    return equal(entry.first.first,n.attribute("MenuEntryName").value()) &&
                        equal(entry.first.second,n.attribute("MenuItemName").value());
                });
                if (it == names.end()) {
                    const auto tool = std::find(runNames.begin(),runNames.end(),n.attribute("MenuItemName").value());
                    if (!equal(n.attribute("MenuEntryName").value(),"Run") || tool == runNames.end()) {
                        error = "无法解析原版右键菜单名称。请使用其原版命令 id。"; return false;
                    }
                    item.tool = *tool; id = 0;
                } else id = it->second;
            }
            // Notepad++ assigns Run commands in shortcuts.xml order.
            if (id >= 21000 && id <= 21499 && static_cast<uint64_t>(id-21000) < runNames.size()) item.tool = runNames[id-21000];
            item.command = nppCommandId(id); item.message = nppEditorMessage(id);
            item.label = n.attribute("ItemNameAs").value(); item.folder = n.attribute("FolderName").value();
            if (id && !item.command && !item.message && item.tool.empty()) { error = "右键菜单包含不支持的命令："+std::to_string(id); return false; }
            menuItems.push_back(std::move(item));
        }
    }
    if (const auto buttons = root.child("ToolbarButtons")) {
        found = true;
        if (const auto standard = buttons.child("Standard")) {
            candidate.toolbarHidden.clear();
            for (size_t index = 0;index < originalToolbar().size();++index) {
                bool hide = std::string(standard.attribute("hideAll").value()) == "yes";
                for (auto button : standard.children("Button"))
                    if (button.attribute("index").as_int(-1) == int(index) &&
                        button.attribute("id").as_int(-1) == originalToolbar()[index].originalCommand &&
                        std::string(button.attribute("hide").value()) == "yes") hide = true;
                if (hide) candidate.toolbarHidden.push_back(int(index));
            }
            ++migration.preferences;
        }
    }
    if (const auto icons = root.child("ToolBarIcons")) {
        found = true;
        auto folder = std::string(icons.attribute("icoFolderName").as_string("default"));
#ifndef _WIN32
        std::replace(folder.begin(),folder.end(),'\\','/');
#endif
        candidate.toolbarIconDirectory = (std::filesystem::absolute(std::filesystem::u8path(path)).parent_path()/
            "toolbarIcons"/std::filesystem::u8path(folder)).lexically_normal().u8string();
        ++migration.preferences;
    }
    if (!found || !validateSettings(candidate) || (tools && !validateToolSettings(candidateTools,candidate.resources))) {
        error = "未找到可迁移的原版配置或超过资源预算。"; return false;
    }
    settings = std::move(candidate); if (tools) *tools = std::move(candidateTools);
    if (report) *report = std::move(migration);
    return true;
}
bool serializeNppContextMenu(const EditorSettings &settings,const ToolSettings &tools,
    std::string &bytes,std::string &error) {
    error.clear();
    if (!validateSettings(settings) || !validateToolSettings(tools,settings.resources)) {
        error = "右键菜单设置无效或超过资源预算。"; return false;
    }
    pugi::xml_document xml;
    xml.append_child(pugi::node_declaration).append_attribute("encoding") = "UTF-8";
    xml.append_child(pugi::node_comment).set_value(
        "Save this file and restart NotepadSharp to apply changes. id uses original Notepad++ command IDs.");
    auto root = xml.append_child("NotepadPlus");
    std::vector<ContextMenuItem> defaults;
    for (int command : {CmdUndo,CmdRedo,CmdCut,CmdCopy,CmdPaste,CmdDelete,CmdSelectAll})
        defaults.push_back({command,0,{},{},{}});
    const auto append = [&](const char *name,const std::vector<ContextMenuItem> &items) {
        auto menu = root.append_child(name);
        for (const auto &entry : items) {
            auto item = menu.append_child("Item");
            if (!entry.tool.empty()) {
                const auto tool = std::find_if(tools.tools.begin(),tools.tools.end(),
                    [&](const auto &tool) { return tool.name == entry.tool; });
                if (tool == tools.tools.end()) { error = "右键菜单引用的 Run 工具不存在："+entry.tool; return false; }
                item.append_attribute("MenuEntryName") = "Run";
                item.append_attribute("MenuItemName") = entry.tool.c_str();
            } else {
                int original = 0;
                if (entry.command || entry.message) {
                    if (entry.command >= CmdOriginalWindowTabBase && entry.command <= CmdOriginalWindowTabLast)
                        original = 11020+entry.command-CmdOriginalWindowTabBase;
                    for (const auto &candidate : nppMenuLayout) {
                        if (original) break;
                        if (candidate.originalCommand <= 0) continue;
                        if ((entry.command && nppCommandId(candidate.originalCommand) == entry.command) ||
                            (entry.message && nppEditorMessage(candidate.originalCommand) == entry.message)) {
                            original = candidate.originalCommand; break;
                        }
                    }
                    if (!original) {
                        error = "右键菜单命令没有原版 XML 编号："+std::to_string(
                            entry.command ? entry.command : entry.message); return false;
                    }
                }
                item.append_attribute("id") = original;
            }
            if (!entry.label.empty()) item.append_attribute("ItemNameAs") = entry.label.c_str();
            if (!entry.folder.empty()) item.append_attribute("FolderName") = entry.folder.c_str();
        }
        return true;
    };
    if (!append("ScintillaContextMenu",settings.customContextMenu ? settings.contextMenu : defaults) ||
        (settings.customTabContextMenu && !append("TabContextMenu",settings.tabContextMenu))) return false;
    std::ostringstream output; xml.save(output,"    ",pugi::format_default,pugi::encoding_utf8);
    auto result = output.str();
    if (result.size() > ResourceLimits::mib(settings.resources.sessionMetadataMiB)) {
        error = "右键菜单 XML 超过配置资源预算。"; return false;
    }
    bytes = std::move(result); return true;
}
bool readNppContextMenu(const std::string &path,EditorSettings &settings,
    const ToolSettings &tools,std::string &error) {
    pugi::xml_document xml;
    if (!xmlFile(path,settings.resources,xml,error)) return false;
    const auto root = xml.child("NotepadPlus");
    if (!root.child("ScintillaContextMenu") && !root.child("TabContextMenu")) {
        error = "contextMenu.xml 未包含右键菜单。"; return false;
    }
    // Refuse unrelated sections here: this startup file must not import commands
    // or override other preferences merely because its XML schema allows them.
    for (auto child : root.children()) {
        if (child.type() != pugi::node_element) continue;
        const std::string name = child.name();
        if (name != "ScintillaContextMenu" && name != "TabContextMenu") {
            error = "contextMenu.xml 含非右键菜单配置："+name; return false;
        }
    }
    auto candidate = settings; auto candidateTools = tools;
    if (!readNppConfiguration(path,candidate,error,&candidateTools)) return false;
    settings.customContextMenu = candidate.customContextMenu;
    settings.contextMenu = std::move(candidate.contextMenu);
    settings.customTabContextMenu = candidate.customTabContextMenu;
    settings.tabContextMenu = std::move(candidate.tabContextMenu);
    return true;
}
bool readNppSession(const std::string &path,std::vector<NppSessionFile> &files,
                    const ResourceLimits &limits,std::string &error) {
    pugi::xml_document xml; if (!xmlFile(path,limits,xml,error)) return false;
    const auto session = xml.child("NotepadPlus").child("Session");
    int64_t active = 0;
    if (!session || !number(session,"activeView",active) || active < 0 || active > 1) {
        error = "原版会话视图无效。"; return false;
    }
    const auto directory = std::filesystem::absolute(std::filesystem::u8path(path)).parent_path();
    std::vector<NppSessionFile> result; std::map<std::u32string,size_t> paths;
    uint64_t used = 0;
    for (int pane = 0;pane < 2;++pane) {
        const auto view = session.child(pane ? "subView" : "mainView"); int64_t selected = 0;
        if (!number(view,"activeIndex",selected) || selected < 0) { error = "原版会话标签索引无效。"; return false; }
        size_t index = 0;
        for (auto file : view.children()) {
            NppSessionFile item; int64_t encoding,colour,mode;
            if (std::string(file.name()) != "File" || !file.attribute("filename") ||
                !number(file,"encoding",encoding,-1) || !number(file,"tabColourId",colour,-1) ||
                colour < -1 || colour > 4 || !flag(file,"userReadOnly",item.readOnly) ||
                !flag(file,"tabPinned",item.pinned) || !flag(file,"untitleTabRenamed",item.tabRenamed)) {
                error = "原版会话文件属性无效。"; return false;
            }
            item.originalFilename = file.attribute("filename").value();
            item.path = relocatedPath(item.originalFilename,directory);
            item.backup = relocatedPath(file.attribute("backupFilePath").value(),directory);
            item.language = file.attribute("lang").value();
            if (item.path.empty()) { error = "原版会话文件名为空。"; return false; }
            std::error_code sourceError,backupError;
            // Original backup recovery guesses an unnamed buffer when the source
            // no longer exists. Preserve complete source paths, including missing
            // saved files; a bare original name is a temporary buffer identity.
            if (item.originalFilename.find_first_of("/\\:") == std::string::npos &&
                !std::filesystem::is_regular_file(std::filesystem::u8path(item.path),sourceError) &&
                !item.backup.empty() && std::filesystem::is_regular_file(std::filesystem::u8path(item.backup),backupError)) {
                item.bufferName = item.originalFilename; item.path.clear();
                if (!validDocumentName(item.bufferName,32768)) { error = "原版未保存标签名称无效。"; return false; }
            } else item.tabRenamed = false;
            if (encoding != -1) {
                item.encoding = encoding == 65001 ? "UTF-8" : "CP"+std::to_string(encoding);
                if (encoding < 0 || !TextEncoding::supported(item.encoding)) { error = "不支持会话编码："+std::to_string(encoding); return false; }
                item.legacyPositions = encoding != 65001;
            }
            if (colour >= 0) item.tabColor = TabColours::palette(colour);
            auto &s = item.views.views[pane]; SessionSelection range;
            if (!number(file,"startPos",range.anchor) || !number(file,"endPos",range.caret) ||
                !number(file,"firstVisibleLine",s.firstLine) || !number(file,"xOffset",s.xOffset) ||
                !number(file,"selMode",mode) || range.anchor < 0 || range.caret < 0 ||
                s.firstLine < 0 || s.xOffset < 0 || s.firstLine > INT32_MAX || s.xOffset > INT32_MAX ||
                mode < 0 || mode > SC_SEL_THIN) { error = "原版会话选区或滚动位置无效。"; return false; }
            s.mode = static_cast<int>(mode); s.rectangle = range; s.selections.push_back(range);
            std::set<intptr_t> marks,folds;
            for (auto child : file.children()) {
                int64_t line = -1; const std::string name = child.name();
                if ((name != "Mark" && name != "Fold") || !number(child,"line",line,-1) || line < 0) {
                    error = "原版会话书签或折叠无效。"; return false;
                }
                (name == "Mark" ? marks : folds).insert(line);
            }
            s.folded.assign(folds.begin(),folds.end()); item.views.bookmarks.assign(marks.begin(),marks.end());
            item.views.views[0] = item.views.views[1] = s;
            item.views.tabs.present = true; item.views.tabs.group = pane;
            item.views.tabs.index = static_cast<int>(index); item.views.tabs.activeGroup = static_cast<int>(active);
            item.views.tabs.selected[pane] = static_cast<size_t>(selected) == index;
            item.selected = active == pane && static_cast<size_t>(selected) == index;
            ++index;
            used += sizeof(item)+item.path.size()+item.backup.size()+item.language.size()+
                item.bufferName.size()+item.originalFilename.size()+
                (marks.size()+folds.size())*sizeof(intptr_t)*2;
            if (used > ResourceLimits::mib(limits.sessionMetadataMiB) ||
                folds.size() > size_t(limits.syntaxFolds)) { error = "原版会话超过资源预算。"; return false; }
            const auto key = documentNameKey(item.path.empty() ? item.bufferName : item.path);
            auto found = paths.find(key);
            if (found == paths.end()) { paths[key] = result.size(); result.push_back(std::move(item)); }
            else {
                auto &previous = result[found->second];
                if (previous.backup != item.backup || previous.encoding != item.encoding ||
                    previous.language != item.language || previous.tabRenamed != item.tabRenamed) {
                    error = "同一文件的主副视图内容配置冲突。"; return false;
                }
                previous.views.views[pane] = s;
                previous.views.dual = true;
                previous.views.tabs.cloneIndex = static_cast<int>(index-1);
                previous.views.tabs.selected[pane] = item.views.tabs.selected[pane];
                if (item.selected) { previous.selected = true; previous.views.secondary = pane != 0; }
                for (auto line : item.views.bookmarks) previous.views.bookmarks.push_back(line);
                std::sort(previous.views.bookmarks.begin(),previous.views.bookmarks.end());
                previous.views.bookmarks.erase(std::unique(previous.views.bookmarks.begin(),previous.views.bookmarks.end()),previous.views.bookmarks.end());
            }
        }
        if (index && static_cast<size_t>(selected) >= index) { error = "原版会话活动标签越界。"; return false; }
    }
    if (!result.empty() && std::none_of(result.begin(),result.end(),[](const auto &f) { return f.selected; })) {
        error = "原版会话活动视图为空。"; return false;
    }
    files = std::move(result); return true;
}
