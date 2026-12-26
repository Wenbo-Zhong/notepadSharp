#pragma once
#include "NppCommands.h"
#ifdef __WXOSX_COCOA__
wxRect nativeEditorInk(NativeEditor *editor,const std::string &path);
void nativeEditorArrow(NativeEditor *editor,bool right,int modifiers);
void nativeEditorInsert(NativeEditor *editor,const std::string &bytes);
bool nativeEditorDropFiles(NativeEditor *editor,const std::vector<std::string> &paths);
void nativeEditorMiddle(NativeEditor *editor,bool down);
#endif

inline void runViewParityTests(const std::filesystem::path &root) {
    TestHost host; App app(host); host.observer = &app; app.start();
    auto *editor = host.editors.at(host.current-1);
    editor->SendMsg(SCI_SETCHANGEHISTORY,SC_CHANGE_HISTORY_ENABLED|SC_CHANGE_HISTORY_MARKERS);
    std::fprintf(stderr,"[view-parity] native change-history flags=%ld\n",long(editor->SendMsg(SCI_GETCHANGEHISTORY)));
    editor->SendMsg(SCI_SETBIDIRECTIONAL,SC_BIDIRECTIONAL_R2L);
    std::fprintf(stderr,"[view-parity] native bidi=%ld\n",long(editor->SendMsg(SCI_GETBIDIRECTIONAL)));
    const auto path = root/"level-fold.py";
    std::string error;
    require(writeFileAtomic(path.u8string(),"def outer():\n    if True:\n        if False:\n            pass\n    pass\npass\n",error),
        "write original indentation fold fixture");
    app.openPath(path.u8string()); host.sci(SCI_COLOURISE,0,-1);
    require((host.sci(SCI_GETFOLDLEVEL,0)&SC_FOLDLEVELHEADERFLAG) &&
        (host.sci(SCI_GETFOLDLEVEL,1)&SC_FOLDLEVELHEADERFLAG),"real Python lexer supplies fold headings");
    app.onCommand(CmdFoldLevel2);
    require(host.sci(SCI_GETFOLDEXPANDED,0) && !host.sci(SCI_GETFOLDEXPANDED,1) &&
        host.sci(SCI_GETFOLDEXPANDED,2),"fold layer counts nesting rather than Python indentation spaces");
    app.onCommand(CmdUnfoldLevel2);
    require(host.sci(SCI_GETFOLDEXPANDED,1),"unfold selected layer preserves outer fold state");
    app.onCommand(CmdNonPrinting);
    char label[32]{};
    host.sci(SCI_GETREPRESENTATION,reinterpret_cast<uintptr_t>("\xE2\x80\x8B"),reinterpret_cast<intptr_t>(label));
    require(std::string(label) == "ZWSP","real editor displays original zero-width-space label");
    app.onCommand(CmdControlCharacters);
    host.sci(SCI_GETREPRESENTATION,reinterpret_cast<uintptr_t>("\x01"),reinterpret_cast<intptr_t>(label));
    require(std::string(label) == "\xE2\x80\x8B","control display uses original hidden representation");
    app.onCommand(CmdAllSymbols);
    host.sci(SCI_GETREPRESENTATION,reinterpret_cast<uintptr_t>("\x01"),reinterpret_cast<intptr_t>(label));
    require(app.settings().whitespace && app.settings().eolVisible && app.settings().nonPrinting &&
        app.settings().controlCharacters && std::string(label) == "SOH","show all characters enables all four original display groups");
    app.onCommand(CmdTextRTL);
    require(host.sci(SCI_GETBIDIRECTIONAL) == SC_BIDIRECTIONAL_R2L &&
        host.editors.at(host.current-1)->GetLayoutDirection() == wxLayout_RightToLeft,"RTL updates editor native direction");
    app.onCommand(CmdTextLTR);
    require(host.sci(SCI_GETBIDIRECTIONAL) == SC_BIDIRECTIONAL_L2R,"LTR restores text direction");
#ifdef __WXOSX_COCOA__
    host.text("אבג ABC");
    auto *native = host.editors.at(host.current-1);
    for (int margin = 0;margin < 5;++margin) native->send(SCI_SETMARGINWIDTHN,margin,0);
    native->send(SCI_STYLESETFORE,STYLE_DEFAULT,0);
    native->send(SCI_STYLESETBACK,STYLE_DEFAULT,0xffffff);
    native->send(SCI_STYLECLEARALL); native->send(SCI_SETCARETWIDTH,0);
    native->send(SCI_SETSEL,0,0); native->Refresh(); native->Update(); wxYieldIfNeeded();
    const auto ltrInk = nativeEditorInk(native,(root/"native-ltr.png").u8string());
    app.onCommand(CmdTextRTL); native->Refresh(); native->Update(); wxYieldIfNeeded();
    const auto rtlInk = nativeEditorInk(native,(root/"native-rtl.png").u8string());
    std::fprintf(stderr,"[native-direction] viewport=%dx%d LTR=%d,%d,%d,%d RTL=%d,%d,%d,%d caret=%ld\n",
        native->GetClientSize().x,native->GetClientSize().y,ltrInk.x,ltrInk.y,ltrInk.width,ltrInk.height,
        rtlInk.x,rtlInk.y,rtlInk.width,rtlInk.height,long(native->send(SCI_POINTXFROMPOSITION,0,2)));
    require(!ltrInk.IsEmpty() && !rtlInk.IsEmpty() && rtlInk.x > ltrInk.x+native->GetClientSize().x/2,
        "actual Cocoa RTL glyphs move to the right side of the viewport");
    for (int position : {2,4,8,9}) {
        const auto x = native->send(SCI_POINTXFROMPOSITION,0,position);
        const auto y = native->send(SCI_POINTYFROMPOSITION,0,position)+native->send(SCI_TEXTHEIGHT,0)/2;
        const auto hit = native->send(SCI_POSITIONFROMPOINTCLOSE,x,y);
        std::fprintf(stderr,"[native-direction] position=%d point=%ld,%ld hit=%ld\n",position,long(x),long(y),long(hit));
        require(hit == position && x >= rtlInk.x-2 && x <= rtlInk.GetRight()+2,
            "RTL caret and hit testing use the same real CoreText glyph layout");
    }
    host.text("abc def"); native->send(SCI_SETSEL,3,3);
    nativeEditorArrow(native,true,0); require(native->send(SCI_GETCURRENTPOS) == 2,"native RTL Right uses original CharLeft binding");
    nativeEditorArrow(native,false,SCMOD_SHIFT);
    require(native->send(SCI_GETCURRENTPOS) == 3 && native->send(SCI_GETANCHOR) == 2,
        "native RTL Shift Left uses original CharRightExtend binding");
    native->send(SCI_SETSEL,7,7); nativeEditorArrow(native,true,SCMOD_CTRL);
    require(native->send(SCI_GETCURRENTPOS) == 4,"native RTL Control Right uses original WordLeft binding");
    app.onCommand(CmdTextLTR); native->send(SCI_SETSEL,2,2); nativeEditorArrow(native,true,0);
    require(native->send(SCI_GETCURRENTPOS) == 3,"native LTR restores original Right binding");
    host.text(""); app.onCommand(CmdMacroStart); nativeEditorInsert(native,"中😀"); app.onCommand(CmdMacroStop);
    require(host.text() == "中😀","native Cocoa text input preserves non-BMP Unicode characters");
    host.text(""); app.onCommand(CmdMacroPlay);
    require(host.text() == "中😀","native Cocoa Unicode input records and replays exact macro bytes");
#endif
    auto settings = app.settings(); settings.nonPrinting = true; settings.controlCharacters = false;
    const auto settingsPath = root/"character-display.settings";
    EditorSettings restored;
    require(saveSettings(settingsPath.u8string(),settings) && loadSettings(settingsPath.u8string(),restored) &&
        restored.nonPrinting && !restored.controlCharacters,"character display options persist");
    require(nppCommandId(44058) == CmdFoldLevel8 && nppCommandId(44068) == CmdUnfoldLevel8 &&
        nppCommandId(44130) == CmdNonPrinting && nppCommandId(44131) == CmdControlCharacters &&
        nppCommandId(42026) == CmdTextRTL && nppCommandId(44009) == CmdPostIt,"original view IDs share import routing");

    wxFrame parent(nullptr,wxID_ANY,"Whole-file fold acceptance"); parent.Show();
    std::string text;
    for (int n = 0;n < 1600;++n) text += "def outer():\n    if True:\n        if False:\n            pass\n    pass\npass\n";
    const auto large = root/"remote-level-fold.py";
    require(writeFileAtomic(large.u8string(),text,error),"write remote Python fold fixture");
    DiskEditorFrame frame(&parent,large.u8string(),(root/"remote-fold-cache").u8string(),false,false,0,1,&app);
    const auto waitForFolds = [&] {
#ifdef __WXMSW__
        // A poll over 1600 folds can outlast the 50 ms timer. Yielding until
        // all timers drain can then starve both the poll and its deadline.
        // Pump the UI and call the same poll explicitly once per iteration.
        waitForDiskEditorFrame(frame,[] { wxEventLoopBase::GetActive()->YieldFor(wxEVT_CATEGORY_UI); });
#else
        awaitDiskEditorFrame(frame);
#endif
    };
    waitForFolds();
    frame.dispatchCommand(CmdFoldLevel2); waitForFolds();
    const auto state = frame.sessionState();
    require(state.views[0].folds.size() == 1600 && state.views[0].folds.back().line > 9000 &&
        frame.editor()->send(SCI_GETLENGTH) <= DiskDocument::PageBytes,"paged layer folding includes remote headings without full GUI text");
    frame.dispatchCommand(CmdUnfoldLevel2); waitForFolds();
    require(frame.sessionState().views[0].folds.empty(),"paged layer unfolding clears matching global folds");
#ifdef __WXOSX_COCOA__
    frame.setSelection(60000,80000); awaitDiskEditorFrame(frame);
    nativeEditorInsert(frame.editor(),"中😀"); awaitDiskEditorFrame(frame);
    std::string inserted;
    const bool read = frame.document()->read(60000,7,inserted,error);
    std::fprintf(stderr,"[native-input] size=%llu expected=%zu text=%s error=%s\n",
        static_cast<unsigned long long>(frame.document()->size()),text.size()-20000+7,inserted.c_str(),error.c_str());
    require(read && inserted == "中😀" &&
        frame.document()->size() == text.size()-20000+7,"real native committed input replaces the complete off-page selection");
#endif
}
