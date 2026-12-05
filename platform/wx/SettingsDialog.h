#pragma once
#include "Settings.h"
#include "NppImport.h"
#include "DialogLanguage.h"
#include "NppCommands.h"
#include "NppMenus.h"
#include "Toolbar.h"
#include <wx/wx.h>
#include <wx/accel.h>
#include <wx/notebook.h>
#include <wx/fontpicker.h>
#include <wx/clrpicker.h>
#include <wx/spinctrl.h>
#include <wx/scrolwin.h>
#include <wx/filedlg.h>
#include <wx/checklst.h>
#include <wx/dirdlg.h>
#include "TextEncoding.h"
#include <set>
#include <algorithm>
#include <functional>
#include <limits>
#include <tuple>

struct ShortcutCommand {
    int id;
    wxString label, defaultKey;
    size_t importedIndex = SIZE_MAX;
    std::vector<wxString> retiredKeys;
};
inline std::vector<wxString> shortcutKeys(const ShortcutCommand &command,const EditorSettings &s) {
    const ImportedShortcut *binding = command.importedIndex < s.importedShortcuts.size() ? &s.importedShortcuts[command.importedIndex] : nullptr;
    if (!binding) for (const auto &b : s.importedShortcuts) if (b.command == command.id) { binding = &b; break; }
    if (binding) { std::vector<wxString> keys; for (const auto &k : binding->keys) keys.push_back(wxString::FromUTF8(k)); return keys; }
    const auto it = s.shortcuts.find(command.id);
    return {it == s.shortcuts.end() ? command.defaultKey : wxString::FromUTF8(it->second)};
}
inline bool shortcutEntry(const wxString &key, int id, wxAcceleratorEntry &entry) {
    if (key.empty() || !entry.FromString(key)) return false;
    entry.Set(entry.GetFlags(), entry.GetKeyCode(), id);
    return true;
}
inline bool shortcutConflicts(const std::vector<ShortcutCommand> &commands, const EditorSettings &s) {
    std::map<std::pair<int, int>,int> used;
    for (const auto &command : commands) {
      for (const auto &key : shortcutKeys(command,s)) {
        if (key.empty()) continue;
        wxAcceleratorEntry entry;
        if (!shortcutEntry(key, command.id, entry)) return true;
        const auto found = used.emplace(std::make_pair(entry.GetFlags(),entry.GetKeyCode()),command.id);
        if (!found.second && found.first->second != command.id) return true;
      }
    }
    return false;
}
inline bool routeEditorShortcut(const std::vector<ShortcutCommand> &commands, const EditorSettings &s,
                                wxKeyEvent &event, const std::function<void(int)> &perform) {
    int flags = 0;
    if (event.ControlDown()) flags |= wxACCEL_CTRL;
    if (event.AltDown()) flags |= wxACCEL_ALT;
    if (event.ShiftDown()) flags |= wxACCEL_SHIFT;
#ifdef __WXOSX__
    if (event.RawControlDown()) flags |= wxACCEL_RAW_CTRL;
#endif
    auto matches = [&](const wxString &key, int id) {
        wxAcceleratorEntry entry;
        return shortcutEntry(key,id,entry) && entry.GetFlags()==flags && entry.GetKeyCode()==event.GetKeyCode();
    };
    for (const auto &command : commands) {
        for (const auto &key : shortcutKeys(command,s))
            if (matches(key,command.id)) { perform(command.id); return true; }
    }
    // Retired bindings must also be suppressed in Scintilla's built-in keymap.
    for (const auto &command : commands) {
        if (s.shortcuts.count(command.id) && matches(command.defaultKey,command.id)) return true;
        if (command.importedIndex < s.importedShortcuts.size())
            for (const auto &key : command.retiredKeys) if (matches(key,command.id)) return true;
    }
    return false;
}

