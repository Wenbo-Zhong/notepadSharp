#pragma once
#include "LineTransforms.h"

inline void runLanguageCommentParityTests(const std::filesystem::path &root) {
    TestHost host; App app(host); host.observer = &app; app.start();
    const std::vector<std::pair<std::string,std::string>> examples{
        {"Haskell","--"},{"Lisp",";"},{"Assembly",";"},{"Fortran","!"},{"Fortran 77","C"},
        {"MATLAB","%"},{"R","#"},{"VB","'"},{"MS SQL","--"},{"Registry",";;"},{"Baan","|"},
        {"Forth","\\"},{"FCST","//"},{"AutoHotkey / AutoIt",";"},{"PowerShell","#"}};
    for (const auto &[label,prefix] : examples) {
        int choice = -1;
        for (int i = 0;i < languageChoiceCount;++i) if (label == languageChoices[i].label) choice = i;
        require(choice >= 0,"manual language has graphical entry");
        app.onCommand(static_cast<Command>(CmdLanguageBase+choice)); host.text("  value\n"); host.sci(SCI_SETSEL,0,7);
        app.onCommand(CmdCommentLine);
        require(host.text() == "  "+prefix+" value\n",("manual language comment: "+label).c_str());
        app.onCommand(CmdUndo); require(host.text() == "  value\n","comment command is one undo");
        app.onCommand(CmdToggleComment); app.onCommand(CmdToggleComment);
        require(host.text() == "  value\n","language toggle restores original indentation");
    }
    require(commentSyntax("hypertext",nullptr,"asp").line == "'" &&
        commentSyntax("hypertext",nullptr,"html").open == "<!--" &&
        commentSyntax("cpp",nullptr,"javascript.js").line == "//" &&
        commentSyntax("cpp",nullptr,"json").line.empty(),"shared lexers retain original dialect comment semantics");
    require(commentSyntax("pascal").line.empty() && commentSyntax("pascal").open == "{" &&
        commentSyntax("vhdl").open == "/*" && commentSyntax("autoit").close == "#CE" &&
        commentSyntax("raku").open == "`{","original block symbols are preserved");
    CustomLanguage udl; udl.name = "Comment branches"; udl.extensions = ".commentudl"; udl.lineComment.clear();
    udl.lineComments = "((## #)) //"; udl.blockOpen = "(((* /*))"; udl.blockClose = "((*) */))";
    require(app.setCustomLanguages({udl}) && app.chooseCustomLanguage(udl.name),"select imported custom comment branches");
    host.text("value"); app.onCommand(CmdCommentLine); require(host.text() == "## value","UDL uses first original line-comment branch");
    app.onCommand(CmdUndo); host.sci(SCI_SETSEL,0,5); app.onCommand(CmdStreamComment);
    require(host.text() == "(* value *)","UDL block command selects paired first branches");
    wxFrame parent(nullptr,wxID_ANY,"Language comment parity"); parent.SetClientSize(1000,730); parent.Show();
    for (const auto &encoding : {"UTF-8 BOM","UTF-16 LE","GB18030"}) {
        std::string encoded,error;
        const std::string input = "  value 中文\n";
        require(TextEncoding::encode(input,encoding,encoded,error),"encode paged comment fixture");
        const auto file = root/("language-comment-"+std::string(encoding)+".txt");
        require(writeFileAtomic(file.u8string(),encoded,error),"write paged comment fixture");
        DiskEditorFrame frame(&parent,file.u8string(),(root/"language-comment-cache").u8string(),false,false,0,1,&app);
        frame.Show(); awaitDiskEditorFrame(frame);
        if (frame.document()->encoding() != encoding) { frame.reinterpretAs(encoding); awaitDiskEditorFrame(frame); }
        int choice = -1;
        for (int i = 0;i < languageChoiceCount;++i) if (std::string(languageChoices[i].label) == "Haskell") choice = i;
        require(frame.dispatchCommand(CmdLanguageBase+choice),"paged manual Haskell selection"); awaitDiskEditorFrame(frame);
        frame.setSelection(frame.document()->contentStart(),frame.document()->contentStart()); awaitDiskEditorFrame(frame);
        MacroStep step; step.kind = 1; step.message = CmdCommentLine;
        require(frame.setMacro({step}),"paged original comment macro loads");
        frame.playMacro(); awaitDiskEditorFrame(frame);
        require(frame.macroError().empty(),"paged original comment macro executes");
        DiskDocument::Progress progress; std::string text;
        require(frame.document()->readText(frame.document()->contentStart(),frame.document()->size(),1000,text,progress,error),
            "read paged comment result");
        require(text == "  -- value 中文\n",("paged manual dialect and macro use original symbol: "+
            std::string(encoding)+" actual="+text+" language="+
            syntaxThemeLanguage(frame.sessionState().syntax.properties,frame.sessionState().syntax.lexer)).c_str());
        frame.dispatchCommand(CmdUndo); awaitDiskEditorFrame(frame);
        require(frame.document()->readText(frame.document()->contentStart(),frame.document()->size(),1000,text,progress,error) &&
            text == input,"paged comment macro has one undo");
    }
}
