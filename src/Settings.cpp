#include "Settings.h"
#include "WorkflowFiles.h"
#include "Toolbar.h"
#include "NppImport.h"
#include "App.h"
#include "NativeLanguages.h"
#include "TextEncoding.h"
#include "AtomicFile.h"
#include "Scintilla.h"
#include "ILexer.h"
#include "Lexilla.h"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <set>
#include <map>
#include <algorithm>
#include <iterator>
#include <tuple>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include "LegacyLexerStyles.inc"

std::vector<LexerStyleInfo> lexerStyleChoices(const std::string &name) {
    auto *lexer = createLanguageLexer(name);
    if (!lexer) return {};
    std::vector<LexerStyleInfo> result;
    const int count = lexer->NamedStyles();
    for (int i = 0; i < count && i < 256; ++i) {
        const auto *description = lexer->DescriptionOfStyle(i);
        const auto *identifier = lexer->NameOfStyle(i);
        const auto *tags = lexer->TagsOfStyle(i);
        if (description && *description) result.push_back({i,description,tags ? tags : ""});
        else if (identifier && *identifier) result.push_back({i,identifier,tags ? tags : ""});
    }
    lexer->Release();
    if (result.empty()) {
        const auto fallback = legacyStyleDescriptors.find(name);
        if (fallback != legacyStyleDescriptors.end()) result = fallback->second;
    }
    return result;
}