class SettingsDialog final : public LanguageDialog {
public:
    SettingsDialog(wxWindow *parent, const EditorSettings &settings, const std::vector<ShortcutCommand> &commands,
                   const wxString &initialPage = {})
        : LanguageDialog(parent, wxID_ANY, "设置", wxDefaultPosition, wxSize(680, 620), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
          settings_(settings), commands_(commands) {
        auto *notebook = new wxNotebook(this, wxID_ANY);
        auto *general = new wxScrolledWindow(notebook);
        general->SetScrollRate(0,16);
        auto *grid = new wxFlexGridSizer(2, 10, 12);
        grid->AddGrowableCol(1);
        auto add = [&](const wxString &label, wxWindow *control) {
            auto *text = new wxStaticText(general, wxID_ANY, label); labels_[control] = text;
            grid->Add(text, 0, wxALIGN_CENTER_VERTICAL);
            grid->Add(control, 1, wxEXPAND);
        };
        wxFont font(wxFontInfo(settings.fontSize).Family(wxFONTFAMILY_TELETYPE));
        if (!settings.fontFace.empty()) font.SetFaceName(wxString::FromUTF8(settings.fontFace));
        font.SetNumericWeight(settings.fontWeight);
        font.SetStyle(settings.italic ? wxFONTSTYLE_ITALIC : wxFONTSTYLE_NORMAL);
        font_ = new wxFontPickerCtrl(general, wxID_ANY, font);
        add("编辑器字体", font_);
        auto *dialogFont = new wxTextCtrl(general,wxID_ANY,wxString::FromUTF8(settings.dialogFontFace));
        dialogFont->SetName("dialog_font_face"); add("对话框字体（留空使用系统字体）",dialogFont);
        extraTexts_.push_back({dialogFont,&EditorSettings::dialogFontFace});
        auto *dialogSize = new wxSpinCtrl(general,wxID_ANY,{},wxDefaultPosition,wxDefaultSize,
            wxSP_ARROW_KEYS,0,65535,settings.dialogFontSize);
        dialogSize->SetName("dialog_font_size"); add("对话框字号（0 使用系统字号）",dialogSize);
        viewNumbers_.push_back({dialogSize,&EditorSettings::dialogFontSize});
        auto *directoryMode = new wxChoice(general,wxID_ANY);
        for (const auto *label : {"当前文件所在目录","末次浏览目录","指定目录"}) directoryMode->Append(label);
        directoryMode->SetSelection(settings.openSaveDirectoryMode); directoryMode->SetName("open_save_directory_mode");
        add("打开 / 保存的起始目录",directoryMode); viewChoices_.push_back({directoryMode,&EditorSettings::openSaveDirectoryMode});
        for (const auto &entry : {std::tuple<const char *,const char *,std::string EditorSettings::*>{
            "指定目录","default_dialog_directory",&EditorSettings::defaultDialogDirectory},
            {"会话扩展名（留空使用默认）","session_extension",&EditorSettings::sessionExtension},
            {"工作区扩展名（留空使用默认）","workspace_extension",&EditorSettings::workspaceExtension}}) {
            auto *control = new wxTextCtrl(general,wxID_ANY,wxString::FromUTF8(settings.*std::get<2>(entry)));
            control->SetName(std::get<1>(entry)); add(std::get<0>(entry),control);
            extraTexts_.push_back({control,std::get<2>(entry)});
        }
        theme_ = new wxChoice(general, wxID_ANY);
        for (const auto &name : {"Light", "Dark", "Solarized"}) theme_->Append(name);
        theme_->SetStringSelection(wxString::FromUTF8(settings.theme));
        add("主题", theme_);
        auto *themeButtons = new wxPanel(general);
        auto *themeSizer = new wxBoxSizer(wxHORIZONTAL);
        auto *import = new wxButton(themeButtons,wxID_ANY,"导入 XML..."), *exportButton = new wxButton(themeButtons,wxID_ANY,"导出主题...");
        themeSizer->Add(import); themeSizer->Add(exportButton,0,wxLEFT,8); themeButtons->SetSizer(themeSizer);
        add("主题交换",themeButtons);
        import->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            wxFileDialog d(this,"导入主题",{},"","XML 主题|*.xml;*.nstheme",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
            if (d.ShowModal() != wxID_OK) return;
            auto candidate = result(); std::string error;
            if (!importTheme(std::string(d.GetPath().utf8_string()),candidate,error)) {
                wxMessageBox(wxString::FromUTF8(error),"主题",wxOK|wxICON_ERROR,this); return;
            }
            settings_ = std::move(candidate); theme_->SetStringSelection(wxString::FromUTF8(settings_.theme)); renderStyles();
        });
        exportButton->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            wxFileDialog d(this,"导出主题",{},"theme.xml","XML 主题|*.xml",wxFD_SAVE|wxFD_OVERWRITE_PROMPT);
            if (d.ShowModal() != wxID_OK) return;
            std::string error;
            if (!exportTheme(std::string(d.GetPath().utf8_string()),result(),error))
                wxMessageBox(wxString::FromUTF8(error),"主题",wxOK|wxICON_ERROR,this);
        });
        theme_->Bind(wxEVT_CHOICE,[this](wxCommandEvent &) {
            settings_.importedThemeName.clear(); settings_.caretColour = settings_.selectionColour = -1;
            settings_.styles.erase(std::remove_if(settings_.styles.begin(),settings_.styles.end(),
                [](const LanguageStyle &s) { return s.lexer == "*"; }),settings_.styles.end());
            renderStyles();
        });
        indent_ = new wxSpinCtrl(general, wxID_ANY); indent_->SetRange(1,256); indent_->SetValue(settings.tabWidth);
        add("缩进 / TAB 宽度", indent_);
        tabs_ = new wxCheckBox(general, wxID_ANY, "使用 TAB 缩进");
        tabs_->SetValue(settings.useTabs); add("缩进方式", tabs_);
        eol_ = new wxChoice(general, wxID_ANY);
        for (const auto &label : {"平台默认", "CRLF", "CR", "LF"}) eol_->Append(label);
        eol_->SetSelection(settings.defaultEol + 1); add("新文档换行", eol_);
        encoding_ = new wxChoice(general, wxID_ANY);
        for (const auto &name : TextEncoding::choices()) encoding_->Append(wxString::FromUTF8(name));
        encoding_->SetStringSelection(wxString::FromUTF8(settings.defaultEncoding)); add("新文档编码", encoding_);
        defaultLanguage_ = new wxChoice(general,wxID_ANY);
        for (const auto &language : languageChoices) defaultLanguage_->Append(wxString::FromUTF8(language.label));
        defaultLanguage_->SetSelection(settings.defaultLanguage); add("新文档语言",defaultLanguage_);
        ansiEncoding_ = new wxChoice(general,wxID_ANY);
        for (const auto &name : TextEncoding::choices()) ansiEncoding_->Append(wxString::FromUTF8(name));
        ansiEncoding_->SetStringSelection(wxString::FromUTF8(settings.ansiEncoding)); add("ANSI 默认编码",ansiEncoding_);
        maintainIndent_ = new wxChoice(general,wxID_ANY);
        for (const auto *label : {"不自动缩进","按语言自动缩进","复制上一行缩进"}) maintainIndent_->Append(label);
        maintainIndent_->SetSelection(settings.maintainIndent); add("回车缩进",maintainIndent_);
        restore_ = new wxCheckBox(general, wxID_ANY, "启动时恢复文档和未保存内容");
        restore_->SetValue(settings.restoreSession); add("会话恢复", restore_);
        auto *recentCount = new wxSpinCtrl(general,wxID_ANY);
        recentCount->SetRange(0,recentFileMaximum); recentCount->SetValue(settings.recentFileCount);
        recentCount->SetName("recent_file_count"); add("最近文件条数（0 为不记录）",recentCount);
        viewNumbers_.push_back({recentCount,&EditorSettings::recentFileCount});
        auto *recentLength = new wxSpinCtrl(general,wxID_ANY);
        recentLength->SetRange(-1,259); recentLength->SetValue(settings.recentFileLength);
        recentLength->SetName("recent_file_length"); add("最近路径显示长度（-1 全路径，0 文件名）",recentLength);
        viewNumbers_.push_back({recentLength,&EditorSettings::recentFileLength});
        auto *recentSubMenu = new wxCheckBox(general,wxID_ANY,"放入“最近文件”子菜单");
        recentSubMenu->SetValue(settings.recentFilesInSubMenu); recentSubMenu->SetName("recent_files_submenu");
        add("最近文件位置",recentSubMenu); viewChecks_.push_back({recentSubMenu,&EditorSettings::recentFilesInSubMenu});
        auto *checkHistory = new wxCheckBox(general,wxID_ANY,"恢复历史时移除不存在的文件");
        checkHistory->SetValue(settings.checkHistoryFiles); checkHistory->SetName("check_history_files");
        add("最近文件检查",checkHistory); viewChecks_.push_back({checkHistory,&EditorSettings::checkHistoryFiles});
        auto *keepAbsent = new wxCheckBox(general,wxID_ANY,"恢复会话时询问是否保留暂时不可访问文件的空白只读标签");
        keepAbsent->SetValue(settings.keepSessionAbsentFileEntries); keepAbsent->SetName("keep_session_absent_files");
        add("会话恢复",keepAbsent); viewChecks_.push_back({keepAbsent,&EditorSettings::keepSessionAbsentFileEntries});
        auto *detection = new wxChoice(general,wxID_ANY);
        for (const auto *label : {"关闭","全部打开的文件","两侧视图当前显示的文件"}) detection->Append(label);
        detection->SetSelection(settings.fileDetectionScope); detection->SetName("file_detection_scope");
        add("磁盘文件变化检测",detection); viewChoices_.push_back({detection,&EditorSettings::fileDetectionScope});
        for (const auto &entry : {std::pair<const char *,bool EditorSettings::*>{
            "无未保存修改时自动重新载入",&EditorSettings::fileAutoReload},
            {"重新载入后跳到文件末尾",&EditorSettings::fileReloadGoEnd}}) {
            auto *check = new wxCheckBox(general,wxID_ANY,entry.first);
            check->SetValue(settings.*(entry.second));
            check->SetName(entry.second == &EditorSettings::fileAutoReload ? "file_auto_reload" : "file_reload_go_end");
            add("磁盘文件变化检测",check); viewChecks_.push_back({check,entry.second});
        }
        markCase_ = new wxCheckBox(general,wxID_ANY,"彩色标记区分大小写");
        markCase_->SetValue(settings.markCaseSensitive); add("五组标记",markCase_);
        markWord_ = new wxCheckBox(general,wxID_ANY,"彩色标记只匹配全词");
        markWord_->SetValue(settings.markWholeWord); add("",markWord_);
        for (const auto &entry : {std::tuple<const char *,const char *,bool EditorSettings::*>{
            "禁止直接输入 C0 控制字符和 DEL","input_block_c0",&EditorSettings::blockControlCharacterInput},
            {"方向键、Enter、Backspace 将列选区转为多光标","input_column_to_multi",&EditorSettings::columnSelectionToMultiEdit},
            {"禁止拖动选中文字","input_disable_text_drag",&EditorSettings::disableSelectedTextDragDrop}}) {
            auto *check = new wxCheckBox(general,wxID_ANY,std::get<0>(entry));
            check->SetName(std::get<1>(entry)); check->SetValue(settings.*std::get<2>(entry));
            add("输入与选区",check); viewChecks_.push_back({check,std::get<2>(entry)});
        }
        for (const auto &entry : {std::pair<const char *,bool EditorSettings::*>{"显示缩进参考线",&EditorSettings::indentGuides},
            {"按当前可见行动态调整行号宽度",&EditorSettings::lineNumberDynamicWidth},
            {"选中文字使用统一前景色",&EditorSettings::selectionSingleForeground},
            {"显示自动换行符号",&EditorSettings::wrapSymbols},{"显示书签栏",&EditorSettings::bookmarkMargin},
            {"允许普通选区虚拟空格",&EditorSettings::virtualSpace},{"允许滚动超过末行",&EditorSettings::scrollBeyondLastLine},
            {"允许鼠标多重选择",&EditorSettings::multipleSelection},{"无选区时复制或剪切当前行",&EditorSettings::lineCopyWithoutSelection},
            {"Backspace 按缩进退格",&EditorSettings::backspaceUnindent},{"显示工具栏",&EditorSettings::toolbarVisible},
            {"显示状态栏",&EditorSettings::statusbarVisible},{"显示标签栏",&EditorSettings::tabbarVisible},
            {"允许拖动标签",&EditorSettings::tabDrag},{"显示标签关闭按钮",&EditorSettings::tabCloseButton},
            {"双击关闭标签",&EditorSettings::tabDoubleClickClose},{"双视图上下排列",&EditorSettings::splitHorizontal},
            {"Ctrl+Tab 显示文档切换器",&EditorSettings::documentSwitcher},{"按最近使用顺序切换文档",&EditorSettings::switcherMru},
            {"自动检测编码",&EditorSettings::detectEncoding},{"无 BOM 优先按 UTF-8 打开",&EditorSettings::openAnsiAsUtf8},
            {"将选中文字填入查找框",&EditorSettings::fillFindSelection},{"将光标所在单词填入查找框",&EditorSettings::fillFindCaret},
            {"单次替换后停止查找",&EditorSettings::replaceStops},{"增量搜索栏放在顶部",&EditorSettings::incrementalAtTop},
            {"查找输入框使用等宽字体",&EditorSettings::monospacedFind},
            {"输出搜索结果后保留查找窗口",&EditorSettings::findAlwaysVisible},
            {"替换所有打开文档前确认",&EditorSettings::confirmReplaceAllOpen},
            {"文件搜索目录随活动文件更新",&EditorSettings::fillDirectoryFromActive},
            {"搜索结果自动换行",&EditorSettings::finderWrap},
            {"每轮搜索前清除旧结果",&EditorSettings::finderPurge},
            {"搜索结果合并同一行的匹配",&EditorSettings::finderOneEntryPerLine},
            {"文件搜索优先使用磁盘原文",&EditorSettings::folderPreferDisk},
            {"定时保存未保存内容的恢复快照",&EditorSettings::snapshotMode}}) {
            auto *control = new wxCheckBox(general,wxID_ANY,entry.first); control->SetValue(settings.*(entry.second));
            add("视图",control); viewChecks_.push_back({control,entry.second});
        }
        for (const auto &entry : {std::pair<const char *,int EditorSettings::*>{"光标宽度",&EditorSettings::caretWidth},
            {"光标闪烁间隔（毫秒，0 为不闪烁）",&EditorSettings::caretBlink}}) {
            auto *control = new wxSpinCtrl(general,wxID_ANY);
            control->SetRange(0,entry.second == &EditorSettings::caretWidth ? 3 : 10000);
            control->SetValue(settings.*(entry.second)); add(entry.first,control); viewNumbers_.push_back({control,entry.second});
        }
        auto *snapshotTiming = new wxSpinCtrl(general,wxID_ANY);
        for (const auto &entry : {std::pair<const char *,int EditorSettings::*>{
            "自动启用选区搜索的最少字符数（0 为手动）",&EditorSettings::inSelectionThreshold},
            {"自动填入查找框的最多字符数",&EditorSettings::fillFindThreshold}}) {
            auto *control = new wxSpinCtrl(general,wxID_ANY);
            const bool selection = entry.second == &EditorSettings::inSelectionThreshold;
            control->SetRange(selection ? 0 : 1,selection ? 1024 : 16383);
            control->SetValue(settings.*entry.second);
            control->SetName(selection ? "search_selection_threshold" : "search_fill_threshold");
            add(entry.first,control); viewNumbers_.push_back({control,entry.second});
        }
        snapshotTiming->SetRange(1,std::numeric_limits<int>::max()); snapshotTiming->SetValue(settings.snapshotIntervalMs);
        add("恢复快照间隔（毫秒）",snapshotTiming);
        viewNumbers_.push_back({snapshotTiming,&EditorSettings::snapshotIntervalMs});
        for (const auto &entry : {std::pair<const char *,int EditorSettings::*>{"自动换行缩进",&EditorSettings::wrapIndentMode},
            {"当前行显示",&EditorSettings::currentLineMode}}) {
            auto *control = new wxChoice(general,wxID_ANY);
            const bool wrap = entry.second == &EditorSettings::wrapIndentMode;
            for (const auto *label : wrap ? std::vector<const char *>{"不缩进","与原行对齐","增加一级缩进"} :
                std::vector<const char *>{"不显示","背景高亮","边框"}) control->Append(label);
            control->SetSelection(settings.*(entry.second)); add(entry.first,control); viewChoices_.push_back({control,entry.second});
        }
        auto *changes = new wxChoice(general,wxID_ANY);
        for (const auto *label : {"关闭","边栏标记","文字标记","边栏和文字标记"}) changes->Append(label);
        changes->SetSelection(settings.changeHistory); changes->SetName("change_history_setting");
        add("修改轨迹（重启后生效）",changes); viewChoices_.push_back({changes,&EditorSettings::changeHistory});
        auto *foldMarkers = new wxChoice(general,wxID_ANY);
        for (const auto *label : {"加减号","箭头","圆形加减号","方框加减号","隐藏折叠栏"}) foldMarkers->Append(label);
        foldMarkers->SetSelection(settings.foldMarkerStyle); foldMarkers->SetName("fold_marker_style");
        add("折叠标记样式",foldMarkers); viewChoices_.push_back({foldMarkers,&EditorSettings::foldMarkerStyle});
        for (const auto &entry : {std::tuple<const char *,const char *,int EditorSettings::*>{
            "主视图缩放级别","zoom_primary",&EditorSettings::zoom},
            {"副视图缩放级别","zoom_secondary",&EditorSettings::zoom2}}) {
            auto *control = new wxSpinCtrl(general,wxID_ANY,{},wxDefaultPosition,wxDefaultSize,
                wxSP_ARROW_KEYS,-10,100,settings.*(std::get<2>(entry)));
            control->SetName(std::get<1>(entry)); add(std::get<0>(entry),control);
            viewNumbers_.push_back({control,std::get<2>(entry)});
        }
        auto *zoomSync = new wxCheckBox(general,wxID_ANY,"同步主副视图缩放");
        zoomSync->SetName("zoom_sync"); zoomSync->SetValue(settings.zoomSync);
        add("缩放",zoomSync); viewChecks_.push_back({zoomSync,&EditorSettings::zoomSync});
        for (const auto &entry : {std::pair<const char *,int EditorSettings::*>{"左侧留白",&EditorSettings::paddingLeft},
            {"右侧留白",&EditorSettings::paddingRight},{"专注模式宽度分母",&EditorSettings::distractionFreeDivisor}}) {
            auto *control = new wxSpinCtrl(general,wxID_ANY);
            const bool divisor = entry.second == &EditorSettings::distractionFreeDivisor;
            control->SetRange(divisor ? 3 : 0,divisor ? 9 : 30); control->SetValue(settings.*(entry.second));
            add(entry.first,control); viewNumbers_.push_back({control,entry.second});
        }
        auto *generalSizer = new wxBoxSizer(wxVERTICAL);
        generalSizer->Add(grid, 0, wxEXPAND | wxALL, 16);
        general->SetSizer(generalSizer);
        notebook->AddPage(general, "常规");
        auto *characters = new wxScrolledWindow(notebook); characters->SetScrollRate(0,16);
        auto *characterGrid = new wxFlexGridSizer(2,10,12); characterGrid->AddGrowableCol(1);
        const auto characterAdd = [&](const wxString &label,wxWindow *control) {
            auto *text = new wxStaticText(characters,wxID_ANY,label); labels_[control] = text;
            characterGrid->Add(text,0,wxALIGN_CENTER_VERTICAL);
            characterGrid->Add(control,1,wxEXPAND);
        };
        for (const auto &entry : std::vector<std::tuple<const char *,const char *,bool EditorSettings::*>>{
            {"显示空格与 TAB","character_whitespace",&EditorSettings::whitespace},
            {"显示 CR / LF 换行符","character_eol",&EditorSettings::eolVisible},
            {"显示不可打印字符","character_non_printing",&EditorSettings::nonPrinting},
            {"显示控制字符与 Unicode 换行符","character_controls",&EditorSettings::controlCharacters},
            {"不可打印字符使用自定义颜色","character_custom_colour",&EditorSettings::nonPrintingCustomColour},
            {"控制字符沿用不可打印字符的格式与颜色","character_include_controls",&EditorSettings::nonPrintingIncludeControls}}) {
            auto *check = new wxCheckBox(characters,wxID_ANY,std::get<0>(entry));
            check->SetName(std::get<1>(entry)); check->SetValue(settings.*(std::get<2>(entry)));
            characterAdd("",check); viewChecks_.push_back({check,std::get<2>(entry)});
        }
        for (const auto &entry : std::vector<std::tuple<const char *,const char *,int EditorSettings::*,std::vector<const char *>>>{
            {"CR / LF 样式","character_eol_mode",&EditorSettings::eolDisplayMode,
                {"普通文字","圆角方框","普通文字与自定义颜色","圆角方框与自定义颜色"}}}) {
            auto *choice = new wxChoice(characters,wxID_ANY);
            for (const auto *label : std::get<3>(entry)) choice->Append(label);
            choice->SetName(std::get<1>(entry)); choice->SetSelection(settings.*(std::get<2>(entry)));
            characterAdd(std::get<0>(entry),choice); viewChoices_.push_back({choice,std::get<2>(entry)});
        }
        auto *npcMode = new wxChoice(characters,wxID_ANY);
        npcMode->Append("缩写"); npcMode->Append("Unicode 编码");
        npcMode->SetName("character_non_printing_mode"); npcMode->SetSelection(settings.nonPrintingMode == 2 ? 1 : 0);
        npcMode->Bind(wxEVT_CHOICE,[this,npcMode](wxCommandEvent &) {
            settings_.nonPrintingMode = npcMode->GetSelection()+1;
        });
        characterAdd("不可打印字符格式",npcMode);
        for (const auto &entry : {std::pair<const char *,const char *>{"CR / LF 自定义颜色","EOL custom color"},
            {"不可打印字符自定义颜色","Non-printing characters custom color"}}) {
            int initial = 0xc0c0c0;
            for (const auto &style : settings.styles)
                if (style.lexer == "*" && style.name == entry.second && style.foreground >= 0) initial = style.foreground;
            auto *picker = new wxColourPickerCtrl(characters,wxID_ANY,colour(initial));
            picker->SetName(entry.second); characterAdd(entry.first,picker);
            characterColours_.push_back({picker,entry.second});
            picker->Bind(wxEVT_COLOURPICKER_CHANGED,[this,picker,name = std::string(entry.second)](wxColourPickerEvent &) {
                const auto found = std::find_if(settings_.styles.begin(),settings_.styles.end(),
                    [&](const auto &style) { return style.lexer == "*" && style.name == name; });
                if (found != settings_.styles.end()) found->foreground = colour(picker->GetColour());
                else {
                    LanguageStyle style; style.lexer = "*"; style.name = name;
                    style.foreground = colour(picker->GetColour()); style.colorStyle = 1;
                    settings_.styles.push_back(std::move(style));
                }
                renderStyles();
            });
        }
        auto *characterSizer = new wxBoxSizer(wxVERTICAL);
        characterSizer->Add(characterGrid,0,wxEXPAND|wxALL,16); characters->SetSizer(characterSizer);
        notebook->AddPage(characters,"字符显示");
        auto *visual = new wxScrolledWindow(notebook); visual->SetScrollRate(0,16);
        auto *visualGrid = new wxFlexGridSizer(2,10,12); visualGrid->AddGrowableCol(1);
        auto visualAdd = [&](const wxString &label,wxWindow *control) {
            auto *text = new wxStaticText(visual,wxID_ANY,label); labels_[control] = text;
            visualGrid->Add(text,0,wxALIGN_CENTER_VERTICAL);
            visualGrid->Add(control,1,wxEXPAND);
        };
        for (const auto &entry : {std::pair<const char *,bool EditorSettings::*>{"选中文字自动高亮",&EditorSettings::smartHighlight},
            {"高亮区分大小写",&EditorSettings::smartMatchCase},{"高亮只匹配完整单词",&EditorSettings::smartWholeWord},
            {"高亮沿用查找的大小写与全词设置",&EditorSettings::smartUseFind},{"同时高亮另一视图",&EditorSettings::smartOtherView},
            {"高亮 HTML / XML 配对标签",&EditorSettings::tagHighlight},{"高亮标签属性",&EditorSettings::tagAttributes},
            {"允许匹配非 HTML 区域中的标签",&EditorSettings::tagNonHtml},{"使用默认单词字符",&EditorSettings::wordCharsDefault},
            {"右键保持已有选区",&EditorSettings::rightClickKeepsSelection},{"边界列显示为背景",&EditorSettings::edgeBackground},
            {"显示菜单栏",&EditorSettings::menuVisible}}) {
            auto *control = new wxCheckBox(visual,wxID_ANY,entry.first);
            control->SetValue(settings.*(entry.second)); visualAdd("",control); viewChecks_.push_back({control,entry.second});
        }
        for (const auto &entry : std::vector<std::tuple<const char *,int EditorSettings::*,std::vector<const char *>>>{
            {"可点击链接",&EditorSettings::urlStyle,{"关闭","悬停前景","下划线与悬停前景","悬停背景","下划线与悬停背景"}},
            {"搜索引擎",&EditorSettings::searchEngine,{"自定义 / 默认 Google","DuckDuckGo","Google","Bing（原版使用 DuckDuckGo）","Yahoo","Stack Overflow"}},
            {"工具栏外观",&EditorSettings::toolbarStyle,{"标准位图","线框小图标","线框大图标","填充小图标","填充大图标","文字"}}}) {
            auto *choice = new wxChoice(visual,wxID_ANY);
            for (const auto *label : std::get<2>(entry)) choice->Append(label);
            choice->SetSelection(settings.*(std::get<1>(entry))); visualAdd(std::get<0>(entry),choice);
            viewChoices_.push_back({choice,std::get<1>(entry)});
        }
        for (const auto &entry : {std::pair<const char *,std::string EditorSettings::*>{"额外 URL 协议（用空格分隔）",&EditorSettings::uriSchemes},
            {"自定义搜索 URL，文字用 $(CURRENT_WORD)",&EditorSettings::customSearch},{"预览浏览器程序路径",&EditorSettings::browserPath},
            {"额外单词字符",&EditorSettings::wordChars},{"边界列（用空格分隔）",&EditorSettings::edgeColumns}}) {
            auto *control = new wxTextCtrl(visual,wxID_ANY,wxString::FromUTF8(settings.*(entry.second)));
            visualAdd(entry.first,control); extraTexts_.push_back({control,entry.second});
        }
        auto *translate = new wxButton(visual,wxID_ANY,"导入原版 nativeLang XML…");
        visualAdd("界面语言",translate); translate->SetName("import_interface_language");
        translate->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            wxFileDialog dialog(this,"导入界面语言",{},{},"XML|*.xml",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
            if (dialog.ShowModal() != wxID_OK) return;
            auto candidate = result(); std::string error;
            if (!readNppConfiguration(std::string(dialog.GetPath().utf8_string()),candidate,error))
                wxMessageBox(wxString::FromUTF8(error),"界面语言",wxOK|wxICON_ERROR,this);
            else { settings_ = std::move(candidate); dialogLanguage_.apply(this,settings_); }
        });
        auto *visualSizer = new wxBoxSizer(wxVERTICAL); visualSizer->Add(visualGrid,0,wxEXPAND|wxALL,16);
        visual->SetSizer(visualSizer); notebook->AddPage(visual,"高亮、链接与界面");
        auto *toolbarPage = new wxPanel(notebook);
        auto *toolbarSizer = new wxBoxSizer(wxVERTICAL);
        toolbarSizer->Add(new wxStaticText(toolbarPage,wxID_ANY,"勾选要显示的按钮和分隔线；图标外观在“高亮、链接与界面”中选择。"),0,wxALL,10);
        toolbarButtons_ = new wxCheckListBox(toolbarPage,wxID_ANY);
        toolbarButtons_->SetName("toolbar_buttons");
        for (size_t index = 0;index < originalToolbar().size();++index) {
            const auto &button = originalToolbar()[index];
            wxString label = "──────── 分隔线";
            if (button.originalCommand) {
                const int id = nppCommandId(button.originalCommand);
                const auto found = std::find_if(commands_.begin(),commands_.end(),[id](const auto &c) { return c.id == id; });
                label = found == commands_.end() ? wxString::FromUTF8(button.customName) : found->label;
            }
            toolbarButtons_->Append(label);
        }
        toolbarSizer->Add(toolbarButtons_,1,wxEXPAND|wxALL,10);
        toolbarSizer->Add(new wxStaticText(toolbarPage,wxID_ANY,"自定义 ICO 目录（可只替换部分图标；留空使用内置图标）"),0,wxLEFT|wxRIGHT,10);
        toolbarIcons_ = new wxTextCtrl(toolbarPage,wxID_ANY);
        toolbarIcons_->SetName("toolbar_icon_directory");
        toolbarSizer->Add(toolbarIcons_,0,wxEXPAND|wxALL,10);
        auto *toolbarActions = new wxBoxSizer(wxHORIZONTAL);
        auto *browseIcons = new wxButton(toolbarPage,wxID_ANY,"选择图标目录…");
        auto *importToolbar = new wxButton(toolbarPage,wxID_ANY,"导入 toolbarButtonsConf.xml…");
        auto *resetToolbar = new wxButton(toolbarPage,wxID_ANY,"恢复默认按钮和图标");
        toolbarActions->Add(browseIcons,0,wxRIGHT,6); toolbarActions->Add(importToolbar,0,wxRIGHT,6); toolbarActions->Add(resetToolbar);
        toolbarSizer->Add(toolbarActions,0,wxALL,10);
        browseIcons->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            wxDirDialog dialog(this,"选择原版 toolbarIcons 图标目录",toolbarIcons_->GetValue(),wxDD_DIR_MUST_EXIST);
            if (dialog.ShowModal() == wxID_OK) toolbarIcons_->SetValue(dialog.GetPath());
        });
        importToolbar->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            wxFileDialog dialog(this,"导入工具栏配置",{},{},"XML|*.xml",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
            if (dialog.ShowModal() != wxID_OK) return;
            auto candidate = result(); std::string error;
            if (!readNppConfiguration(std::string(dialog.GetPath().utf8_string()),candidate,error))
                wxMessageBox(wxString::FromUTF8(error),"工具栏配置",wxOK|wxICON_ERROR,this);
            else { settings_ = std::move(candidate); renderToolbarSettings(); }
        });
        resetToolbar->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            for (unsigned n = 0;n < toolbarButtons_->GetCount();++n) toolbarButtons_->Check(n);
            toolbarIcons_->Clear();
        });
        renderToolbarSettings();
        toolbarPage->SetSizer(toolbarSizer); notebook->AddPage(toolbarPage,"工具栏按钮");
        auto *tabPreferences = new wxScrolledWindow(notebook); tabPreferences->SetScrollRate(0,16);
        auto *tabSizer = new wxBoxSizer(wxVERTICAL);
        for (const auto &entry : {std::tuple<const char *,const char *,bool EditorSettings::*>{"标签在左侧竖排","tab_vertical",&EditorSettings::tabVertical},
            {"关闭最后一个标签后退出","tab_quit_on_empty",&EditorSettings::quitOnEmpty},
            {"全部保存前显示确认","save_all_confirm",&EditorSettings::saveAllConfirm},
            {"标签自动排列为多行","tab_multiline",&EditorSettings::tabMultiLine},
            {"缩小标签字体与高度","tab_reduced",&EditorSettings::tabReduced},
            {"非活动标签也显示按钮","tab_inactive_buttons",&EditorSettings::tabInactiveButtons},
            {"显示固定按钮","tab_pin_button",&EditorSettings::tabPinButton},
            {"固定按钮仅在已固定标签上显示","tab_only_pinned_button",&EditorSettings::tabOnlyPinnedButton},
            {"文档列表显示扩展名列","document_extension_column",&EditorSettings::documentExtColumn},
            {"文档列表显示路径列","document_path_column",&EditorSettings::documentPathColumn},
            {"函数列表按名称排序","function_sort",&EditorSettings::functionSort}}) {
            auto *control = new wxCheckBox(tabPreferences,wxID_ANY,std::get<0>(entry));
            control->SetName(std::get<1>(entry)); control->SetValue(settings.*(std::get<2>(entry)));
            tabSizer->Add(control,0,wxALL,6); viewChecks_.push_back({control,std::get<2>(entry)});
        }
        auto *compactLabel = new wxStaticText(tabPreferences,wxID_ANY,"标签标题保留字符数（0 为完整标题）");
        dialogLanguage_.label(compactLabel,"Preference/Tabbar",6136); tabSizer->Add(compactLabel,0,wxALL,6);
        auto *compact = new wxSpinCtrl(tabPreferences,wxID_ANY,{},wxDefaultPosition,wxDefaultSize,
            wxSP_ARROW_KEYS,0,INT32_MAX,settings.tabCompactLength);
        compact->SetName("tab_compact_length"); tabSizer->Add(compact,0,wxEXPAND|wxALL,6);
        viewNumbers_.push_back({compact,&EditorSettings::tabCompactLength});
        auto *tabImport = new wxButton(tabPreferences,wxID_ANY,"导入原版 tabContextMenu.xml…");
        tabImport->SetName("import_tab_context_menu"); tabSizer->Add(tabImport,0,wxALL,6);
        tabImport->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            wxFileDialog dialog(this,"导入标签右键菜单",{},{},"XML|*.xml",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
            if (dialog.ShowModal() != wxID_OK) return;
            auto candidate = result(); std::string error;
            if (!readNppConfiguration(std::string(dialog.GetPath().utf8_string()),candidate,error) || !candidate.customTabContextMenu)
                wxMessageBox(wxString::FromUTF8(error.empty() ? "文件没有 TabContextMenu。" : error),"标签菜单",wxOK|wxICON_ERROR,this);
            else { settings_.customTabContextMenu = true; settings_.tabContextMenu = std::move(candidate.tabContextMenu); }
        });
        auto *tabReset = new wxButton(tabPreferences,wxID_ANY,"恢复默认标签右键菜单");
        tabSizer->Add(tabReset,0,wxALL,6);
        tabReset->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { settings_.customTabContextMenu = false; settings_.tabContextMenu.clear(); });
        tabPreferences->SetSizer(tabSizer); notebook->AddPage(tabPreferences,"标签与列表");
        auto *languages = new wxScrolledWindow(notebook);
        languages->SetScrollRate(0,16);
        auto *languageGrid = new wxFlexGridSizer(2,10,12); languageGrid->AddGrowableCol(1);
        auto languageAdd = [&](const wxString &label,wxWindow *control) {
            auto *text = new wxStaticText(languages,wxID_ANY,label); labels_[control] = text;
            languageGrid->Add(text,0,wxALIGN_CENTER_VERTICAL);
            languageGrid->Add(control,1,wxEXPAND);
        };
        language_ = new wxChoice(languages,wxID_ANY); language_->SetName("language_preferences_language");
        std::set<std::string> seenLanguages;
        for (int n = 1;n < languageChoiceCount;++n) {
            const auto &choice = languageChoices[n];
            const auto name = languagePreferenceIdentity(themeLanguageForPath(choice.example,
                *choice.lexer ? choice.lexer : App::lexerForPath(choice.example)));
            if (seenLanguages.insert(name).second) {
                languageNames_.push_back(name); language_->Append(wxString::FromUTF8(choice.label));
            }
        }
        languageNames_.push_back("javascript"); language_->Append("JavaScript（嵌入式）");
        languageNames_.push_back("searchResult"); language_->Append("搜索结果");
        languageAdd("语言",language_);
        languageInherit_ = new wxCheckBox(languages,wxID_ANY,"使用常规页的全局缩进设置");
        languageInherit_->SetName("language_preferences_inherit"); languageAdd("继承设置",languageInherit_);
        languageTab_ = new wxSpinCtrl(languages,wxID_ANY); languageTab_->SetRange(1,256);
        languageTab_->SetName("language_preferences_tab"); languageAdd("TAB 与缩进宽度",languageTab_);
        languageUseTabs_ = new wxCheckBox(languages,wxID_ANY,"使用 TAB（取消则使用空格）");
        languageUseTabs_->SetName("language_preferences_tabs"); languageAdd("缩进字符",languageUseTabs_);
        languageBackspace_ = new wxCheckBox(languages,wxID_ANY,"退格一次减少一级缩进");
        languageBackspace_->SetName("language_preferences_backspace"); languageAdd("退格行为",languageBackspace_);
        languageExtensions_ = new wxTextCtrl(languages,wxID_ANY);
        languageExtensions_->SetName("language_preferences_extensions"); languageAdd("自定义扩展名",languageExtensions_);
        auto *languageSizer = new wxBoxSizer(wxVERTICAL);
        languageSizer->Add(languageGrid,0,wxEXPAND|wxALL,16);
        languageSizer->Add(new wxStaticText(languages,wxID_ANY,
            "扩展名用空格分隔，例如 pyw pyx，不加点号或星号。\n自定义扩展名优先于默认关联；手动选择语言优先于扩展名。\n可从“导入原版配置”导入 langs.xml 的缩进及默认扩展名、\nstylers.xml 的自定义扩展名。"),
            0,wxLEFT|wxRIGHT|wxBOTTOM,16);
        languages->SetSizer(languageSizer); notebook->AddPage(languages,"语言与缩进");
        language_->SetSelection(0); loadLanguagePreferences();
        language_->Bind(wxEVT_CHOICE,[this](wxCommandEvent &) {
            saveLanguagePreferences(settings_); loadLanguagePreferences();
        });
        languageInherit_->Bind(wxEVT_CHECKBOX,[this](wxCommandEvent &) { enableLanguagePreferences(); });
        auto *completion = new wxScrolledWindow(notebook);
        completion->SetScrollRate(0,16);
        auto *completionGrid = new wxFlexGridSizer(2,8,12); completionGrid->AddGrowableCol(1);
        auto completionAdd = [&](const wxString &label,wxWindow *control) {
            auto *text = new wxStaticText(completion,wxID_ANY,label); labels_[control] = text;
            completionGrid->Add(text,0,wxALIGN_CENTER_VERTICAL);
            completionGrid->Add(control,1,wxEXPAND);
        };
        completionMode_ = new wxChoice(completion,wxID_ANY);
        for (const auto &label : {"API 与文档单词","仅 API","仅文档单词"}) completionMode_->Append(label);
        completionMode_->SetSelection(settings.completion.mode); completionAdd("补全来源",completionMode_);
        completionTrigger_ = new wxSpinCtrl(completion,wxID_ANY);
        completionTrigger_->SetRange(1,1000); completionTrigger_->SetValue(settings.completion.triggerLength);
        completionAdd("自动补全触发字符数",completionTrigger_);
        const std::pair<const char *,bool CompletionSettings::*> checks[] = {
            {"忽略大小写",&CompletionSettings::ignoreCase},{"数字开头不自动补全",&CompletionSettings::ignoreNumbers},
            {"自动函数调用提示",&CompletionSettings::callTips},{"Enter 确认补全",&CompletionSettings::acceptEnter},
            {"Tab 确认补全",&CompletionSettings::acceptTab},{"自动闭合 HTML / XML 标签",&CompletionSettings::tagClosing}};
        for (const auto &check : checks) {
            auto *control = new wxCheckBox(completion,wxID_ANY,wxString::FromUTF8(check.first));
            control->SetValue(settings.completion.*(check.second));
            completionChecks_.push_back({control,check.second}); completionAdd("",control);
        }
        const char *pairLabels[] = {"自动插入 ( )","自动插入 [ ]","自动插入 { }","自动插入双引号","自动插入单引号"};
        for (size_t n = 0;n < 5;++n) {
            auto *control = new wxCheckBox(completion,wxID_ANY,wxString::FromUTF8(pairLabels[n]));
            control->SetValue(settings.completion.pairs[n]); pairChecks_.push_back(control); completionAdd("",control);
        }
        for (size_t n = 0;n < 3;++n) {
            auto *row = new wxPanel(completion); auto *sizer = new wxBoxSizer(wxHORIZONTAL);
            auto *open = new wxTextCtrl(row,wxID_ANY,wxString::FromUTF8(settings.completion.customPairs[n].first));
            auto *close = new wxTextCtrl(row,wxID_ANY,wxString::FromUTF8(settings.completion.customPairs[n].second));
            sizer->Add(open,1); sizer->Add(close,1,wxLEFT,8); row->SetSizer(sizer);
            customPairs_.push_back({open,close}); completionAdd(wxString::Format("自定义字符对 %zu",n+1),row);
        }
        auto *completionSizer = new wxBoxSizer(wxVERTICAL);
        completionSizer->Add(completionGrid,0,wxEXPAND|wxALL,16); completion->SetSizer(completionSizer);
        notebook->AddPage(completion,"补全与自动插入");

        auto *history = new wxPanel(notebook);
        auto *historySizer = new wxBoxSizer(wxVERTICAL);
        backup_ = new wxCheckBox(history,wxID_ANY,"保存前备份磁盘上的旧版本");
        backup_->SetValue(settings.backupOnSave);
        recovery_ = new wxCheckBox(history,wxID_ANY,"自动快照保留未保存内容的历史版本");
        recovery_->SetValue(settings.recoveryVersions);
        historySizer->Add(backup_,0,wxALL,12); historySizer->Add(recovery_,0,wxLEFT|wxRIGHT|wxBOTTOM,12);
        historySizer->Add(new wxStaticText(history,wxID_ANY,"保存前备份方式"),0,wxLEFT|wxRIGHT,12);
        backupMode_ = new wxChoice(history,wxID_ANY);
        for (const auto *name : {"不备份","简单备份（文件名.bak）","时间戳备份"}) backupMode_->Append(name);
        backupMode_->SetSelection(settings.backupMode); historySizer->Add(backupMode_,0,wxALL|wxEXPAND,12);
        backupUseDirectory_ = new wxCheckBox(history,wxID_ANY,"使用自定义备份目录");
        backupUseDirectory_->SetValue(settings.backupUseDirectory);
        historySizer->Add(backupUseDirectory_,0,wxLEFT|wxRIGHT,12);
        backupDirectory_ = new wxTextCtrl(history,wxID_ANY,wxString::FromUTF8(settings.backupDirectory));
        historySizer->Add(backupDirectory_,0,wxALL|wxEXPAND,12);
        auto *historyGrid = new wxFlexGridSizer(2,10,12); historyGrid->AddGrowableCol(1);
        auto historyNumber = [&](const wxString &label,int value,int minimum,int maximum) {
            historyGrid->Add(new wxStaticText(history,wxID_ANY,label),0,wxALIGN_CENTER_VERTICAL);
            auto *spin = new wxSpinCtrl(history,wxID_ANY); spin->SetRange(minimum,maximum); spin->SetValue(value);
            historyGrid->Add(spin,1,wxEXPAND); return spin;
        };
        versions_ = historyNumber("每份文档、每种类型的版本数",settings.historyVersions,1,100);
        days_ = historyNumber("保留天数",settings.historyDays,1,3650);
        historyMiB_ = historyNumber("全部历史内容上限（MiB）",settings.historyMiB,64,4096);
        historySizer->Add(historyGrid,0,wxEXPAND|wxALL,12);
        historySizer->Add(new wxStaticText(history,wxID_ANY,"恢复版本内存预算可在“资源限额”调整。\n简单备份保存在源目录；时间戳备份默认保存在 nppBackup 子目录。"),0,wxALL,12);
        history->SetSizer(historySizer); notebook->AddPage(history,"备份与恢复");

        auto *styles = new wxScrolledWindow(notebook); styles->SetScrollRate(0,12);
        auto *styleSizer = new wxBoxSizer(wxVERTICAL);
        styleList_ = new wxListBox(styles, wxID_ANY);
        styleSizer->Add(new wxStaticText(styles, wxID_ANY, "为不同语言的关键字、注释和字符串设置独立外观。"), 0, wxALL, 10);
        styleSizer->Add(new wxStaticText(styles,wxID_ANY,"全局覆盖：在下方选择 * → Global override 编辑覆盖值，再勾选要覆盖的属性。"),0,wxALL,10);
        for (const auto &entry : {std::tuple<const char *,const char *,bool EditorSettings::*>{
            "覆盖文字颜色","override_foreground",&EditorSettings::overrideForeground},
            {"覆盖背景颜色","override_background",&EditorSettings::overrideBackground},
            {"覆盖字体","override_font",&EditorSettings::overrideFont},
            {"覆盖字号","override_font_size",&EditorSettings::overrideFontSize},
            {"覆盖粗体","override_bold",&EditorSettings::overrideBold},
            {"覆盖斜体","override_italic",&EditorSettings::overrideItalic},
            {"覆盖下划线","override_underline",&EditorSettings::overrideUnderline}}) {
            auto *control = new wxCheckBox(styles,wxID_ANY,std::get<0>(entry));
            control->SetName(std::get<1>(entry)); control->SetValue(settings.*std::get<2>(entry));
            styleSizer->Add(control,0,wxLEFT|wxRIGHT|wxBOTTOM,10); viewChecks_.push_back({control,std::get<2>(entry)});
        }
        styleSizer->Add(styleList_, 1, wxEXPAND | wxLEFT | wxRIGHT, 10);
        auto *styleGrid = new wxFlexGridSizer(2, 8, 10); styleGrid->AddGrowableCol(1);
        auto styleAdd = [&](const wxString &label, wxWindow *control) {
            auto *text = new wxStaticText(styles,wxID_ANY,label); labels_[control] = text;
            styleGrid->Add(text, 0, wxALIGN_CENTER_VERTICAL);
            styleGrid->Add(control, 0, wxEXPAND);
        };
        lexer_ = new wxChoice(styles, wxID_ANY);
        for (const auto &name : availableLexerNames()) lexer_->Append(wxString::FromUTF8(name));
        for (const auto &name : {"*","c","java","cs","javascript.js","typescript","html","php","ini","fortran_free"})
            if (lexer_->FindString(name) == wxNOT_FOUND) lexer_->Append(name);
        lexer_->SetStringSelection("python"); styleAdd("语言", lexer_);
        styleNumber_ = new wxChoice(styles, wxID_ANY); renderStyleChoices(); styleAdd("文本类型", styleNumber_);
        lexer_->Bind(wxEVT_CHOICE,[this](wxCommandEvent &) { renderStyleChoices(); });
        fore_ = new wxColourPickerCtrl(styles, wxID_ANY, *wxBLUE); styleAdd("文字颜色", fore_);
        back_ = new wxColourPickerCtrl(styles, wxID_ANY, *wxWHITE); styleAdd("背景颜色", back_);
        customBack_ = new wxCheckBox(styles, wxID_ANY, "覆盖背景"); styleAdd("背景", customBack_);
        bold_ = new wxCheckBox(styles, wxID_ANY, "粗体"); styleAdd("字重", bold_);
        italic_ = new wxCheckBox(styles, wxID_ANY, "斜体"); styleAdd("字形", italic_);
        underline_ = new wxCheckBox(styles,wxID_ANY,"下划线"); styleAdd("装饰",underline_);
        inheritFontStyle_ = new wxCheckBox(styles,wxID_ANY,"继承默认字形"); styleAdd("字形继承",inheritFontStyle_);
        styleFont_ = new wxTextCtrl(styles,wxID_ANY); styleAdd("字体（留空继承）",styleFont_);
        styleSize_ = new wxSpinCtrl(styles,wxID_ANY); styleSize_->SetRange(0,200); styleAdd("字号（0 继承）",styleSize_);
        customFore_ = new wxCheckBox(styles,wxID_ANY,"覆盖文字颜色"); customFore_->SetValue(true); styleAdd("文字",customFore_);
        styleKeywords_ = new wxTextCtrl(styles,wxID_ANY); styleAdd("附加关键字",styleKeywords_);
        styleKeywordClass_ = new wxSpinCtrl(styles,wxID_ANY); styleKeywordClass_->SetRange(-1,16);
        styleKeywordClass_->SetValue(-1); styleAdd("关键字组（-1 不修改）",styleKeywordClass_);
        styleSizer->Add(styleGrid, 0, wxEXPAND | wxALL, 10);
        auto *styleButtons = new wxBoxSizer(wxHORIZONTAL);
        auto *update = new wxButton(styles, wxID_ANY, "添加 / 更新"), *remove = new wxButton(styles, wxID_ANY, "删除所选");
        styleButtons->Add(update); styleButtons->Add(remove, 0, wxLEFT, 8);
        styleSizer->Add(styleButtons, 0, wxALL, 10); styles->SetSizer(styleSizer);
        notebook->AddPage(styles, "语言样式");
        renderStyles();
        update->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) {
            const auto name = lexer_->GetStringSelection();
            if (name.empty() || styleNumber_->GetSelection() < 0) return;
            LanguageStyle value{std::string(name.utf8_string()),styleChoices_.at(styleNumber_->GetSelection()).style,colour(fore_->GetColour()),
                customBack_->GetValue() ? colour(back_->GetColour()) : -1,bold_->GetValue(),italic_->GetValue()};
            value.language = value.lexer == "*" ? "" : value.lexer;
            value.lexer = themeLexerForLanguage(value.lexer);
            value.name = styleChoices_.at(styleNumber_->GetSelection()).name;
            value.fontName = std::string(styleFont_->GetValue().utf8_string()); value.fontSize = styleSize_->GetValue();
            value.underline = underline_->GetValue(); value.inheritFontStyle = inheritFontStyle_->GetValue();
            value.colorStyle = (customFore_->GetValue() ? 1 : 0)|(customBack_->GetValue() ? 2 : 0);
            value.keywords = std::string(styleKeywords_->GetValue().utf8_string()); value.keywordClass = styleKeywordClass_->GetValue();
            auto it = std::find_if(settings_.styles.begin(),settings_.styles.end(),[&](const auto &s) {
                return s.lexer==value.lexer && s.language==value.language && s.style==value.style &&
                    (s.lexer != "*" || s.name == value.name); });
            if (it == settings_.styles.end()) settings_.styles.push_back(value); else *it = value;
            renderStyles();
        });
        remove->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) {
            const auto index = styleList_->GetSelection();
            if (index >= 0) { settings_.styles.erase(settings_.styles.begin()+index); renderStyles(); }
        });
        styleList_->Bind(wxEVT_LISTBOX, [this](wxCommandEvent &e) {
            const auto &s = settings_.styles.at(e.GetSelection());
            const auto language = s.language.empty() ? s.lexer : s.language;
            if (lexer_->FindString(wxString::FromUTF8(language)) == wxNOT_FOUND) lexer_->Append(wxString::FromUTF8(language));
            lexer_->SetStringSelection(wxString::FromUTF8(language)); renderStyleChoices();
            if (s.lexer == "*" && std::none_of(styleChoices_.begin(),styleChoices_.end(),[&](const auto &c) {
                return c.style == s.style && c.name == s.name; })) {
                styleChoices_.push_back({s.style,s.name,""}); styleNumber_->Append(wxString::FromUTF8(s.name));
            }
            for (size_t i = 0; i < styleChoices_.size(); ++i) if (styleChoices_[i].style == s.style &&
                (s.lexer != "*" || styleChoices_[i].name == s.name)) styleNumber_->SetSelection(static_cast<int>(i));
            fore_->SetColour(colour(s.foreground)); customBack_->SetValue(s.background >= 0);
            if (s.background >= 0) back_->SetColour(colour(s.background));
            bold_->SetValue(s.bold); italic_->SetValue(s.italic);
            underline_->SetValue(s.underline); inheritFontStyle_->SetValue(s.inheritFontStyle);
            styleFont_->SetValue(wxString::FromUTF8(s.fontName)); styleSize_->SetValue(std::max(0,s.fontSize));
            customFore_->SetValue(s.colorStyle&1); customBack_->SetValue((s.colorStyle&2) && s.background >= 0);
            styleKeywords_->SetValue(wxString::FromUTF8(s.keywords)); styleKeywordClass_->SetValue(s.keywordClass);
        });

        auto *keys = new wxPanel(notebook);
        auto *keySizer = new wxBoxSizer(wxVERTICAL);
        keyList_ = new wxListBox(keys,wxID_ANY); keyList_->SetName("shortcut_commands");
        keySizer->Add(keyList_,1,wxEXPAND | wxALL,10);
        key_ = new wxTextCtrl(keys,wxID_ANY); key_->SetName("shortcut_key");
        keySizer->Add(new wxStaticText(keys,wxID_ANY,"例如 Ctrl+Shift+K 或 F6；留空可禁用快捷键。"),0,wxLEFT | wxRIGHT,10);
        keySizer->Add(key_,0,wxEXPAND | wxALL,10);
        auto *keyButtons = new wxBoxSizer(wxHORIZONTAL);
        auto *assign = new wxButton(keys,wxID_ANY,"应用到所选命令"), *reset = new wxButton(keys,wxID_ANY,"恢复默认快捷键");
        assign->SetName("shortcut_apply");
        dialogLanguage_.label(assign,"ShortcutMapperSubDialg",5010);
        keyButtons->Add(assign); keyButtons->Add(reset,0,wxLEFT,8); keySizer->Add(keyButtons,0,wxALL,10);
        keys->SetSizer(keySizer); notebook->AddPage(keys,"快捷键"); renderKeys();
        keyList_->Bind(wxEVT_LISTBOX,[this](wxCommandEvent &e) { key_->SetValue(keyFor(commands_.at(e.GetSelection()))); });
        assign->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            const auto index = keyList_->GetSelection();
            if (index < 0) return;
            auto candidate = settings_;
            const auto key = key_->GetValue().Trim().Trim(false);
            const auto &command = commands_[index];
            ImportedShortcut *binding = command.importedIndex < candidate.importedShortcuts.size() ?
                &candidate.importedShortcuts[command.importedIndex] : nullptr;
            if (!binding) for (auto &b : candidate.importedShortcuts) if (b.command == command.id) { binding = &b; break; }
            if (binding) binding->keys = key.empty() ? std::vector<std::string>{} : std::vector<std::string>{std::string(key.utf8_string())};
            if (command.importedIndex == SIZE_MAX) candidate.shortcuts[command.id] = std::string(key.utf8_string());
            if (shortcutConflicts(commands_,candidate)) {
                wxMessageBox("快捷键无效或已被另一命令使用，请先清除冲突命令的绑定。","快捷键",wxOK|wxICON_INFORMATION,this); return;
            }
            settings_ = std::move(candidate); renderKeys(); keyList_->SetSelection(index);
        });
        reset->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { settings_.shortcuts.clear(); settings_.importedShortcuts.clear(); renderKeys(); });
        auto *limits = new wxScrolledWindow(notebook,wxID_ANY);
        limits->SetScrollRate(0,16);
        auto *limitSizer = new wxBoxSizer(wxVERTICAL);
        limitSizer->Add(new wxStaticText(limits,wxID_ANY,"各操作启动时使用当前限额；修改设置会用于下一次操作。"),0,wxALL,12);
        auto *limitGrid = new wxFlexGridSizer(2,8,12); limitGrid->AddGrowableCol(1);
        for (const auto &field : resourceLimitFields) {
            limitGrid->Add(new wxStaticText(limits,wxID_ANY,wxString::FromUTF8(field.label)),0,wxALIGN_CENTER_VERTICAL);
            auto *spin = new wxSpinCtrl(limits,wxID_ANY);
            spin->SetRange(field.minimum,field.maximum); spin->SetValue(settings.resources.*(field.member));
            limitGrid->Add(spin,1,wxEXPAND); limitControls_.push_back(spin);
        }
        limitSizer->Add(limitGrid,0,wxEXPAND|wxALL,12);
        auto *defaults = new wxButton(limits,wxID_ANY,"恢复默认资源限额");
        limitSizer->Add(defaults,0,wxALL,12);
        defaults->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            const ResourceLimits defaults;
            for (size_t n = 0;n < limitControls_.size();++n)
                limitControls_[n]->SetValue(defaults.*(resourceLimitFields[n].member));
        });
        limits->SetSizer(limitSizer); notebook->AddPage(limits,"资源限额");
        auto *lineActions = new wxPanel(notebook);
        auto *lineGrid = new wxFlexGridSizer(2,10,12); lineGrid->AddGrowableCol(1);
        auto lineAdd = [&](const wxString &label,wxWindow *control) {
            control->SetName(label); lineGrid->Add(new wxStaticText(lineActions,wxID_ANY,label),0,wxALIGN_CENTER_VERTICAL);
            lineGrid->Add(control,1,wxEXPAND);
        };
        sortLocale_ = new wxTextCtrl(lineActions,wxID_ANY,wxString::FromUTF8(settings.sortLocale));
        lineAdd("排序地区（留空使用系统地区）",sortLocale_);
        for (const auto &entry : {std::pair<const char *,bool EditorSettings::*>{"排序区分大小写",&EditorSettings::sortCaseSensitive},
            {"数字按数值排序",&EditorSettings::sortDigitsAsNumbers},{"忽略变音符号",&EditorSettings::sortIgnoreDiacritics},
            {"忽略标点符号",&EditorSettings::sortIgnoreSymbols},{"日期显示在时间之前",&EditorSettings::dateTimeReverseOrder}}) {
            auto *control = new wxCheckBox(lineActions,wxID_ANY,"启用"); control->SetValue(settings.*(entry.second));
            lineAdd(wxString::FromUTF8(entry.first),control); lineChecks_.push_back({control,entry.second});
        }
        dateTimeFormat_ = new wxTextCtrl(lineActions,wxID_ANY,wxString::FromUTF8(settings.dateTimeFormat));
        lineAdd("自定义日期格式",dateTimeFormat_);
        auto *lineSizer = new wxBoxSizer(wxVERTICAL); lineSizer->Add(lineGrid,0,wxEXPAND|wxALL,12);
        lineActions->SetSizer(lineSizer); notebook->AddPage(lineActions,"排序与日期");
        for (size_t n = 0;n < notebook->GetPageCount();++n)
            if (notebook->GetPageText(n) == initialPage) { notebook->SetSelection(n); break; }
        auto *root = new wxBoxSizer(wxVERTICAL);
        root->Add(notebook,1,wxEXPAND | wxALL,8);
        root->Add(CreateSeparatedButtonSizer(wxOK | wxCANCEL),0,wxEXPAND | wxALL,8);
        SetSizer(root); SetMinSize(wxSize(620,580)); CentreOnParent();
        bindDialogLanguage(notebook);
        dialogLanguage_.apply(this,settings_);
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &e) {
            if (validateSettings(result())) e.Skip();
            else wxMessageBox("请选择 6–72 pt 字体并检查样式配置。","设置",wxOK|wxICON_INFORMATION,this);
        },wxID_OK);
    }
    EditorSettings result() const {
        auto s = settings_;
        saveLanguagePreferences(s);
        const auto font = font_->GetSelectedFont();
        s.fontFace = std::string(font.GetFaceName().utf8_string()); s.fontSize = font.GetPointSize();
        s.fontWeight = std::clamp(font.GetNumericWeight(),100,800); s.italic = font.GetStyle() != wxFONTSTYLE_NORMAL;
        s.theme = std::string(theme_->GetStringSelection().utf8_string()); s.tabWidth = indent_->GetValue();
        s.useTabs = tabs_->GetValue(); s.defaultEol = eol_->GetSelection()-1;
        s.defaultEncoding = std::string(encoding_->GetStringSelection().utf8_string()); s.restoreSession = restore_->GetValue();
        s.defaultLanguage = defaultLanguage_->GetSelection(); s.maintainIndent = maintainIndent_->GetSelection();
        s.ansiEncoding = std::string(ansiEncoding_->GetStringSelection().utf8_string());
        s.markCaseSensitive = markCase_->GetValue(); s.markWholeWord = markWord_->GetValue();
        for (const auto &check : viewChecks_) s.*(check.second) = check.first->GetValue();
        for (const auto &number : viewNumbers_) s.*(number.second) = number.first->GetValue();
        for (const auto &choice : viewChoices_) s.*(choice.second) = choice.first->GetSelection();
        for (const auto &entry : extraTexts_) s.*(entry.second) = std::string(entry.first->GetValue().utf8_string());
        s.toolbarHidden.clear();
        for (unsigned n = 0;n < toolbarButtons_->GetCount();++n)
            if (!toolbarButtons_->IsChecked(n)) s.toolbarHidden.push_back(int(n));
        s.toolbarIconDirectory = std::string(toolbarIcons_->GetValue().utf8_string());
        s.sortLocale = std::string(sortLocale_->GetValue().utf8_string());
        s.dateTimeFormat = std::string(dateTimeFormat_->GetValue().utf8_string());
        for (const auto &check : lineChecks_) s.*(check.second) = check.first->GetValue();
        s.backupOnSave = backup_->GetValue(); s.recoveryVersions = recovery_->GetValue();
        s.backupMode = backupMode_->GetSelection(); s.backupOnSave = s.backupOnSave && s.backupMode != 0;
        s.backupUseDirectory = backupUseDirectory_->GetValue();
        s.backupDirectory = std::string(backupDirectory_->GetValue().utf8_string());
        s.historyVersions = versions_->GetValue(); s.historyDays = days_->GetValue(); s.historyMiB = historyMiB_->GetValue();
        s.completion.mode = completionMode_->GetSelection(); s.completion.triggerLength = completionTrigger_->GetValue();
        for (const auto &check : completionChecks_) s.completion.*(check.second) = check.first->GetValue();
        for (size_t n = 0;n < pairChecks_.size();++n) s.completion.pairs[n] = pairChecks_[n]->GetValue();
        for (size_t n = 0;n < customPairs_.size();++n)
            s.completion.customPairs[n] = {std::string(customPairs_[n].first->GetValue().utf8_string()),
                std::string(customPairs_[n].second->GetValue().utf8_string())};
        for (size_t n = 0;n < limitControls_.size();++n)
            s.resources.*(resourceLimitFields[n].member) = limitControls_[n]->GetValue();
        return s;
    }
