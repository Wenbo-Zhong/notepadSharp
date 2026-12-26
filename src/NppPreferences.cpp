#include "NppPreferences.h"
#include "App.h"
#include "TextEncoding.h"
#include <algorithm>
#include <charconv>
#include <climits>
#include <set>
#include <sstream>

namespace {
// LangType in Notepad_plus_msgs.h, distinct from the language menu offsets.
constexpr const char *originalLanguages[] = {
    "普通文本","PHP","C","C++","C#","Objective-C","Java","Resource","HTML","XML","Makefile",
    "Pascal","Batch","INI / Properties","ASCII","", "ASP","SQL","VB","JavaScript","CSS","Perl",
    "Python","Lua","TeX","Fortran","Shell","ActionScript","NSIS","Tcl","Lisp","Scheme","Assembly",
    "Diff / Patch","INI / Properties","PostScript","Ruby","Smalltalk","VHDL","KiXtart",
    "AutoHotkey / AutoIt","Caml / OCaml","Ada","Verilog","MATLAB","Haskell","Inno Setup","",
    "CMake","YAML","COBOL","Gui4Cli","D","PowerShell","R","JSP","CoffeeScript","JSON","JavaScript",
    "Fortran 77","Baan","Motorola S-record","Intel Hex","Tektronix Hex","Swift","ASN.1","AviSynth",
    "BlitzBasic","PureBasic","FreeBasic","Csound","Erlang","EScript","Forth","LaTeX","MMIX","Nim",
    "nnCron","OScript","Rebol","Registry","Rust","SPICE","Txt2Tags","Visual Prolog","TypeScript",
    "JSON5","MS SQL","GDScript","Hollywood","Go","Raku","TOML","SAS","Error list","Escape sequences",
    "Structured Text"
};
constexpr const char *menuLanguages[] = {
    "C","C++","Java","HTML","XML","JavaScript","PHP","ASP","CSS","Pascal","Python","Perl",
    "Objective-C","ASCII","普通文本","Resource","Makefile","INI / Properties","SQL","VB","Batch","C#",
    "Lua","TeX","Fortran","Shell","ActionScript","NSIS","Tcl","Lisp","Scheme","Assembly","Diff / Patch",
    "INI / Properties","PostScript","Ruby","Smalltalk","VHDL","Caml / OCaml","KiXtart","Ada","Verilog",
    "AutoHotkey / AutoIt","MATLAB","Haskell","Inno Setup","CMake","YAML","COBOL","D","Gui4Cli",
    "PowerShell","R","JSP","CoffeeScript","JSON","Fortran 77","Baan","Motorola S-record","Intel Hex",
    "Tektronix Hex","Swift","ASN.1","AviSynth","BlitzBasic","PureBasic","FreeBasic","Csound","Erlang",
    "EScript","Forth","LaTeX","MMIX","Nim","nnCron","OScript","Rebol","Registry","Rust","SPICE",
    "Txt2Tags","Visual Prolog","TypeScript","JSON5","MS SQL","GDScript","Hollywood","Go","Raku",
    "TOML","SAS","Error list","Escape sequences","Structured Text"
};
constexpr int codepages[] = {
    1250,1251,1252,1253,1254,1255,1256,1257,1258,28591,28592,28593,28594,28595,28596,
    28597,28598,28599,0,0,28603,28604,28605,0,437,720,737,775,850,852,855,857,858,
    860,861,862,863,865,866,869,950,936,932,949,51949,874,10007,21866,20866
};
int languageIndex(const std::string &name) {
    if (name.empty()) return -1;
    for (int i = 1;i < languageChoiceCount;++i) if (name == languageChoices[i].label) return i;
    return -1;
}
}
int nppLanguageIndex(int64_t language) {
    return language >= 0 && language < static_cast<int64_t>(std::size(originalLanguages)) ?
        languageIndex(originalLanguages[language]) : -1;
}
int nppLanguageCommand(int64_t command) {
    if (command < 46002 || command > 46095) return 0;
    const auto index = languageIndex(menuLanguages[command-46002]);
    return index < 0 ? 0 : CmdLanguageBase+index;
}
std::string nppCodepage(int64_t page) {
    if (page >= 1250 && page <= 1258) return "Windows-"+std::to_string(page);
    if (page >= 28591 && page <= 28599) return page == 28591 ? "Latin-1" : "ISO-8859-"+std::to_string(page-28590);
    if (page >= 28603 && page <= 28605) return "ISO-8859-"+std::to_string(page-28590);
    for (int p : {437,720,737,775,850,852,855,857,858,860,861,862,863,865,866,869})
        if (page == p) return "IBM"+std::to_string(page);
    switch (page) {
    case 65001: return "UTF-8"; case 1200: return "UTF-16 LE (no BOM)";
    case 1201: return "UTF-16 BE (no BOM)"; case 936: return "GBK"; case 950: return "Big5";
    case 932: return "Shift_JIS"; case 949: return "Windows-949"; case 51949: return "EUC-KR";
    case 874: return "Windows-874"; case 10007: return "mac-cyrillic";
    case 21866: return "KOI8-U"; case 20866: return "KOI8-R";
    default: return {};
    }
}
NppEncodingCommand nppEncodingCommand(int command,const EditorSettings &settings) {
    const int original = command-CmdOriginalEncodingBase;
    if (original >= 20 && original <= 68) return {nppCodepage(codepages[original-20]),true};
    switch (original) {
    case 4: return {settings.ansiEncoding,false,true};
    case 5: return {"UTF-8 BOM",false,true}; case 6: return {"UTF-16 BE",false,true};
    case 7: return {"UTF-16 LE",false,true}; case 8: return {"UTF-8",false,true};
    case 9: return {settings.ansiEncoding,false};
    default: return {};
    }
}
std::string NppImportReport::text() const {
    std::string result = "原版配置已导入，迁移 "+std::to_string(preferences)+" 项偏好。";
    if (searchHistoryPresent)
        result += searchHistoryApplied ? "\n查找、替换、路径、过滤器历史及搜索选项已应用。" :
            "\n搜索历史已解析但尚未应用，请通过主窗口「导入原版配置」入口完成迁移。";
    if (!omitted.empty()) {
        result += "\n以下原版配置尚未迁移，已保留当前设置：";
        for (const auto &entry : omitted) result += "\n• "+entry;
    }
    return result;
}
bool decodeWithPreferences(const std::string &bytes,const EditorSettings &settings,
    std::string &text,std::string &encoding,std::string &error) {
    // BOM detection remains authoritative even when statistical detection is disabled.
    const bool bom = bytes.compare(0,3,"\xef\xbb\xbf") == 0 || bytes.compare(0,2,"\xff\xfe") == 0 ||
        bytes.compare(0,2,"\xfe\xff") == 0 || bytes.compare(0,4,std::string("\0\0\xfe\xff",4)) == 0;
    if (settings.detectEncoding || bom) return TextEncoding::decode(bytes,text,encoding,error);
    encoding = settings.ansiEncoding;
    if (settings.openAnsiAsUtf8) {
        std::string failure;
        if (TextEncoding::decodeAs(bytes,"UTF-8",text,failure)) { encoding = "UTF-8"; return true; }
    }
    return TextEncoding::decodeAs(bytes,encoding,text,error);
}