bool validateSettings(const EditorSettings &s) {
    if (!validWorkflowExtension(s.sessionExtension) || !validWorkflowExtension(s.workspaceExtension)) return false;
    const auto &column = s.columnEditor;
    std::string columnChecked,columnError;
    if (column.format < 0 || column.format > 4 || column.leading < 0 || column.leading > 2 ||
        column.repeat < -1 || column.prefix.size() > 1024 ||
        column.prefix.find_first_of("\r\n\0",0,3) != std::string::npos ||
        !TextEncoding::encode(column.prefix,"UTF-8",columnChecked,columnError) || column.text.find_first_of("\r\n\0",0,3) != std::string::npos ||
        column.text.size() > ResourceLimits::mib(s.resources.sessionMetadataMiB) ||
        !TextEncoding::encode(column.text,"UTF-8",columnChecked,columnError)) return false;
    std::set<int> hidden;
    for (int index : s.toolbarHidden)
        if (index < 0 || size_t(index) >= originalToolbar().size() || !hidden.insert(index).second) return false;
    for (const auto &field : extendedIntegers)
        if (s.*(field.member) < field.minimum || s.*(field.member) > field.maximum) return false;
    for (const auto &field : extendedStrings) {
        const auto &value = s.*(field.member);
        std::string checked,error;
        if (value.find_first_of("\r\n\0",0,3) != std::string::npos ||
            value.size() > ResourceLimits::mib(s.resources.sessionMetadataMiB) ||
            !TextEncoding::encode(value,"UTF-8",checked,error)) return false;
    }
    if (!s.edgeColumns.empty()) {
        std::istringstream columns(s.edgeColumns);
        int column; while (columns >> column) if (column < 0) return false;
        if (!columns.eof()) return false;
    }
    uint64_t languageBytes = 0;
    for (const auto &[language,indent] : s.languageIndent) {
        if (languageChoiceForIdentity(language) < 0 || languagePreferenceIdentity(language) != language ||
            indent.tabWidth < 0 || indent.tabWidth > 256) return false;
        languageBytes += sizeof(indent)+language.size();
    }
    for (const auto *entries : {&s.defaultLanguageExtensions,&s.userLanguageExtensions}) {
        std::set<std::string> languages;
        for (const auto &[language,extensions] : *entries) {
            if (languageChoiceForIdentity(language) < 0 || languagePreferenceIdentity(language) != language ||
                !languages.insert(language).second || extensions.find_first_of("/\\*?;:\0",0,7) != std::string::npos) return false;
            languageBytes += sizeof(std::pair<std::string,std::string>)+language.size()+extensions.size();
        }
    }
    for (const auto &[language,definition] : s.languageDefinitions) {
        if (languageChoiceForIdentity(language) < 0 || languagePreferenceIdentity(language) != language) return false;
        languageBytes += sizeof(definition)+language.size();
        const auto validText = [&](const std::string &text) {
            std::string checked,error; languageBytes += text.size();
            return text.find('\0') == std::string::npos && TextEncoding::encode(text,"UTF-8",checked,error);
        };
        for (const auto &words : definition.keywords) if (!validText(words)) return false;
        for (const auto *text : {&definition.lineComment,&definition.blockOpen,&definition.blockClose})
            if (!validText(*text)) return false;
    }
    if (languageBytes > ResourceLimits::mib(s.resources.sessionMetadataMiB)) return false;
    if (s.changeHistory < 0 || s.changeHistory > 3) return false;
    if (s.backupMode < 0 || s.backupMode > 2 || s.backupDirectory.size() > 32768 ||
        s.backupDirectory.find_first_of("\r\n\0",0,3) != std::string::npos) return false;
    if (s.defaultLanguage < 0 || s.defaultLanguage >= languageChoiceCount ||
        s.caretWidth < 0 || s.caretWidth > 3 || s.caretBlink < 0 || s.caretBlink > 10000 ||
        s.wrapIndentMode < 0 || s.wrapIndentMode > 2 || s.currentLineMode < 0 || s.currentLineMode > 2 ||
        s.currentLineFrame < 1 || s.currentLineFrame > 6 || s.maintainIndent < 0 || s.maintainIndent > 2 ||
        s.snapshotIntervalMs < 1 || !TextEncoding::supported(s.ansiEncoding)) return false;
    if (s.paddingLeft < 0 || s.paddingLeft > 30 || s.paddingRight < 0 || s.paddingRight > 30 ||
        s.distractionFreeDivisor < 3 || s.distractionFreeDivisor > 9) return false;
    if (s.fontFace.size() > 200 || s.fontSize < 6 || s.fontSize > 72 || s.fontWeight < 100 ||
        s.fontWeight > 800 || s.tabWidth < 1 || s.tabWidth > 256 || s.defaultEol < -1 ||
        s.defaultEol > 2 || s.zoom < -10 || s.zoom > 100 ||
        !TextEncoding::supported(s.defaultEncoding) || s.shortcuts.size() > 1024 ||
        s.caretColour < -1 || s.caretColour > 0xFFFFFF ||
        s.selectionColour < -1 || s.selectionColour > 0xFFFFFF ||
        s.historyVersions < 1 || s.historyVersions > 100 || s.historyDays < 1 || s.historyDays > 3650 ||
        s.historyMiB < 64 || s.historyMiB > 4096 || !validateResourceLimits(s.resources))
        return false;
    if (s.sortLocale.size() > 200 || s.dateTimeFormat.size() > 4096 ||
        s.sortLocale.find('\0') != std::string::npos || s.dateTimeFormat.find('\0') != std::string::npos) return false;
    if (s.completion.mode < 0 || s.completion.mode > 2 ||
        s.completion.triggerLength < 1 || s.completion.triggerLength > 1000) return false;
    std::set<std::string> opening;
    for (const auto &pair : s.completion.customPairs) {
        if (pair.first.empty() && pair.second.empty()) continue;
        for (const auto &token : {pair.first,pair.second}) {
            std::string checked,error; size_t scalars = 0;
            for (unsigned char c : token) if ((c&0xc0) != 0x80) ++scalars;
            if (scalars != 1 || token.find_first_of("\t\r\n") != std::string::npos ||
                !TextEncoding::encode(token,"UTF-8",checked,error)) return false;
        }
        if (!opening.insert(pair.first).second) return false;
    }
    uint64_t styleBytes = 0;
    std::set<std::tuple<std::string,int,std::string>> keys;
    for (const auto &style : s.styles) {
        styleBytes += sizeof(style)+style.lexer.size()+style.language.size()+style.name.size()+
            style.fontName.size()+style.keywords.size();
        if (style.lexer.empty() || style.lexer.size() > 100 || style.style < 0 || style.style > 255 ||
            style.foreground < -1 || style.foreground > 0xFFFFFF || style.background < -1 || style.background > 0xFFFFFF ||
            style.fontSize < -1 || style.fontSize > 200 || style.colorStyle < 0 || style.colorStyle > 3 ||
            style.keywordClass < -1 || style.keywordClass > 16 ||
            style.lexer.find('\0') != std::string::npos || style.language.find('\0') != std::string::npos ||
            style.fontName.find('\0') != std::string::npos || style.keywords.find('\0') != std::string::npos ||
            !keys.emplace(style.language.empty() ? style.lexer : style.language,style.style,
                style.lexer == "*" ? style.name : std::string()).second)
            return false;
    }
    if (styleBytes > ResourceLimits::mib(s.resources.themeMiB)) return false;
    for (const auto &[id, shortcut] : s.shortcuts)
        if (id < 1 || id > CmdOriginalWindowTabLast || shortcut.size() > 80) return false;
    uint64_t used = 0;
    for (const auto &binding : s.importedShortcuts) {
        if ((bool(binding.command)+bool(binding.message)+!binding.macro.empty()+!binding.tool.empty()) != 1 ||
            binding.command < 0 || binding.command > CmdOriginalWindowTabLast ||
            (binding.message && !validImportedShortcutMessage(binding.message)) || binding.macro.size() > 200 ||
            binding.nth < -1 || binding.nth > 1 || (binding.nth >= 0 && !binding.command)) return false;
        if (binding.tool.find_first_of("\r\n\0",0,3) != std::string::npos) return false;
        used += sizeof(binding)+binding.macro.size()+binding.tool.size();
        for (const auto &key : binding.keys) {
            if (key.empty() || key.size() > 80 || key.find_first_of("\r\n\0",0,3) != std::string::npos) return false;
            used += sizeof(key)+key.size();
        }
    }
    auto menus = s.contextMenu;
    menus.insert(menus.end(),s.tabContextMenu.begin(),s.tabContextMenu.end());
    for (const auto &item : menus) {
        if (item.command < 0 || item.command > CmdOriginalWindowTabLast ||
            (bool(item.command)+bool(item.message)+!item.tool.empty()) > 1 ||
            (item.message && !validImportedShortcutMessage(item.message)) ||
            item.label.find('\0') != std::string::npos || item.folder.find('\0') != std::string::npos ||
            item.tool.find_first_of("\r\n\0",0,3) != std::string::npos) return false;
        used += sizeof(item)+item.label.size()+item.folder.size()+item.tool.size();
    }
    for (const auto *translations : {&s.menuTranslations,&s.commandTranslations})
        for (const auto &[id,text] : *translations) {
            std::string checked,error;
            if (id < 0 || text.find('\0') != std::string::npos ||
                !TextEncoding::encode(text,"UTF-8",checked,error)) return false;
            used += sizeof(id)+text.size();
        }
    for (const auto &[key,text] : s.submenuTranslations) {
        std::string checked,error;
        if (key.empty() || key.find_first_of("\r\n\0",0,3) != std::string::npos ||
            text.find('\0') != std::string::npos || !TextEncoding::encode(text,"UTF-8",checked,error)) return false;
        used += key.size()+text.size();
    }
    const auto translationText = [](const std::string &text) {
        std::string checked,error;
        return text.find('\0') == std::string::npos && TextEncoding::encode(text,"UTF-8",checked,error);
    };
    for (const auto &[path,dialog] : s.dialogTranslations) {
        if (path.empty() || path.find_first_of("\r\n\0",0,3) != std::string::npos ||
            path.front() == '/' || path.back() == '/' || path.find("//") != std::string::npos ||
            !translationText(path)) return false;
        used += path.size()+sizeof(dialog);
        for (const auto &[key,text] : dialog.attributes) {
            if (key.empty() || key.find_first_of("\r\n\0",0,3) != std::string::npos ||
                !translationText(key) || !translationText(text)) return false;
            used += key.size()+text.size();
        }
        for (const auto &[id,text] : dialog.items) {
            if (id < 0 || !translationText(text)) return false;
            used += sizeof(id)+text.size();
        }
        for (const auto &[id,options] : dialog.combos) {
            if (id < 0) return false;
            used += sizeof(id)+sizeof(options);
            for (const auto &text : options) {
                if (!translationText(text)) return false;
                used += sizeof(text)+text.size();
            }
        }
    }
    if (used > ResourceLimits::mib(s.resources.sessionMetadataMiB)) return false;
    return true;
}
// The legacy file format stores imported colours and extra lexer keywords together.
// Keep the file layout, language keywords and independent display preferences.
static void migrateLegacyAppearance(EditorSettings &s,bool imported) {
    s.overrideForeground = s.overrideBackground = s.overrideFont = s.overrideFontSize = false;
    s.overrideBold = s.overrideItalic = s.overrideUnderline = false;
    s.shortcuts.erase(CmdRetiredAppearanceSlot);
    s.commandTranslations.erase(CmdRetiredAppearanceSlot);
    const auto retired = [](const auto &entry) { return entry.command == CmdRetiredAppearanceSlot; };
    s.importedShortcuts.erase(std::remove_if(s.importedShortcuts.begin(),s.importedShortcuts.end(),retired),
        s.importedShortcuts.end());
    const auto cleanMenu = [&](auto &items,bool &custom) {
        const auto end = std::remove_if(items.begin(),items.end(),retired);
        if (end == items.end()) return;
        items.erase(end,items.end());
        if (std::none_of(items.begin(),items.end(),[](const auto &item) {
            return item.command || item.message || !item.tool.empty();
        })) custom = false;
    };
    cleanMenu(s.contextMenu,s.customContextMenu);
    cleanMenu(s.tabContextMenu,s.customTabContextMenu);
    if (imported) s.caretColour = s.selectionColour = -1;
    for (auto &style : s.styles) {
        if (!imported || style.lexer == "*" || style.keywords.empty()) continue;
        style.foreground = style.background = -1;
        style.colorStyle = 0;
        style.fontName.clear();
        style.fontSize = 0;
        style.bold = style.italic = style.underline = false;
        style.inheritFontStyle = true;
    }
    s.styles.erase(std::remove_if(s.styles.begin(),s.styles.end(),[imported](const LanguageStyle &style) {
        if (style.lexer != "*") return imported && style.keywords.empty();
        if (style.name == "EOL custom color" || style.name == "Non-printing characters custom color") return false;
        return imported || style.name == "Global override" || style.name == "Default Style" ||
            (style.name.empty() && style.style == STYLE_DEFAULT);
    }),s.styles.end());
}