private:
    DialogLanguage dialogLanguage_;
    std::map<wxWindow *,wxStaticText *> labels_;
    void bindDialogLanguage(wxNotebook *book) {
        dialogLanguage_.title(this,"Preference");
        for (const auto &entry : {std::pair<size_t,const char *>{0,"Preference/Global"},
            {1,"Preference/Scintillas2"},{2,"Preference/Highlighting"},{3,"Preference/Toolbar"},
            {4,"Preference/Tabbar"},{5,"Preference/Indentation"},{6,"Preference/AutoCompletion"},
            {7,"Preference/Backup"},{8,"StyleConfig"},{9,"ShortcutMapper"},{11,"Preference/MultiInstance"}})
            dialogLanguage_.page(book,entry.first,entry.second);
        const auto label = [&](wxWindow *control,const char *path,int id) {
            if (const auto found = labels_.find(control);found != labels_.end())
                dialogLanguage_.label(found->second,path,id);
        };
        label(indent_,"Preference/Indentation",6303);
        label(maintainIndent_,"Preference/Indentation",7161);
        label(languageTab_,"Preference/Indentation",6303);
        label(languageUseTabs_,"Preference/Indentation",6310);
        label(completionMode_,"Preference/AutoCompletion",6807);
        label(completionTrigger_,"Preference/AutoCompletion",6811);
        label(styleNumber_,"StyleConfig/SubDialog",2211);
        label(fore_,"StyleConfig/SubDialog",2206);
        label(back_,"StyleConfig/SubDialog",2207);
        label(styleFont_,"StyleConfig/SubDialog",2208);
        label(styleSize_,"StyleConfig/SubDialog",2209);
        label(styleKeywords_,"StyleConfig/SubDialog",2221);
        dialogLanguage_.label(restore_,"Preference/Backup",6309);
        dialogLanguage_.label(languageInherit_,"Preference/Indentation",6510);
        dialogLanguage_.label(languageBackspace_,"Preference/Indentation",6512);
        dialogLanguage_.label(backup_,"Preference/Backup",6801);
        dialogLanguage_.label(backupUseDirectory_,"Preference/Backup",6804);
        dialogLanguage_.label(bold_,"StyleConfig/SubDialog",2204);
        dialogLanguage_.label(italic_,"StyleConfig/SubDialog",2205);
        dialogLanguage_.label(underline_,"StyleConfig/SubDialog",2218);
        dialogLanguage_.label(markCase_,"Preference/Highlighting",6352);
        dialogLanguage_.label(markWord_,"Preference/Highlighting",6353);
        dialogLanguage_.choices(maintainIndent_,"Preference/Indentation",{7162,7164,7163});
        dialogLanguage_.choices(completionMode_,"Preference/AutoCompletion",{6816,6809,6810});
        dialogLanguage_.choices(backupMode_,"Preference/Backup",{6315,6316,6317});
        for (const auto &check : completionChecks_) {
            const int id = check.second == &CompletionSettings::ignoreNumbers ? 6824 :
                check.second == &CompletionSettings::callTips ? 6815 :
                check.second == &CompletionSettings::acceptEnter ? 6871 :
                check.second == &CompletionSettings::acceptTab ? 6870 :
                check.second == &CompletionSettings::tagClosing ? 6857 : -1;
            if (id >= 0) dialogLanguage_.label(check.first,"Preference/AutoCompletion",id);
        }
        const std::tuple<bool EditorSettings::*,const char *,int> checks[] = {
            {&EditorSettings::keepSessionAbsentFileEntries,"Backup",6825},
            {&EditorSettings::snapshotMode,"Backup",6818},
            {&EditorSettings::fileAutoReload,"MISC",6313},{&EditorSettings::fileReloadGoEnd,"MISC",6325},
            {&EditorSettings::saveAllConfirm,"MISC",6361},{&EditorSettings::documentSwitcher,"MISC",6114},
            {&EditorSettings::switcherMru,"MISC",6117},{&EditorSettings::detectEncoding,"MISC",6334},
            {&EditorSettings::recentFilesInSubMenu,"RecentFilesHistory",6424},
            {&EditorSettings::quitOnEmpty,"Tabbar",6121},{&EditorSettings::tabVertical,"Tabbar",6120},
            {&EditorSettings::tabMultiLine,"Tabbar",6119},{&EditorSettings::tabReduced,"Tabbar",6107},
            {&EditorSettings::tabInactiveButtons,"Tabbar",6111},{&EditorSettings::tabPinButton,"Tabbar",6115},
            {&EditorSettings::tabOnlyPinnedButton,"Tabbar",6135},{&EditorSettings::tabCloseButton,"Tabbar",6112},
            {&EditorSettings::tabDoubleClickClose,"Tabbar",6113},
            {&EditorSettings::disableSelectedTextDragDrop,"Scintillas",6266},
            {&EditorSettings::selectionSingleForeground,"Scintillas",6225},
            {&EditorSettings::virtualSpace,"Scintillas",6245},{&EditorSettings::scrollBeyondLastLine,"Scintillas",6236},
            {&EditorSettings::lineCopyWithoutSelection,"Scintillas",6214},
            {&EditorSettings::rightClickKeepsSelection,"Scintillas",6239},
            {&EditorSettings::multipleSelection,"Scintillas2",6522},
            {&EditorSettings::columnSelectionToMultiEdit,"Scintillas2",6523},
            {&EditorSettings::blockControlCharacterInput,"Scintillas2",6259},
            {&EditorSettings::nonPrintingCustomColour,"Scintillas2",6256},
            {&EditorSettings::nonPrintingIncludeControls,"Scintillas2",6258},
            {&EditorSettings::fillFindSelection,"Searching",6908},{&EditorSettings::fillFindCaret,"Searching",6909},
            {&EditorSettings::replaceStops,"Searching",6905},{&EditorSettings::incrementalAtTop,"Searching",6918},
            {&EditorSettings::monospacedFind,"Searching",6902},
            {&EditorSettings::findAlwaysVisible,"Searching",6903},
            {&EditorSettings::confirmReplaceAllOpen,"Searching",6904},
            {&EditorSettings::fillDirectoryFromActive,"Searching",6913},
            {&EditorSettings::finderOneEntryPerLine,"Searching",6906},
            {&EditorSettings::folderPreferDisk,"Searching",6917},
            {&EditorSettings::smartMatchCase,"Highlighting",6332},{&EditorSettings::smartWholeWord,"Highlighting",6338},
            {&EditorSettings::smartUseFind,"Highlighting",6339},{&EditorSettings::smartOtherView,"Highlighting",6340},
            {&EditorSettings::tagAttributes,"Highlighting",6328},{&EditorSettings::tagNonHtml,"Highlighting",6330},
            {&EditorSettings::wordCharsDefault,"Delimiter",6162}
        };
        for (const auto &check : viewChecks_) for (const auto &[member,path,id] : checks)
            if (check.second == member) dialogLanguage_.label(check.first,std::string("Preference/")+path,id);
        for (const auto &check : viewChecks_) {
            if (check.second == &EditorSettings::smartHighlight || check.second == &EditorSettings::tagHighlight) {
                const bool smart = check.second == &EditorSettings::smartHighlight;
                dialogLanguage_.label(check.first,"Preference/Highlighting",smart ? 6326 : 6327);
                label(check.first,"Preference/Highlighting",smart ? 6333 : 6329);
            }
        }
        for (const auto &number : viewNumbers_) {
            if (number.second == &EditorSettings::inSelectionThreshold) label(number.first,"Preference/Searching",6910);
            if (number.second == &EditorSettings::fillFindThreshold) label(number.first,"Preference/Searching",6916);
            if (number.second == &EditorSettings::recentFileCount) label(number.first,"Preference/RecentFilesHistory",6306);
            if (number.second == &EditorSettings::recentFileLength) label(number.first,"Preference/RecentFilesHistory",6427);
            if (number.second == &EditorSettings::caretWidth) label(number.first,"Preference/Scintillas",6217);
            if (number.second == &EditorSettings::caretBlink) label(number.first,"Preference/Scintillas",6219);
        }
        for (const auto &choice : viewChoices_) {
            if (choice.second == &EditorSettings::fileDetectionScope) {
                dialogLanguage_.combo(choice.first,"Preference/MISC",6347,{2,1,0});
                label(choice.first,"Preference/MISC",6312);
            }
            if (choice.second == &EditorSettings::currentLineMode)
                dialogLanguage_.choices(choice.first,"Preference/Scintillas",{6652,6653,6654});
            if (choice.second == &EditorSettings::wrapIndentMode)
                dialogLanguage_.choices(choice.first,"Preference/Scintillas",{6228,6229,6230});
            if (choice.second == &EditorSettings::foldMarkerStyle)
                dialogLanguage_.choices(choice.first,"Preference/MarginsBorderEdge",{6202,6203,6204,6205,6226});
        }
        if (auto *choice = dynamic_cast<wxChoice *>(FindWindowByName("character_non_printing_mode",this)))
            dialogLanguage_.choices(choice,"Preference/Scintillas2",{6254,6255});
        if (auto *button = FindWindow(wxID_CANCEL)) dialogLanguage_.label(button,"StyleConfig",2);
    }
    wxCheckListBox *toolbarButtons_ = nullptr;
    wxTextCtrl *toolbarIcons_ = nullptr;
    void renderToolbarSettings() {
        for (unsigned n = 0;n < toolbarButtons_->GetCount();++n)
            toolbarButtons_->Check(n,std::find(settings_.toolbarHidden.begin(),settings_.toolbarHidden.end(),int(n)) == settings_.toolbarHidden.end());
        toolbarIcons_->SetValue(wxString::FromUTF8(settings_.toolbarIconDirectory));
    }
    wxChoice *language_ = nullptr;
    wxCheckBox *languageInherit_ = nullptr,*languageUseTabs_ = nullptr,*languageBackspace_ = nullptr;
    wxSpinCtrl *languageTab_ = nullptr;
    wxTextCtrl *languageExtensions_ = nullptr;
    std::vector<std::string> languageNames_;
    int currentLanguage_ = -1;
    void enableLanguagePreferences() {
        const bool own = !languageInherit_->GetValue();
        languageTab_->Enable(own); languageUseTabs_->Enable(own); languageBackspace_->Enable(own);
    }
    void saveLanguagePreferences(EditorSettings &s) const {
        if (currentLanguage_ < 0) return;
        const auto &name = languageNames_[currentLanguage_];
        if (languageInherit_->GetValue()) s.languageIndent.erase(name);
        else s.languageIndent[name] = {languageTab_->GetValue(),languageUseTabs_->GetValue(),languageBackspace_->GetValue()};
        const auto value = std::string(languageExtensions_->GetValue().utf8_string());
        auto found = std::find_if(s.userLanguageExtensions.begin(),s.userLanguageExtensions.end(),
            [&](const auto &entry) { return entry.first == name; });
        if (found != s.userLanguageExtensions.end()) found->second = value;
        else if (!value.empty()) s.userLanguageExtensions.emplace_back(name,value);
    }
    void loadLanguagePreferences() {
        currentLanguage_ = language_->GetSelection();
        if (currentLanguage_ < 0) return;
        const auto &name = languageNames_[currentLanguage_];
        const auto found = settings_.languageIndent.find(name);
        const bool inherit = found == settings_.languageIndent.end() || !found->second.tabWidth;
        auto defaults = settings_; defaults.tabWidth = indent_->GetValue(); defaults.useTabs = tabs_->GetValue();
        for (const auto &check : viewChecks_) defaults.*(check.second) = check.first->GetValue();
        const auto indent = effectiveLanguageIndent(defaults,name);
        languageInherit_->SetValue(inherit); languageTab_->SetValue(indent.tabWidth);
        languageUseTabs_->SetValue(indent.useTabs); languageBackspace_->SetValue(indent.backspaceUnindent);
        languageExtensions_->Clear();
        for (const auto &entry : settings_.userLanguageExtensions)
            if (entry.first == name) languageExtensions_->SetValue(wxString::FromUTF8(entry.second));
        enableLanguagePreferences();
    }
    wxChoice *defaultLanguage_ = nullptr,*ansiEncoding_ = nullptr,*maintainIndent_ = nullptr;
    std::vector<std::pair<wxChoice *,int EditorSettings::*>> viewChoices_;
    std::vector<std::pair<wxCheckBox *,bool EditorSettings::*>> viewChecks_;
    std::vector<std::pair<wxSpinCtrl *,int EditorSettings::*>> viewNumbers_;
    std::vector<std::pair<wxTextCtrl *,std::string EditorSettings::*>> extraTexts_;
    std::vector<std::pair<wxColourPickerCtrl *,std::string>> characterColours_;
    wxTextCtrl *sortLocale_ = nullptr,*dateTimeFormat_ = nullptr;
    std::vector<std::pair<wxCheckBox *,bool EditorSettings::*>> lineChecks_;
    wxCheckBox *markCase_ = nullptr,*markWord_ = nullptr;
    EditorSettings settings_;
    std::vector<ShortcutCommand> commands_;
    std::vector<wxSpinCtrl *> limitControls_;
    wxChoice *completionMode_;
    wxSpinCtrl *completionTrigger_;
    std::vector<std::pair<wxCheckBox *,bool CompletionSettings::*>> completionChecks_;
    std::vector<wxCheckBox *> pairChecks_;
    std::vector<std::pair<wxTextCtrl *,wxTextCtrl *>> customPairs_;
    wxFontPickerCtrl *font_;
    wxChoice *theme_, *eol_, *encoding_;
    wxSpinCtrl *indent_;
    wxSpinCtrl *versions_, *days_, *historyMiB_;
    wxCheckBox *backup_, *recovery_;
    wxChoice *backupMode_;
    wxCheckBox *backupUseDirectory_;
    wxTextCtrl *backupDirectory_;
    wxChoice *lexer_, *styleNumber_;
    wxCheckBox *tabs_, *restore_, *customBack_, *bold_, *italic_;
    wxCheckBox *underline_, *inheritFontStyle_, *customFore_;
    wxTextCtrl *styleFont_, *styleKeywords_;
    wxSpinCtrl *styleSize_, *styleKeywordClass_;
    wxListBox *styleList_, *keyList_;
    wxTextCtrl *key_;
    wxColourPickerCtrl *fore_, *back_;
    std::vector<LexerStyleInfo> styleChoices_;
    static int colour(const wxColour &c) { return c.Red() | (c.Green()<<8) | (c.Blue()<<16); }
    static wxColour colour(int c) { return wxColour(c&255,(c>>8)&255,(c>>16)&255); }
    void renderStyles() {
        styleList_->Clear();
        for (const auto &s : settings_.styles) styleList_->Append(wxString::FromUTF8(s.language.empty() ? s.lexer : s.language)+
            wxString::Format(" · %d · ",s.style)+wxString::FromUTF8(s.name));
        for (const auto &[picker,name] : characterColours_) {
            int value = 0xc0c0c0;
            for (const auto &style : settings_.styles)
                if (style.lexer == "*" && style.name == name && style.foreground >= 0) value = style.foreground;
            picker->SetColour(colour(value));
        }
    }
    void renderStyleChoices() {
        styleChoices_ = lexerStyleChoices(themeLexerForLanguage(std::string(lexer_->GetStringSelection().utf8_string())));
        if (lexer_->GetStringSelection() == "*") styleChoices_ = {
            {0,"Global override",""},{32,"Default Style",""},{33,"Line number margin",""},{34,"Brace highlight style",""},
            {35,"Bad brace colour",""},{37,"Indent guideline style",""},{0,"Selected text colour",""},
            {0,"Caret colour",""},{0,"Current line background colour",""},{0,"Edge colour",""},
            {25,"Mark Style 1",""},{24,"Mark Style 2",""},{23,"Mark Style 3",""},{22,"Mark Style 4",""},
            {21,"Mark Style 5",""},{31,"Find Mark Style",""},{28,"Incremental highlight all",""},
            {0,"EOL custom color",""},{0,"Non-printing characters custom color",""}};
        styleNumber_->Clear();
        for (const auto &style : styleChoices_) styleNumber_->Append(wxString::FromUTF8(style.name));
        if (!styleChoices_.empty()) styleNumber_->SetSelection(0);
    }
    wxString keyFor(const ShortcutCommand &command) const {
        const auto keys = shortcutKeys(command,settings_);
        wxString text; for (const auto &key : keys) { if (!text.empty()) text += " / "; text += key; }
        return text;
    }
    void renderKeys() {
        keyList_->Clear();
        const auto *names = dialogTranslation(settings_,"ShortcutMapper/MainCommandNames");
        for (const auto &command : commands_) {
            auto label = command.label;
            if (names) for (const auto &[original,text] : names->items)
                if (nppCommandId(original) == command.id || (nppEditorMessage(original) &&
                        command.id == NppMenuMessageBase+original-42000)) {
                    if (!text.empty()) label = wxString::FromUTF8(text);
                    break;
                }
            keyList_->Append(label+"    "+keyFor(command));
        }
    }
};