bool readNppPreferences(pugi::xml_node configs,EditorSettings &s,NppImportReport &report,std::string &error,ToolSettings *tools) {
    std::set<std::string> nodes;
    for (auto node : configs.children()) {
        const std::string name = node.attribute("name").value();
        if (std::string(node.name()) != "GUIConfig" || name.empty() || !nodes.insert(name).second) {
            error = "GUIConfigs 偏好名称无效或重复。"; return false;
        }
        std::set<std::string> consumed{"name"};
        bool valid = true,known = true,children = false;
        const auto boolean = [&](const char *key,bool &value,const char *yes = "yes",const char *no = "no") {
            consumed.insert(key);
            if (const auto a = node.attribute(key)) {
                const std::string v = a.value();
                if (v != yes && v != no) valid = false;
                else { value = v == yes; ++report.preferences; }
            }
        };
        const auto integer = [&](const char *key,int &value,int low,int high) {
            consumed.insert(key);
            if (const auto a = node.attribute(key)) {
                const std::string v = a.value(); int n = 0;
                const auto parsed = std::from_chars(v.data(),v.data()+v.size(),n);
                if (v.empty() || parsed.ec != std::errc{} || parsed.ptr != v.data()+v.size() || n < low || n > high) valid = false;
                else { value = n; ++report.preferences; }
            }
        };
        const auto textBool = [&](bool &value,const char *yes = "yes",const char *no = "no") {
            const std::string v = node.text().get();
            if (v != yes && v != no) valid = false;
            else { value = v == yes; ++report.preferences; }
        };
        const auto text = [&](const char *key,std::string &value) {
            consumed.insert(key);
            if (const auto a = node.attribute(key)) { value = a.value(); ++report.preferences; }
        };
        if (name == "ToolBar") {
            boolean("visible",s.toolbarVisible);
            const std::string value = node.text().get();
            const std::vector<std::string> choices = {"standard","small","large","small2","large2","text"};
            auto found = std::find(choices.begin(),choices.end(),value);
            if (!value.empty() && found == choices.end()) valid = false;
            else if (found != choices.end()) { s.toolbarStyle = int(found-choices.begin()); ++report.preferences; }
        } else if (name == "DialogFont") {
            integer("size",s.dialogFontSize,0,65535); text("fontName",s.dialogFontFace);
        } else if (name == "titleBar") {
            boolean("short",s.shortTitleBar);
        } else if (name == "delimiterSelection") {
            integer("leftmostDelimiter",s.leftDelimiter,1,255);
            integer("rightmostDelimiter",s.rightDelimiter,1,255);
            boolean("delimiterSelectionOnEntireDocument",s.delimiterEntireDocument);
        } else if (name == "openSaveDir") {
            integer("value",s.openSaveDirectoryMode,0,2);
            text("defaultDirPath",s.defaultDialogDirectory); text("lastUsedDirPath",s.lastDialogDirectory);
        } else if (name == "sessionExt" || name == "workspaceExt") {
            (name == "sessionExt" ? s.sessionExtension : s.workspaceExtension) = node.text().get(); ++report.preferences;
        } else if (name == "MenuBar") textBool(s.menuVisible,"show","hide");
        else if (name == "CheckHistoryFiles") textBool(s.checkHistoryFiles);
        else if (name == "KeepSessionAbsentFileEntries") textBool(s.keepSessionAbsentFileEntries);
        else if (name == "SaveAllConfirm") textBool(s.saveAllConfirm);
        else if (name == "Auto-detection") {
            const std::string value = node.text().get();
            const bool all = value.size() >= 3 && value.compare(value.size()-3,3,"Old") == 0;
            const auto mode = all ? value.substr(0,value.size()-3) : value;
            if (mode == "no") {
                s.fileDetectionScope = 0; s.fileAutoReload = s.fileReloadGoEnd = false;
            } else if (mode == "yes" || mode == "auto" || mode == "Update2End" || mode == "autoUpdate2End") {
                s.fileDetectionScope = all ? 1 : 2;
                s.fileAutoReload = mode == "auto" || mode == "autoUpdate2End";
                s.fileReloadGoEnd = mode == "Update2End" || mode == "autoUpdate2End";
            } else valid = false;
            ++report.preferences;
        }
        else if (name == "SmartHighLight") {
            textBool(s.smartHighlight); boolean("matchCase",s.smartMatchCase);
            boolean("wholeWordOnly",s.smartWholeWord); boolean("useFindSettings",s.smartUseFind);
            boolean("onAnotherView",s.smartOtherView);
        } else if (name == "TagsMatchHighLight") {
            textBool(s.tagHighlight); boolean("TagAttrHighLight",s.tagAttributes); boolean("HighLightNonHtmlZone",s.tagNonHtml);
        } else if (name == "URL") {
            const std::string value = node.text().get();
            int n = 0; auto r = std::from_chars(value.data(),value.data()+value.size(),n);
            if (value.empty() || r.ec != std::errc{} || r.ptr != value.data()+value.size() || n < 0 || n > 4) valid = false;
            else { s.urlStyle = n; ++report.preferences; }
        } else if (name == "uriCustomizedSchemes") { s.uriSchemes = node.text().get(); ++report.preferences; }
        else if (name == "searchEngine") {
            integer("searchEngineChoice",s.searchEngine,0,5); text("searchEngineCustom",s.customSearch);
        } else if (name == "wordCharList") {
            boolean("useDefault",s.wordCharsDefault); text("charsAdded",s.wordChars);
        } else if (name == "StatusBar") textBool(s.statusbarVisible,"show","hide");
        else if (name == "TabBar") {
            bool hidden = !s.tabbarVisible;
            boolean("hide",hidden); s.tabbarVisible = !hidden;
            boolean("dragAndDrop",s.tabDrag); boolean("closeButton",s.tabCloseButton);
            boolean("doubleClick2Close",s.tabDoubleClickClose);
            boolean("quitOnEmpty",s.quitOnEmpty);
            boolean("vertical",s.tabVertical); boolean("multiLine",s.tabMultiLine); boolean("reduce",s.tabReduced);
            boolean("buttonsOninactiveTabs",s.tabInactiveButtons); boolean("pinButton",s.tabPinButton);
            boolean("showOnlyPinnedButton",s.tabOnlyPinnedButton); integer("tabCompactLabelLen",s.tabCompactLength,0,INT_MAX);
        } else if (name == "multiInst") {
            integer("setting",s.multiInstanceMode,0,2);
        } else if (name == "TrayIcon") {
            const std::string value = node.text().get();
            if (value == "no" || value == "0") s.trayMode = 0;
            else if (value == "yes" || value == "1") s.trayMode = 1;
            else if (value == "2" || value == "3") s.trayMode = value.front()-'0';
            else valid = false;
            if (valid) ++report.preferences;
        } else if (name == "noUpdate") {
            const std::string legacy = node.text().get();
            if (legacy == "no" || legacy == "yes") { s.updateMode = legacy == "no" ? 1 : 0; ++report.preferences; }
            else if (!legacy.empty()) valid = false;
            integer("autoUpdateMode",s.updateMode,0,2);
            integer("intervalDays",s.updateIntervalDays,-36500,36500);
            if (s.updateIntervalDays < 0) s.updateIntervalDays = -s.updateIntervalDays;
            integer("nextUpdateDate",s.nextUpdateDate,0,99991231);
        } else if (name == "FindWindowPosition") {
            s.findWindowImported = true;
            if (node.attribute("left") && node.attribute("top") && node.attribute("right") && node.attribute("bottom")) {
                integer("left",s.findWindowLeft,INT_MIN,INT_MAX);
                integer("top",s.findWindowTop,INT_MIN,INT_MAX);
                integer("right",s.findWindowRight,INT_MIN,INT_MAX);
                integer("bottom",s.findWindowBottom,INT_MIN,INT_MAX);
            }
            boolean("isLessModeOn",s.findWindowLessMode);
        } else if (name == "MISC") {
            bool withoutExt = !s.documentExtColumn,withoutPath = !s.documentPathColumn;
            boolean("fileSwitcherWithoutExtColumn",withoutExt); boolean("fileSwitcherWithoutPathColumn",withoutPath);
            s.documentExtColumn = !withoutExt; s.documentPathColumn = !withoutPath;
            integer("fileSwitcherExtWidth",s.documentExtWidth,0,INT_MAX);
            integer("fileSwitcherPathWidth",s.documentPathWidth,0,INT_MAX);
            boolean("docPeekOnTab",s.docPeekOnTab);
            boolean("docPeekOnMap",s.docPeekOnMap);
            boolean("isFolderDroppedOpenFiles",s.folderDropOpenFiles);
            boolean("backSlashIsEscapeCharacterForSql",s.sqlBackslashEscapes);
            boolean("sortFunctionList",s.functionSort);
        } else if (name == "RememberLastSession") textBool(s.restoreSession);
        else if (name == "DetectEncoding") textBool(s.detectEncoding);
        else if (name == "MaintainIndent" || name == "MaitainIndent") {
            const std::string v = node.text().get();
            if (v == "yes" || v == "1") s.maintainIndent = 1;
            else if (v == "no" || v == "0") s.maintainIndent = 0;
            else if (v == "2") s.maintainIndent = 2;
            else valid = false;
            ++report.preferences;
        } else if (name == "MarkAll") {
            boolean("matchCase",s.markCaseSensitive); boolean("wholeWordOnly",s.markWholeWord);
        } else if (name == "ScintillaViewsSplitter") {
            const std::string v = node.text().get();
            if (v != "vertical" && v != "horizontal") valid = false;
            else { s.splitHorizontal = v == "horizontal"; ++report.preferences; }
        } else if (name == "TabSetting") {
            integer("size",s.tabWidth,-1,256);
            if (s.tabWidth <= 0) s.tabWidth = 4;
            bool spaces = !s.useTabs; boolean("replaceBySpace",spaces); s.useTabs = !spaces;
            boolean("backspaceUnindent",s.backspaceUnindent);
        } else if (name == "Caret") {
            integer("width",s.caretWidth,0,3); integer("blinkRate",s.caretBlink,0,10000);
        } else if (name == "NewDocDefaultSettings") {
            integer("format",s.defaultEol,-1,2);
            int encoding = 4,language = -1,page = -1;
            integer("encoding",encoding,0,7); integer("lang",language,0,static_cast<int>(std::size(originalLanguages))-1);
            integer("codepage",page,-1,65535);
            static const char *encodings[] = {"","UTF-8 BOM","UTF-16 BE","UTF-16 LE","UTF-8","UTF-8",
                "UTF-16 BE (no BOM)","UTF-16 LE (no BOM)"};
            if (node.attribute("encoding")) s.defaultEncoding = encoding ? encodings[encoding] : s.ansiEncoding;
            if (page != -1) {
                s.defaultEncoding = nppCodepage(page);
                if (s.defaultEncoding.empty()) valid = false;
            }
            if (language != -1) { s.defaultLanguage = nppLanguageIndex(language); if (s.defaultLanguage < 0) valid = false; }
            boolean("openAnsiAsUTF8",s.openAnsiAsUtf8);
        } else if (name == "TaskList" || name == "MRU") {
            const std::string value = node.text().get();
            if (value != "yes" && value != "no") valid = false;
            else { (name == "TaskList" ? s.documentSwitcher : s.switcherMru) = value == "yes"; ++report.preferences; }
        } else if (name == "Backup") {
            integer("action",s.backupMode,0,2); s.backupOnSave = s.backupMode != 0;
            boolean("useCustumDir",s.backupUseDirectory);
            consumed.insert("dir");
            if (auto a = node.attribute("dir")) { s.backupDirectory = a.value(); ++report.preferences; }
            boolean("isSnapshotMode",s.snapshotMode);
            integer("snapshotBackupTiming",s.snapshotIntervalMs,1,INT_MAX);
        } else if (name == "auto-completion") {
            int action = s.autoComplete ? s.completion.mode == 0 ? 3 : s.completion.mode : 0;
            integer("autoCAction",action,0,3); s.autoComplete = action != 0;
            if (action) s.completion.mode = action == 3 ? 0 : action;
            integer("triggerFromNbChar",s.completion.triggerLength,1,1000);
            boolean("autoCIgnoreNumbers",s.completion.ignoreNumbers);
            boolean("insertSelectedItemUseENTER",s.completion.acceptEnter);
            boolean("insertSelectedItemUseTAB",s.completion.acceptTab); boolean("funcParams",s.completion.callTips);
        } else if (name == "auto-insert") {
            const char *keys[] = {"parentheses","brackets","curlyBrackets","doubleQuotes","quotes"};
            for (size_t i = 0;i < std::size(keys);++i) boolean(keys[i],s.completion.pairs[i]);
            boolean("htmlXmlTag",s.completion.tagClosing);
            children = true; size_t i = 0;
            if (node.first_child()) s.completion.customPairs = {};
            for (auto pair : node.children()) {
                int open = -1,close = -1;
                const auto parse = [&](const char *key,int &v) {
                    const std::string str = pair.attribute(key).value();
                    const auto r = std::from_chars(str.data(),str.data()+str.size(),v);
                    return !str.empty() && r.ec == std::errc{} && r.ptr == str.data()+str.size() && v > 0 && v < 128;
                };
                if (std::string(pair.name()) != "UserDefinePair" || i >= s.completion.customPairs.size() ||
                    !parse("open",open) || !parse("close",close)) { valid = false; break; }
                s.completion.customPairs[i++] = {std::string(1,char(open)),std::string(1,char(close))};
                ++report.preferences;
            }
        } else if (name == "insertDateTime") {
            consumed.insert("customizedFormat");
            if (auto a = node.attribute("customizedFormat")) { s.dateTimeFormat = a.value(); ++report.preferences; }
            boolean("reverseDefaultOrder",s.dateTimeReverseOrder);
        } else if (name == "ScintillaPrimaryView") {
            boolean("lineNumberDynamicWidth",s.lineNumberDynamicWidth);
            boolean("selectedTextForegroundSingleColor",s.selectionSingleForeground);
            consumed.insert("folderMarkStyle");
            if (const auto a = node.attribute("folderMarkStyle")) {
                const std::vector<std::string> styles = {"simple","arrow","circle","box","none"};
                const auto found = std::find(styles.begin(),styles.end(),a.value());
                if (found == styles.end()) valid = false;
                else { s.foldMarkerStyle = int(found-styles.begin()); ++report.preferences; }
            }
            for (const auto &p : {std::pair<const char *,bool *>{"lineNumberMargin",&s.lineNumbers},
                {"bookMarkMargin",&s.bookmarkMargin},{"indentGuideLine",&s.indentGuides},
                {"wrapSymbolShow",&s.wrapSymbols},{"whiteSpaceShow",&s.whitespace},{"eolShow",&s.eolVisible}})
                boolean(p.first,*p.second,"show","hide");
            boolean("npcShow",s.nonPrinting,"show","hide"); boolean("ccShow",s.controlCharacters);
            integer("eolMode",s.eolDisplayMode,0,3); integer("npcMode",s.nonPrintingMode,0,2);
            boolean("npcCustomColor",s.nonPrintingCustomColour);
            boolean("npcIncludeCcUniEOL",s.nonPrintingIncludeControls);
            boolean("npcNoInputC0",s.blockControlCharacterInput);
            boolean("columnSel2MultiEdit",s.columnSelectionToMultiEdit);
            boolean("disableSelectedTextDragDrop",s.disableSelectedTextDragDrop);
            for (const auto &p : {std::pair<const char *,bool *>{"Wrap",&s.wrap},{"virtualSpace",&s.virtualSpace},
                {"scrollBeyondLastLine",&s.scrollBeyondLastLine},{"multiSelection",&s.multipleSelection},
                {"lineCopyCutWithoutSelection",&s.lineCopyWithoutSelection}}) boolean(p.first,*p.second);
            integer("zoom",s.zoom,-10,100); integer("zoom2",s.zoom2,-10,100); boolean("zoomSync",s.zoomSync);
            integer("paddingLeft",s.paddingLeft,0,30);
            integer("paddingRight",s.paddingRight,0,30); integer("distractionFreeDivPart",s.distractionFreeDivisor,3,9);
            integer("currentLineIndicator",s.currentLineMode,0,2); integer("currentLineFrameWidth",s.currentLineFrame,1,6);
            boolean("rightClickKeepsSelection",s.rightClickKeepsSelection);
            boolean("isEdgeBgMode",s.edgeBackground); text("edgeMultiColumnPos",s.edgeColumns);
            consumed.insert("isChangeHistoryEnabled");
            if (auto a = node.attribute("isChangeHistoryEnabled")) {
                if (std::string(a.value()) == "yes") { s.changeHistory = 1; ++report.preferences; }
                else integer("isChangeHistoryEnabled",s.changeHistory,0,3);
            }
            consumed.insert("currentLineHilitingShow");
            if (node.attribute("currentLineHilitingShow")) {
                bool shown = s.currentLineMode != 0; boolean("currentLineHilitingShow",shown,"show","hide");
                s.currentLineMode = shown ? 1 : 0;
            }
            consumed.insert("lineWrapMethod");
            if (auto a = node.attribute("lineWrapMethod")) {
                const std::string v = a.value();
                if (v == "default") s.wrapIndentMode = 0;
                else if (v == "aligned") s.wrapIndentMode = 1;
                else if (v == "indent") s.wrapIndentMode = 2;
                else valid = false;
                ++report.preferences;
            }
        } else if (name == "Print") {
            if (!tools) { error = "打印偏好需要从主窗口配置导入入口迁移。"; return false; }
            auto &p = tools->print;
            boolean("lineNumber",p.lineNumbers); boolean("formFeedPageBreak",p.formFeedPageBreak);
            integer("printOption",p.colourMode,0,4); p.syntaxColours = p.colourMode != 2;
            const auto text = [&](const std::string &key,std::string &value) {
                consumed.insert(key);
                if (const auto a = node.attribute(key.c_str())) { value = a.value(); ++report.preferences; }
            };
            for (const auto &entry : {std::pair<const char *,PrintSettings::Band *>{"header",&p.header},{"footer",&p.footer}}) {
                const std::string prefix = entry.first; auto &band = *entry.second;
                text(prefix+"Left",band.left); text(prefix+"Middle",band.middle); text(prefix+"Right",band.right);
                text(prefix+"FontName",band.font);
                integer((prefix+"FontStyle").c_str(),band.style,0,3);
                integer((prefix+"FontSize").c_str(),band.size,0,200);
            }
            integer("margeLeft",p.left,0,100); integer("margeTop",p.top,0,100);
            integer("margeRight",p.right,0,100); integer("margeBottom",p.bottom,0,100);
            if (!validateToolSettings(*tools,s.resources)) valid = false;
        } else if (name == "Searching") {
            bool stop = !s.fillFindSelection; boolean("stopFillingFindField",stop);
            if (node.attribute("stopFillingFindField")) s.fillFindSelection = s.fillFindCaret = !stop;
            boolean("fillFindFieldWithSelected",s.fillFindSelection); boolean("fillFindFieldSelectCaret",s.fillFindCaret);
            boolean("replaceStopsWithoutFindingNext",s.replaceStops); boolean("incrementalSearchBarAtTop",s.incrementalAtTop);
            boolean("monospacedFontFindDlg",s.monospacedFind); boolean("findDlgAlwaysVisible",s.findAlwaysVisible);
            boolean("confirmReplaceInAllOpenDocs",s.confirmReplaceAllOpen);
            boolean("fillDirFieldFromActiveDoc",s.fillDirectoryFromActive);
            integer("inSelectionAutocheckThreshold",s.inSelectionThreshold,0,1024);
            integer("fillFindWhatThreshold",s.fillFindThreshold,1,16383);
        } else if (name == "FinderConfig") {
            boolean("wrappedLines",s.finderWrap); boolean("purgeBeforeEverySearch",s.finderPurge);
            boolean("showOnlyOneEntryPerFoundLine",s.finderOneEntryPerLine);
            boolean("FiF_ignoreunsavedChangesInOpenedFiles",s.folderPreferDisk);
        } else known = false;
        if (!valid) { error = "原版偏好参数无效或不支持："+name; return false; }
        if (!known) report.omitted.push_back(name);
        else {
            std::string missing;
            for (auto a : node.attributes()) if (!consumed.count(a.name())) { if (!missing.empty()) missing += "、"; missing += a.name(); }
            if (!missing.empty()) report.omitted.push_back(name+"："+missing);
            if (!children && node.first_child().type() == pugi::node_element) report.omitted.push_back(name+"：子项");
        }
    }
    return true;
}
