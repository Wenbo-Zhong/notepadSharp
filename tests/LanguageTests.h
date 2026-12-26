#pragma once
#include "Lexilla.h"
#include "SciLexer.h"
#include "NativeLanguages.h"
#include "UdlTests.h"
inline void runLanguageTests(const std::filesystem::path &temp) {
    std::string bytes,error,text,encoding;
    const auto detected = TextEncoding::detect(std::string("\xd6\xd0\xce\xc4",4));
    require(detected.uncertain && !detected.encoding.empty(),"short legacy text is explicitly uncertain");
    require(TextEncoding::decode(std::string("\x80",1),text,encoding,error) && !text.empty(),
        "unrecognized legacy bytes retain reversible decoding");
    const std::string chinese = "中华人民共和国的中文编码检测，测试文件内容和数据。\n"
        "我们需要准确读取文字，保留标点符号，并提供手动选择编码的功能。\n";
    for (const auto &codec : {"GB18030","Big5","Shift_JIS","EUC-KR"}) {
        const std::string sample = std::string(codec) == "Big5" ?
            "這是繁體中文編碼測試，讀取檔案內容及文字資料，保留標點符號與原始文字。\n"
            "我們提供編輯器的搜尋功能，使用者可以選擇編碼並儲存檔案。\n" :
            std::string(codec) == "Shift_JIS" ?
            "これは日本語の文字コードを検出するための文章です。ファイルの内容を正しく読み込んでください。\n"
            "日本語の文字と記号を保存して、検索と編集の機能を利用します。\n" :
            std::string(codec) == "EUC-KR" ?
            "이것은 한국어 문자 인코딩을 확인하기 위한 문서입니다. 파일의 내용을 정확하게 읽고 저장합니다.\n"
            "사용자는 검색 기능을 이용하고 문자를 수정할 수 있습니다.\n" : chinese;
        require(TextEncoding::encode(sample,codec,bytes,error),"generate legacy detection language fixture");
        const auto d = TextEncoding::detect(bytes);
        require(d.uncertain && !d.candidates.empty(),"legacy detector exposes scored candidates");
        require(TextEncoding::decode(bytes,text,encoding,error) && text == sample,
            (std::string("legacy detector reads realistic ")+codec+" text").c_str());
    }
    for (const auto &codec : {"UTF-16 LE","UTF-16 BE","UTF-32 LE","UTF-32 BE"}) {
        require(TextEncoding::encode("ASCII lines\nmore text\n",codec,bytes,error),"encode BOMless fixture");
        bytes.erase(0,std::string(codec).compare(0,6,"UTF-16") == 0 ? 2 : 4);
        require(TextEncoding::decode(bytes,text,encoding,error) && text == "ASCII lines\nmore text\n",
            "BOMless Unicode detection");
        std::string saved;
        require(encoding.find("(no BOM)") != std::string::npos && TextEncoding::encode(text,encoding,saved,error) && saved == bytes,
            "BOMless Unicode save preserves absence of BOM");
    }
    TestHost h; App a(h); h.observer = &a; a.start();
    std::set<std::string> entries;
    for (int i = 1; i < languageChoiceCount; ++i) {
        a.onCommand(static_cast<Command>(CmdLanguageBase+i));
        char name[128]{};
        h.sci(SCI_GETLEXERLANGUAGE,sizeof(name),reinterpret_cast<intptr_t>(name));
        require(*name && std::string(name) != "text","every language command selects a real lexer");
        entries.insert(name);
    }
    for (const auto &name : availableLexerNames()) {
        auto *lexer = createLanguageLexer(name);
        require(lexer != nullptr,(std::string("listed language has a lexer factory: ")+name).c_str());
        const std::string runtimeName = lexer ? lexer->GetName() : "";
        if (lexer) lexer->Release();
        require(entries.count(runtimeName) != 0,(std::string("language menu contains shipped lexer ")+name).c_str());
        if (name != "null" && name != "indent")
            require(!lexerStyleChoices(name).empty(),(std::string("named or official legacy styles for ")+name).c_str());
    }
    const int ruby = [&]() { for (int i = 0; i < languageChoiceCount; ++i) if (std::string(languageChoices[i].label) == "Ruby") return i; return -1; }();
    a.onCommand(static_cast<Command>(CmdLanguageBase+ruby)); h.text("if true\n  puts \"hello\" # comment\nend\n"); h.sci(SCI_COLOURISE,0,-1);
    require(h.sci(SCI_GETSTYLEAT,0) == 5 && h.sci(SCI_STYLEGETFORE,5) != h.sci(SCI_STYLEGETFORE,0),
        "Ruby defaults tokenize and colour keywords");
    {
        TestHost vocabulary; App defaults(vocabulary); vocabulary.observer = &defaults; defaults.start();
        for (const auto &[name,source,style] : std::vector<std::tuple<std::string,std::string,int>>{
            {"default-vocabulary.adb","procedure Example is\nbegin\nnull;\nend Example;\n",SCE_ADA_WORD},
            {"default-vocabulary.au3","MsgBox(0, \"Title\", \"Text\")\n",SCE_AU3_FUNCTION},
            {"default-vocabulary.d","module example;\n",SCE_D_WORD},
            {"default-vocabulary.nsi","DetailPrint \"text\"\n",SCE_NSIS_FUNCTION}}) {
            const auto path = (temp/name).u8string();
            require(writeFileAtomic(path,source,error),"write independent language vocabulary fixture");
            defaults.openPath(path); vocabulary.sci(SCI_COLOURISE,0,-1);
            require(vocabulary.sci(SCI_GETSTYLEAT,0) == style,
                (std::string("original default vocabulary styles real editor: ")+name).c_str());
        }
    }
    auto settings = a.settings();
    settings.caretColour = 0xefcdab; settings.selectionColour = 0x222120;
    LanguageStyle rubyKeyword{"ruby",5,0x33aaee,0x121110,true,true};
    rubyKeyword.language = "ruby"; rubyKeyword.name = "KEYWORD";
    LanguageStyle margin{"*",STYLE_LINENUMBER,0x888888,0x171615}; margin.name = "Line number margin";
    settings.styles = {rubyKeyword,margin};
    require(a.setSettings(settings) && h.sci(SCI_STYLEGETFORE,5) == 0x33aaee &&
        h.sci(SCI_STYLEGETBACK,5) == 0x121110 && h.sci(SCI_STYLEGETBACK,33) == 0x171615 &&
        h.sci(SCI_STYLEGETITALIC,5) && h.sci(SCI_GETCARETFORE) == 0xefcdab,
        "independent colours and language font settings reach Scintilla");
    const auto saved = (temp/"settings3").u8string();
    EditorSettings restored;
    require(saveSettings(saved,settings) && loadSettings(saved,restored) &&
        restored.selectionColour == settings.selectionColour && restored.caretColour == settings.caretColour &&
        restored.styles.size() == 2 && restored.styles[0].foreground == rubyKeyword.foreground &&
        restored.styles[1].background == margin.background,"manual editor colours survive restart");
    auto legacy = settings;
    legacy.overrideForeground = true;
    legacy.shortcuts[CmdRetiredAppearanceSlot] = "Ctrl+Shift+K";
    legacy.commandTranslations[CmdRetiredAppearanceSlot] = "Legacy";
    legacy.importedShortcuts = {{CmdRetiredAppearanceSlot},{CmdSave}};
    legacy.customContextMenu = legacy.customTabContextMenu = true;
    legacy.contextMenu = {{CmdRetiredAppearanceSlot},{CmdCopy}};
    legacy.tabContextMenu = {{CmdRetiredAppearanceSlot}};
    legacy.styles[0].keywords = "extraWord"; legacy.styles[0].keywordClass = 0;
    legacy.styles[0].fontName = "Menlo"; legacy.styles[0].fontSize = 20;
    legacy.styles.push_back({"ruby",6,0x334455,0x445566});
    LanguageStyle eol{"*",0,0x654321}; eol.name = "EOL custom color";
    legacy.styles.push_back(eol);
    std::string legacyBytes;
    require(serializeSettings(legacy,legacyBytes),"serialize the compatibility layout");
    const auto baseSlot = legacyBytes.find(" \"Light\" ");
    const auto nameSlot = legacyBytes.find("\n\"\" "+std::to_string(legacy.caretColour)+" "+std::to_string(legacy.selectionColour)+"\n");
    require(baseSlot != std::string::npos && nameSlot != std::string::npos && baseSlot < nameSlot,
        "new settings write the two neutral legacy appearance slots");
    legacyBytes.replace(nameSlot+1,2,"\"legacy\"");
    legacyBytes.replace(baseSlot+1,7,"\"Dark\"");
    require(writeFileAtomic(saved,legacyBytes,error) && loadSettings(saved,restored) &&
        !restored.overrideForeground && restored.caretColour == -1 &&
        restored.selectionColour == -1 && restored.styles.size() == 2 &&
        restored.styles[0].keywords == "extraWord" && restored.styles[0].keywordClass == 0 &&
        restored.styles[0].colorStyle == 0 && restored.styles[0].inheritFontStyle &&
        restored.styles[0].fontName.empty() && restored.styles[0].fontSize == 0 &&
        restored.styles[1].name == eol.name && restored.styles[1].foreground == eol.foreground,
        "legacy theme migration keeps language keywords and independent character colours");
    require(!restored.shortcuts.count(CmdRetiredAppearanceSlot) && !restored.commandTranslations.count(CmdRetiredAppearanceSlot) &&
        restored.importedShortcuts.size() == 1 && restored.importedShortcuts[0].command == CmdSave &&
        restored.customContextMenu && restored.contextMenu.size() == 1 && restored.contextMenu[0].command == CmdCopy &&
        !restored.customTabContextMenu && restored.tabContextMenu.empty(),
        "retired theme commands cannot block shortcuts or leave dead menu items after migration");
    std::string migrated;
    require(serializeSettings(restored,migrated) && migrated.find(" \"Light\" ") != std::string::npos &&
        migrated.find("\n\"\" -1 -1\n") != std::string::npos && writeFileAtomic(saved,migrated,error) &&
        loadSettings(saved,restored) && restored.styles.size() == 2 && restored.styles[0].keywords == "extraWord",
        "migrated settings discard legacy theme identifiers and remain stable across restarts");

    CustomLanguage l; l.name = "folding DSL"; l.extensions = ".fold";
    l.keywords = "begin end"; l.extraKeywords[5] = "LAST";
    l.foldOpen = "begin {"; l.foldMiddle = "else"; l.foldClose = "end }";
    l.delimiters[7] = {"[[","\\","]]"}; l.colours[19] = 0x112233;
    require(a.setCustomLanguages({l}) && a.chooseCustomLanguage(l.name),"select expanded custom language");
    h.text("begin\n  begin\n    LAST [[begin end]] // begin\n  end\nelse\n  { }\nend\n");
    h.sci(SCI_COLOURISE,0,-1);
    require(h.sci(SCI_GETSTYLEAT,h.text().find("LAST")) == 12 &&
        h.sci(SCI_GETSTYLEAT,h.text().find("[[")) == 19,"custom keyword group 8 and delimiter group 8 remain distinct");
    require((h.sci(SCI_GETFOLDLEVEL,0)&SC_FOLDLEVELHEADERFLAG) &&
        (h.sci(SCI_GETFOLDLEVEL,1)&SC_FOLDLEVELHEADERFLAG) &&
        (h.sci(SCI_GETFOLDLEVEL,2)&SC_FOLDLEVELNUMBERMASK) == SC_FOLDLEVELBASE+2 &&
        (h.sci(SCI_GETFOLDLEVEL,6)&SC_FOLDLEVELNUMBERMASK) == SC_FOLDLEVELBASE,
        "nested custom folding excludes strings and comments and recognizes middle clauses");
    h.sci(SCI_SETTARGETRANGE,0,5); h.sci(SCI_REPLACETARGET,0,reinterpret_cast<intptr_t>(""));
    h.sci(SCI_COLOURISE,0,-1);
    require((h.sci(SCI_GETFOLDLEVEL,2)&SC_FOLDLEVELNUMBERMASK) == SC_FOLDLEVELBASE+1,
        "custom folding levels recompute after edit");
    const auto udl = (temp/"udl.xml").u8string();
    require(exportUdlXml(udl,{l},error),"export UDL XML");
    std::vector<CustomLanguage> loaded;
    require(importUdlXml(udl,loaded,error) && loaded.size() == 1 && loaded[0].extraKeywords[5] == "LAST" &&
        loaded[0].delimiters[7].open == "[[" && loaded[0].colours[19] == 0x112233 &&
        loaded[0].foldOpen == l.foldOpen,"UDL XML round trip retains keyword groups delimiters folds colours");
    const auto library = (temp/"languages2.nsu").u8string();
    require(saveCustomLanguages(library,loaded) && loadCustomLanguages(library,loaded) &&
        loaded[0].delimiters[7].close == "]]","native library preserves expanded UDL fields");
    require(writeFileAtomic(udl,R"xml(<NotepadPlus><UserLang name="unsupported" ext="u" udlVersion="2.1"><Settings>
      <Global caseIgnored="no"/></Settings><KeywordLists><Keywords name="Keywords1">&quot;two words</Keywords></KeywordLists></UserLang></NotepadPlus>)xml",error),"write damaged UDL semantics");
    require(!importUdlXml(udl,loaded,error) && loaded[0].name == l.name && error.find("跨词") != std::string::npos,
        "unsupported UDL semantics explicitly refused without replacing library");
    SettingsDialog settingsDialog(h.parent,settings,{});
    CustomLanguagesPanel languagesDialog(h.parent,a);
    require(settingsDialog.GetSizer() && languagesDialog.GetSizer(),"real settings and expanded custom-language controls");
    runUdlTests(temp);
}