bool loadSettings(const std::string &path, EditorSettings &settings,bool *zoomSyncPresent) {
    std::error_code ec;
    const auto bytes = std::filesystem::file_size(std::filesystem::u8path(path), ec);
    const auto maximum = std::find_if(std::begin(resourceLimitFields),std::end(resourceLimitFields),
        [](const auto &f) { return f.member == &ResourceLimits::sessionMetadataMiB; })->maximum;
    // The file supplies its resource budget, so bound the initial read by the
    // largest supported budget and verify the configured value after parsing it.
    const auto themeMaximum = std::find_if(std::begin(resourceLimitFields),std::end(resourceLimitFields),
        [](const auto &f) { return f.member == &ResourceLimits::themeMiB; })->maximum;
    if (ec || bytes > ResourceLimits::mib(maximum+themeMaximum)*2+2*1024*1024) return false;
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    std::string magic; std::getline(in, magic);
    EditorSettings s;
    // Keep the legacy field positions on disk so existing profiles remain readable.
    std::string oldPalette,oldImport;
    bool foundZoomSync = false;
    size_t count = 0;
    if ((magic != "NotepadSharpSettings1" && magic != "NotepadSharpSettings2" &&
         magic != "NotepadSharpSettings3" && magic != "NotepadSharpSettings4" && magic != "NotepadSharpSettings5") ||
        !(in >> std::quoted(s.fontFace) >> std::quoted(oldPalette) >> std::quoted(s.defaultEncoding)
          >> s.fontSize >> s.fontWeight >> s.tabWidth >> s.defaultEol >> s.zoom >> s.italic >> s.useTabs
          >> s.restoreSession >> s.autoComplete >> s.wrap >> s.lineNumbers >> s.whitespace >> s.eolVisible
          >> count) || count > bytes ||
          (oldPalette != "Light" && oldPalette != "Dark" && oldPalette != "Solarized")) return false;
    for (size_t i = 0; i < count; ++i) {
        LanguageStyle style;
        if (!(in >> std::quoted(style.lexer) >> style.style >> style.foreground >> style.background
              >> style.bold >> style.italic)) return false;
        if (magic == "NotepadSharpSettings5" &&
            !(in >> std::quoted(style.language) >> std::quoted(style.name) >> std::quoted(style.fontName) >>
                std::quoted(style.keywords) >> style.fontSize >> style.colorStyle >> style.keywordClass >>
                style.underline >> style.inheritFontStyle)) return false;
        s.styles.push_back(std::move(style));
    }
    if (!(in >> count) || count > 1024) return false;
    for (size_t i = 0; i < count; ++i) {
        int id; std::string shortcut;
        if (!(in >> id >> std::quoted(shortcut))) return false;
        // Language commands moved out of the recent-file range; preserve existing bindings.
        if (id >= 400 && id < 420) id += 1600;
        if (!s.shortcuts.emplace(id, shortcut).second) return false;
    }
    if (magic != "NotepadSharpSettings1" &&
        !(in >> s.backupOnSave >> s.recoveryVersions >> s.historyVersions >> s.historyDays >> s.historyMiB)) return false;
    if ((magic == "NotepadSharpSettings3" || magic == "NotepadSharpSettings4" || magic == "NotepadSharpSettings5") &&
        !(in >> std::quoted(oldImport) >> s.caretColour >> s.selectionColour)) return false;
    if (magic == "NotepadSharpSettings4" || magic == "NotepadSharpSettings5") {
        if (!(in >> count) || count < 31 || count > std::size(resourceLimitFields)) return false;
        std::set<std::string> seen;
        for (size_t n = 0;n < count;++n) {
            std::string name; int value = 0;
            if (!(in >> std::quoted(name) >> value) || !seen.insert(name).second) return false;
            const auto field = std::find_if(std::begin(resourceLimitFields),std::end(resourceLimitFields),
                [&](const ResourceLimitField &f) { return name == f.name; });
            if (field == std::end(resourceLimitFields)) return false;
            s.resources.*(field->member) = value;
        }
        for (size_t n = 0;n < 31;++n) if (!seen.count(resourceLimitFields[n].name)) return false;
    }
    in >> std::ws;
    if ((magic == "NotepadSharpSettings4" || magic == "NotepadSharpSettings5") && !in.eof()) {
        std::string feature;
        auto &c = s.completion;
        if (!(in >> feature) || feature != "Completion1" ||
            !(in >> c.mode >> c.triggerLength >> c.ignoreCase >> c.ignoreNumbers >> c.callTips >>
                c.acceptEnter >> c.acceptTab >> c.tagClosing)) return false;
        for (auto &pair : c.pairs) if (!(in >> pair)) return false;
        for (auto &pair : c.customPairs) if (!(in >> std::quoted(pair.first) >> std::quoted(pair.second))) return false;
        in >> std::ws;
        if (!in.eof()) {
            if (!(in >> feature >> count) || (feature != "ImportedConfiguration1" && feature != "ImportedConfiguration2" &&
                    feature != "ImportedConfiguration3") ||
                count > ResourceLimits::mib(s.resources.sessionMetadataMiB)/sizeof(ImportedShortcut)) return false;
            const bool tools = feature != "ImportedConfiguration1";
            const bool slots = feature == "ImportedConfiguration3";
            for (size_t n = 0;n < count;++n) {
                ImportedShortcut b; size_t keys;
                if (!(in >> b.command >> b.message >> std::quoted(b.macro)) ||
                    (tools && !(in >> std::quoted(b.tool))) || (slots && !(in >> b.nth)) || !(in >> keys) ||
                    keys > ResourceLimits::mib(s.resources.sessionMetadataMiB)/sizeof(std::string)) return false;
                for (size_t k = 0;k < keys;++k) {
                    std::string key; if (!(in >> std::quoted(key))) return false; b.keys.push_back(std::move(key));
                }
                s.importedShortcuts.push_back(std::move(b));
            }
            if (!(in >> s.customContextMenu >> count) ||
                count > ResourceLimits::mib(s.resources.sessionMetadataMiB)/sizeof(ContextMenuItem)) return false;
            for (size_t n = 0;n < count;++n) {
                ContextMenuItem item;
                if (!(in >> item.command >> item.message >> std::quoted(item.label) >> std::quoted(item.folder))) return false;
                if (tools && !(in >> std::quoted(item.tool))) return false;
                s.contextMenu.push_back(std::move(item));
            }
            in >> std::ws;
            if (!in.eof() && (!(in >> feature >> s.markCaseSensitive >> s.markWholeWord) || feature != "Marks1"))
                return false;
            in >> std::ws;
            if (!in.eof() && (!(in >> feature >> std::quoted(s.sortLocale) >> s.sortCaseSensitive >>
                s.sortDigitsAsNumbers >> s.sortIgnoreDiacritics >> s.sortIgnoreSymbols >>
                std::quoted(s.dateTimeFormat) >> s.dateTimeReverseOrder) || feature != "LineActions1")) return false;
            in >> std::ws;
            if (!in.eof() && (!(in >> feature >> s.indentGuides >> s.wrapSymbols >> s.paddingLeft >>
                s.paddingRight >> s.distractionFreeDivisor) || feature != "ViewPreferences1")) return false;
            in >> std::ws;
            if (!in.eof() && (!(in >> feature >> s.defaultLanguage >> s.caretWidth >> s.caretBlink >>
                s.wrapIndentMode >> s.currentLineMode >> s.currentLineFrame >> s.maintainIndent >>
                s.bookmarkMargin >> s.virtualSpace >> s.scrollBeyondLastLine >> s.multipleSelection >>
                s.lineCopyWithoutSelection >> s.backspaceUnindent >> s.toolbarVisible >> s.statusbarVisible >>
                s.tabbarVisible >> s.tabDrag >> s.tabCloseButton >> s.tabDoubleClickClose >> s.splitHorizontal >>
                s.detectEncoding >> s.openAnsiAsUtf8 >> s.fillFindSelection >> s.fillFindCaret >> s.replaceStops >>
                s.incrementalAtTop >> std::quoted(s.ansiEncoding)) ||
                (feature != "PortablePreferences1" && feature != "PortablePreferences2"))) return false;
            if (feature == "PortablePreferences2" && !(in >> s.snapshotMode >> s.snapshotIntervalMs)) return false;
            in >> std::ws;
            if (!in.eof() && (!(in >> feature >> s.backupMode >> s.backupUseDirectory >>
                std::quoted(s.backupDirectory)) || feature != "BackupPreferences1")) return false;
            in >> std::ws;
            if (!in.eof() && (!(in >> feature >> s.nonPrinting >> s.controlCharacters) || feature != "CharacterDisplay1")) return false;
            in >> std::ws;
            if (!in.eof() && (!(in >> feature >> s.documentSwitcher >> s.switcherMru) || feature != "DocumentSwitcher1")) return false;
            in >> std::ws;
            if (!in.eof() && (!(in >> feature >> s.changeHistory) || feature != "ChangeHistory1")) return false;
            in >> std::ws;
            if (!in.eof()) {
                if (!(in >> feature >> count) || feature != "LanguagePreferences1" || count > bytes) return false;
                s.languageIndent.clear();
                for (size_t n = 0;n < count;++n) {
                    std::string language; LanguageIndent indent;
                    if (!(in >> std::quoted(language) >> indent.tabWidth >> indent.useTabs >> indent.backspaceUnindent) ||
                        !s.languageIndent.emplace(language,indent).second) return false;
                }
                for (auto *entries : {&s.defaultLanguageExtensions,&s.userLanguageExtensions}) {
                    if (!(in >> count) || count > bytes) return false;
                    for (size_t n = 0;n < count;++n) {
                        std::string language,extensions;
                        if (!(in >> std::quoted(language) >> std::quoted(extensions))) return false;
                        entries->emplace_back(std::move(language),std::move(extensions));
                    }
                }
            }
        }
    }
    in >> std::ws;
    if (!in.eof()) {
        std::string feature;
        if (!(in >> feature) || feature != "ExtendedPreferences1") return false;
        std::set<std::string> keys;
        if (!(in >> count) || count > std::size(extendedBooleans)) return false;
        for (size_t n = 0;n < count;++n) {
            std::string key; bool value;
            if (!(in >> std::quoted(key) >> value) || !keys.insert(key).second) return false;
            const auto it = std::find_if(std::begin(extendedBooleans),std::end(extendedBooleans),
                [&](const auto &f) { return key == f.key; });
            if (it == std::end(extendedBooleans)) return false;
            s.*(it->member) = value;
            if (key == "zoomSync") foundZoomSync = true;
        }
        if (!(in >> count) || count > std::size(extendedIntegers)) return false;
        for (size_t n = 0;n < count;++n) {
            std::string key; int value;
            if (!(in >> std::quoted(key) >> value) || !keys.insert(key).second) return false;
            const auto it = std::find_if(std::begin(extendedIntegers),std::end(extendedIntegers),
                [&](const auto &f) { return key == f.key; });
            if (it == std::end(extendedIntegers)) return false;
            s.*(it->member) = value;
        }
        if (!(in >> count) || count > std::size(extendedStrings)) return false;
        for (size_t n = 0;n < count;++n) {
            std::string key,value;
            if (!(in >> std::quoted(key) >> std::quoted(value)) || !keys.insert(key).second) return false;
            const auto it = std::find_if(std::begin(extendedStrings),std::end(extendedStrings),
                [&](const auto &f) { return key == f.key; });
            if (it == std::end(extendedStrings)) return false;
            s.*(it->member) = std::move(value);
        }
        for (auto *translations : {&s.menuTranslations,&s.commandTranslations}) {
            if (!(in >> count) || count > bytes) return false;
            for (size_t n = 0;n < count;++n) {
                int id; std::string text;
                if (!(in >> id >> std::quoted(text)) || !translations->emplace(id,std::move(text)).second) return false;
            }
        }
        if (!(in >> count) || count > bytes) return false;
        for (size_t n = 0;n < count;++n) {
            ContextMenuItem item;
            if (!(in >> item.command >> item.message >> std::quoted(item.label) >> std::quoted(item.folder) >>
                  std::quoted(item.tool))) return false;
            s.tabContextMenu.push_back(std::move(item));
        }
    }
    in >> std::ws;
    if (!in.eof()) {
        std::string feature;
        if (!(in >> feature >> count) || feature != "ToolbarPreferences1" || count > originalToolbar().size()) return false;
        for (size_t n = 0;n < count;++n) {
            int index; if (!(in >> index)) return false;
            s.toolbarHidden.push_back(index);
        }
        in >> std::ws;
    }
    if (!in.eof()) {
        std::string feature;
        if (!(in >> feature >> count) || feature != "SubmenuTranslations1" || count > bytes) return false;
        for (size_t n = 0;n < count;++n) {
            std::string key,text;
            if (!(in >> std::quoted(key) >> std::quoted(text)) ||
                !s.submenuTranslations.emplace(std::move(key),std::move(text)).second) return false;
        }
        in >> std::ws;
    }
    if (!in.eof()) {
        std::string feature;
        if (!(in >> feature >> count) || (feature != "LanguageDefinitions1" && feature != "LanguageDefinitions2") || count > bytes) return false;
        for (size_t n = 0;n < count;++n) {
            std::string language; LanguageDefinition definition;
            if (!(in >> std::quoted(language) >> std::quoted(definition.lineComment) >>
                std::quoted(definition.blockOpen) >> std::quoted(definition.blockClose))) return false;
            for (int group = 0;group < (feature == "LanguageDefinitions1" ? 9 : 17);++group)
                if (!(in >> std::quoted(definition.keywords[group]))) return false;
            if (!s.languageDefinitions.emplace(std::move(language),std::move(definition)).second) return false;
        }
        in >> std::ws;
    }
    if (!in.eof()) {
        std::string feature;
        if (!(in >> feature >> count) || feature != "DialogTranslations1" || count > bytes) return false;
        for (size_t n = 0;n < count;++n) {
            std::string path;
            if (!(in >> std::quoted(path)) || !s.dialogTranslations.emplace(path,DialogTranslation{}).second) return false;
            auto &dialog = s.dialogTranslations.at(path);
            size_t entries = 0;
            if (!(in >> entries) || entries > bytes) return false;
            for (size_t i = 0;i < entries;++i) {
                std::string key,text;
                if (!(in >> std::quoted(key) >> std::quoted(text)) ||
                    !dialog.attributes.emplace(std::move(key),std::move(text)).second) return false;
            }
            if (!(in >> entries) || entries > bytes) return false;
            for (size_t i = 0;i < entries;++i) {
                int id; std::string text;
                if (!(in >> id >> std::quoted(text)) || !dialog.items.emplace(id,std::move(text)).second) return false;
            }
            if (!(in >> entries) || entries > bytes) return false;
            for (size_t i = 0;i < entries;++i) {
                int id; size_t options;
                if (!(in >> id >> options) || options > bytes ||
                    !dialog.combos.emplace(id,std::vector<std::string>{}).second) return false;
                auto &values = dialog.combos.at(id);
                for (size_t j = 0;j < options;++j) {
                    std::string text;
                    if (!(in >> std::quoted(text))) return false;
                    values.push_back(std::move(text));
                }
            }
        }
        in >> std::ws;
    }
    if (!in.eof()) {
        std::string feature;
        auto &column = s.columnEditor;
        if (!(in >> feature >> column.numbers >> std::quoted(column.text) >> column.initial >>
            column.increase >> column.repeat >> column.format >> column.leading) ||
            (feature != "ColumnEditor1" && feature != "ColumnEditor2")) return false;
        if (feature == "ColumnEditor2" && !(in >> std::quoted(column.prefix))) return false;
        in >> std::ws;
    }
    if (!in.eof() || !validateSettings(s) ||
        bytes > ResourceLimits::mib(s.resources.sessionMetadataMiB+s.resources.themeMiB)*2+2*1024*1024) return false;
    if (oldImport.size() > 200) return false;
    migrateLegacyAppearance(s,!oldImport.empty());
    settings = std::move(s);
    if (zoomSyncPresent) *zoomSyncPresent = foundZoomSync;
    return true;
}
bool serializeSettings(const EditorSettings &s,std::string &bytes) {
    if (!validateSettings(s)) return false;
    std::ostringstream out;
    out << "NotepadSharpSettings5\n" << std::quoted(s.fontFace) << ' ' << std::quoted("Light") << ' '
        << std::quoted(s.defaultEncoding) << ' ' << s.fontSize << ' ' << s.fontWeight << ' ' << s.tabWidth
        << ' ' << s.defaultEol << ' ' << s.zoom << ' ' << s.italic << ' ' << s.useTabs
        << ' ' << s.restoreSession << ' ' << s.autoComplete << ' ' << s.wrap << ' ' << s.lineNumbers
        << ' ' << s.whitespace << ' ' << s.eolVisible << '\n' << s.styles.size() << '\n';
    for (const auto &style : s.styles)
        out << std::quoted(style.lexer) << ' ' << style.style << ' ' << style.foreground << ' '
            << style.background << ' ' << style.bold << ' ' << style.italic << ' ' <<
            std::quoted(style.language) << ' ' << std::quoted(style.name) << ' ' << std::quoted(style.fontName) << ' ' <<
            std::quoted(style.keywords) << ' ' << style.fontSize << ' ' << style.colorStyle << ' ' << style.keywordClass <<
            ' ' << style.underline << ' ' << style.inheritFontStyle << '\n';
    out << s.shortcuts.size() << '\n';
    for (const auto &[id, shortcut] : s.shortcuts) out << id << ' ' << std::quoted(shortcut) << '\n';
    out << s.backupOnSave << ' ' << s.recoveryVersions << ' ' << s.historyVersions << ' '
        << s.historyDays << ' ' << s.historyMiB << '\n';
    out << std::quoted("") << ' ' << s.caretColour << ' ' << s.selectionColour << '\n';
    out << std::size(resourceLimitFields) << '\n';
    for (const auto &field : resourceLimitFields)
        out << std::quoted(field.name) << ' ' << s.resources.*(field.member) << '\n';
    const auto &c = s.completion;
    out << "Completion1 " << c.mode << ' ' << c.triggerLength << ' ' << c.ignoreCase << ' ' << c.ignoreNumbers << ' ' <<
        c.callTips << ' ' << c.acceptEnter << ' ' << c.acceptTab << ' ' << c.tagClosing;
    for (bool pair : c.pairs) out << ' ' << pair;
    for (const auto &pair : c.customPairs) out << ' ' << std::quoted(pair.first) << ' ' << std::quoted(pair.second);
    out << '\n';
    out << "ImportedConfiguration3 " << s.importedShortcuts.size() << '\n';
    for (const auto &b : s.importedShortcuts) {
        out << b.command << ' ' << b.message << ' ' << std::quoted(b.macro) << ' ' << std::quoted(b.tool) << ' ' <<
            b.nth << ' ' << b.keys.size();
        for (const auto &key : b.keys) out << ' ' << std::quoted(key);
        out << '\n';
    }
    out << s.customContextMenu << ' ' << s.contextMenu.size() << '\n';
    for (const auto &item : s.contextMenu)
        out << item.command << ' ' << item.message << ' ' << std::quoted(item.label) << ' ' << std::quoted(item.folder) << ' '
            << std::quoted(item.tool) << '\n';
    out << "Marks1 " << s.markCaseSensitive << ' ' << s.markWholeWord << '\n';
    out << "LineActions1 " << std::quoted(s.sortLocale) << ' ' << s.sortCaseSensitive << ' ' <<
        s.sortDigitsAsNumbers << ' ' << s.sortIgnoreDiacritics << ' ' << s.sortIgnoreSymbols << ' ' <<
        std::quoted(s.dateTimeFormat) << ' ' << s.dateTimeReverseOrder << '\n';
    out << "ViewPreferences1 " << s.indentGuides << ' ' << s.wrapSymbols << ' ' << s.paddingLeft << ' ' <<
        s.paddingRight << ' ' << s.distractionFreeDivisor << '\n';
    out << "PortablePreferences2 " << s.defaultLanguage << ' ' << s.caretWidth << ' ' << s.caretBlink << ' ' <<
        s.wrapIndentMode << ' ' << s.currentLineMode << ' ' << s.currentLineFrame << ' ' << s.maintainIndent << ' ' <<
        s.bookmarkMargin << ' ' << s.virtualSpace << ' ' << s.scrollBeyondLastLine << ' ' << s.multipleSelection << ' ' <<
        s.lineCopyWithoutSelection << ' ' << s.backspaceUnindent << ' ' << s.toolbarVisible << ' ' << s.statusbarVisible << ' ' <<
        s.tabbarVisible << ' ' << s.tabDrag << ' ' << s.tabCloseButton << ' ' << s.tabDoubleClickClose << ' ' <<
        s.splitHorizontal << ' ' << s.detectEncoding << ' ' << s.openAnsiAsUtf8 << ' ' << s.fillFindSelection << ' ' <<
        s.fillFindCaret << ' ' << s.replaceStops << ' ' << s.incrementalAtTop << ' ' << std::quoted(s.ansiEncoding) << ' ' <<
        s.snapshotMode << ' ' << s.snapshotIntervalMs << '\n';
    out << "BackupPreferences1 " << s.backupMode << ' ' << s.backupUseDirectory << ' ' <<
        std::quoted(s.backupDirectory) << '\n';
    out << "CharacterDisplay1 " << s.nonPrinting << ' ' << s.controlCharacters << '\n';
    out << "DocumentSwitcher1 " << s.documentSwitcher << ' ' << s.switcherMru << '\n';
    out << "ChangeHistory1 " << s.changeHistory << '\n';
    out << "LanguagePreferences1 " << s.languageIndent.size() << '\n';
    for (const auto &[language,indent] : s.languageIndent)
        out << std::quoted(language) << ' ' << indent.tabWidth << ' ' << indent.useTabs << ' ' << indent.backspaceUnindent << '\n';
    for (const auto *entries : {&s.defaultLanguageExtensions,&s.userLanguageExtensions}) {
        out << entries->size() << '\n';
        for (const auto &[language,extensions] : *entries)
            out << std::quoted(language) << ' ' << std::quoted(extensions) << '\n';
    }
    out << "ExtendedPreferences1\n" << std::size(extendedBooleans) << '\n';
    for (const auto &f : extendedBooleans) out << std::quoted(f.key) << ' ' << s.*(f.member) << '\n';
    out << std::size(extendedIntegers) << '\n';
    for (const auto &f : extendedIntegers) out << std::quoted(f.key) << ' ' << s.*(f.member) << '\n';
    out << std::size(extendedStrings) << '\n';
    for (const auto &f : extendedStrings) out << std::quoted(f.key) << ' ' << std::quoted(s.*(f.member)) << '\n';
    for (const auto *translations : {&s.menuTranslations,&s.commandTranslations}) {
        out << translations->size() << '\n';
        for (const auto &[id,text] : *translations) out << id << ' ' << std::quoted(text) << '\n';
    }
    out << s.tabContextMenu.size() << '\n';
    for (const auto &item : s.tabContextMenu)
        out << item.command << ' ' << item.message << ' ' << std::quoted(item.label) << ' ' << std::quoted(item.folder) << ' '
            << std::quoted(item.tool) << '\n';
    out << "ToolbarPreferences1\n" << s.toolbarHidden.size() << '\n';
    for (int index : s.toolbarHidden) out << index << '\n';
    out << "SubmenuTranslations1\n" << s.submenuTranslations.size() << '\n';
    for (const auto &[key,text] : s.submenuTranslations) out << std::quoted(key) << ' ' << std::quoted(text) << '\n';
    out << "LanguageDefinitions2\n" << s.languageDefinitions.size() << '\n';
    for (const auto &[language,definition] : s.languageDefinitions) {
        out << std::quoted(language) << ' ' << std::quoted(definition.lineComment) << ' ' <<
            std::quoted(definition.blockOpen) << ' ' << std::quoted(definition.blockClose);
        for (const auto &words : definition.keywords) out << ' ' << std::quoted(words);
        out << '\n';
    }
    out << "DialogTranslations1\n" << s.dialogTranslations.size() << '\n';
    for (const auto &[path,dialog] : s.dialogTranslations) {
        out << std::quoted(path) << '\n' << dialog.attributes.size() << '\n';
        for (const auto &[key,text] : dialog.attributes) out << std::quoted(key) << ' ' << std::quoted(text) << '\n';
        out << dialog.items.size() << '\n';
        for (const auto &[id,text] : dialog.items) out << id << ' ' << std::quoted(text) << '\n';
        out << dialog.combos.size() << '\n';
        for (const auto &[id,options] : dialog.combos) {
            out << id << ' ' << options.size() << '\n';
            for (const auto &text : options) out << std::quoted(text) << '\n';
        }
    }
    const auto &column = s.columnEditor;
    out << (column.prefix.empty() ? "ColumnEditor1 " : "ColumnEditor2 ") << column.numbers << ' ' << std::quoted(column.text) << ' ' <<
        column.initial << ' ' << column.increase << ' ' << column.repeat << ' ' <<
        column.format << ' ' << column.leading;
    if (!column.prefix.empty()) out << ' ' << std::quoted(column.prefix);
    out << '\n';
    bytes = out.str(); return true;
}
bool saveSettings(const std::string &path,const EditorSettings &s) {
    std::string bytes,error;
    if (path.empty() || !serializeSettings(s,bytes)) return false;
    const auto target = std::filesystem::u8path(path);
    std::error_code ec;
    if (!target.parent_path().empty()) std::filesystem::create_directories(target.parent_path(),ec);
    return !ec && writeFileAtomic(path,bytes,error);
}
