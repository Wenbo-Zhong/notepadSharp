#pragma once

template <class Await>
inline void runDiskDisplayTests(const std::filesystem::path &root,wxWindow *parent,const Await &await) {
    {
        const std::string bytes = std::string("\x87\x90",2)+"x\n"+std::string("\x81\xe0",2);
        std::string text,error; size_t consumed = 0,original = 0;
        require(TextEncoding::decodeAvailable(bytes,"Shift_JIS",text,consumed,error) && consumed == bytes.size(),
            "decode legacy alias fixture");
        std::string encoded; require(encodeDiskFragment(text,"Shift_JIS",encoded,error) && encoded != bytes,
            "legacy fixture has noncanonical original bytes");
        require(TextEncoding::originalPosition(bytes,"Shift_JIS",3,original,error) && original == 2,
            "UTF8 mapping keeps original legacy byte offset");
        DiskDisplay::Window window; window.text = text;
        window.blocks.push_back({10,10+bytes.size(),0,text.size(),bytes});
        require(window.local(12,"Shift_JIS") == 3 && window.raw(3,"Shift_JIS") == 12 &&
            window.local(14,"Shift_JIS") == 5 && window.raw(5,"Shift_JIS") == 14,
            "display mapping retains legacy aliases at both ends");
        window.blocks.push_back({100,101,text.size(),text.size()+1,"z"}); window.text += "z";
        require(window.local(50,"Shift_JIS") == static_cast<intptr_t>(text.size()),
            "folded gap maps to adjacent visible boundary");
    }
    const auto path = (root/"display-navigation.txt").u8string();
    std::string source;
    for (int n = 0;n < 80;++n) source += n%3 ? "\tWide 中😀 column\r\n" : "x\n";
    source += "long "+std::string(150000,'a')+" 中文😀 tail\nshort\n\tlonger line after short\n";
    for (int n = 0;n < 80;++n) source += "ending line\n";
    for (const auto &encoding : {"UTF-8","UTF-16 LE","GB18030"}) {
        std::string bytes,error;
        require(TextEncoding::encode(source,encoding,bytes,error) && writeFileAtomic(path,bytes,error),"write display fixture");
        DiskEditorFrame frame(parent,path,(root/"display-cache").u8string()); frame.Show(); await(frame);
        EditorBridge reference(parent);
        // The paged view's full-file scrollbar is outside Scintilla. Give the
        // full-document oracle the same text width and screen-line height.
        reference.SetUseVerticalScrollBar(frame.editor()->GetUseVerticalScrollBar());
        reference.SetUseHorizontalScrollBar(frame.editor()->GetUseHorizontalScrollBar());
        reference.SetSize(frame.editor()->GetSize()); reference.send(SCI_SETCODEPAGE,SC_CP_UTF8);
        const ViewSyncSend pagedSend = [&](unsigned m,uintptr_t w,intptr_t l) { return frame.editor()->send(m,w,l); };
        const ViewSyncSend referenceSend = [&](unsigned m,uintptr_t w,intptr_t l) { return reference.send(m,w,l); };
        NativePaste::copyStyles(pagedSend,referenceSend);
        reference.send(SCI_SETMARGINLEFT,0,frame.editor()->send(SCI_GETMARGINLEFT));
        reference.send(SCI_SETMARGINRIGHT,0,frame.editor()->send(SCI_GETMARGINRIGHT));
        for (const auto &pair : {std::pair<unsigned,unsigned>{SCI_SETTABWIDTH,SCI_GETTABWIDTH},
                {SCI_SETZOOM,SCI_GETZOOM},{SCI_SETWRAPVISUALFLAGS,SCI_GETWRAPVISUALFLAGS},
                {SCI_SETWRAPVISUALFLAGSLOCATION,SCI_GETWRAPVISUALFLAGSLOCATION},
                {SCI_SETWRAPSTARTINDENT,SCI_GETWRAPSTARTINDENT},{SCI_SETWRAPINDENTMODE,SCI_GETWRAPINDENTMODE}})
            reference.send(pair.first,frame.editor()->send(pair.second));
        for (int n = 0;n < 5;++n) reference.send(SCI_SETMARGINWIDTHN,n,frame.editor()->send(SCI_GETMARGINWIDTHN,n));
        reference.send(SCI_ADDTEXT,source.size(),reinterpret_cast<intptr_t>(source.data()));
        const auto raw = [&](uint64_t position) {
            std::string prefix;
            require(encodeDiskFragment(source.substr(0,position),encoding,prefix,error),error.c_str());
            return frame.document()->contentStart()+prefix.size();
        };
        const unsigned moves[] = {SCI_LINEDOWN,SCI_LINEDOWN,SCI_LINEUP,SCI_LINEDOWNEXTEND,
            SCI_LINEDOWNEXTEND,SCI_LINEUPEXTEND,SCI_HOMEDISPLAY,SCI_LINEENDDISPLAYEXTEND,
            SCI_VCHOMEDISPLAYEXTEND,SCI_HOMEWRAP,SCI_LINEENDWRAPEXTEND};
        for (int wrap : {SC_WRAP_NONE,SC_WRAP_CHAR,SC_WRAP_WORD}) {
            frame.editor()->send(SCI_SETWRAPMODE,wrap); reference.send(SCI_SETWRAPMODE,wrap);
            // A real paint settles native wrapping before a key is pressed.
            // ScrollCaret alone can leave the contraction state's old heights.
            reference.send(SCI_ENSUREVISIBLE,reference.send(SCI_GETLINECOUNT)-1);
            for (uint64_t position : {uint64_t(8),uint64_t(140000),uint64_t(source.find("\nshort")+1)}) {
                frame.nativeNavigation(SCI_GOTOPOS,position); await(frame);
                NSLayoutStamp referenceStamp,pageStamp;
                reference.send(NS_SCI_GETLAYOUTSTAMP,0,reinterpret_cast<intptr_t>(&referenceStamp));
                frame.editor()->send(NS_SCI_GETLAYOUTSTAMP,0,reinterpret_cast<intptr_t>(&pageStamp));
                require(referenceStamp.width == pageStamp.width && referenceStamp.generation == pageStamp.generation,
                    "display oracle uses the same text width, styles and wrapping configuration as the paged control");
                reference.send(SCI_SETSEL,position,position); reference.send(SCI_CHOOSECARETX);
                reference.send(SCI_SCROLLCARET);
                for (auto move : moves) {
                    reference.send(move);
                    frame.displayNavigation(move); await(frame);
                    const auto expected = raw(reference.send(SCI_GETCURRENTPOS));
                    const auto expectedAnchor = raw(reference.send(SCI_GETANCHOR));
                    require(frame.selectionCaret() == expected && frame.selectionAnchor() == expectedAnchor,
                        ("native display "+std::to_string(move)+" "+encoding+" wrap "+std::to_string(wrap)+
                            " at "+std::to_string(position)+" expected "+std::to_string(expectedAnchor)+":"+std::to_string(expected)+
                            " actual "+std::to_string(frame.selectionAnchor())+":"+std::to_string(frame.selectionCaret())).c_str());
                }
            }
        }
        frame.editor()->send(SCI_SETWRAPMODE,SC_WRAP_CHAR); reference.send(SCI_SETWRAPMODE,SC_WRAP_CHAR);
        frame.navigate(frame.document()->contentStart()); await(frame);
        reference.send(SCI_SETSEL,8,8); reference.send(SCI_SETFIRSTVISIBLELINE,0); reference.send(SCI_CHOOSECARETX);
        frame.setSelection(raw(8),raw(8)); await(frame);
        for (const auto move : {SCI_PAGEDOWNEXTEND,SCI_PAGEDOWNEXTEND,SCI_PAGEUPEXTEND,
                SCI_STUTTEREDPAGEDOWNEXTEND,SCI_STUTTEREDPAGEUPEXTEND,SCI_LINESCROLLDOWN,SCI_LINESCROLLUP}) {
            reference.send(move); frame.displayNavigation(move); await(frame);
            require(frame.selectionCaret() == raw(reference.send(SCI_GETCURRENTPOS)) &&
                frame.selectionAnchor() == raw(reference.send(SCI_GETANCHOR)),
                ("native paging "+std::to_string(move)+" "+encoding+
                    " expected "+std::to_string(raw(reference.send(SCI_GETCURRENTPOS)))+
                    " actual "+std::to_string(frame.selectionCaret())+
                    " ref top "+std::to_string(reference.send(SCI_GETFIRSTVISIBLELINE))+
                    " page "+std::to_string(frame.page().begin)+" first "+
                    std::to_string(frame.editor()->send(SCI_GETFIRSTVISIBLELINE))+
                    " height "+std::to_string(reference.send(SCI_LINESONSCREEN))+":"+
                    std::to_string(frame.editor()->send(SCI_LINESONSCREEN))).c_str());
        }
        MacroStep start; start.message = SCI_DOCUMENTSTART;
        MacroStep down; down.message = SCI_LINEDOWNEXTEND;
        require(frame.setMacro({start,down,down}),"display macro imports"); frame.playMacro(); await(frame);
        reference.send(SCI_DOCUMENTSTART); reference.send(SCI_LINEDOWNEXTEND); reference.send(SCI_LINEDOWNEXTEND);
        require(frame.macroError().empty() && frame.selectionCaret() == raw(reference.send(SCI_GETCURRENTPOS)) &&
            frame.selectionAnchor() == raw(0),"display macros preserve full-document coordinates");
        frame.finishShutdown();
    }
    {
        const auto path = (root/"display-fold.cpp").u8string();
        std::string source = "int main() {\n";
        for (int n = 0;n < 6000;++n) source += "  statement();\n";
        source += "}\nshort\n\tlonger\n";
        for (int n = 0;n < 80;++n) source += "ending\n";
        std::string error; require(writeFileAtomic(path,source,error),"write folded navigation fixture");
        DiskEditorFrame frame(parent,path,(root/"display-fold-cache").u8string()); frame.Show(); await(frame);
        TestHost host; App app(host); host.observer = &app; app.start();
        const auto configuration = app.syntaxForPath(path);
        frame.rebuildSyntax(configuration); await(frame);
        EditorBridge reference(parent);
        reference.SetUseVerticalScrollBar(frame.editor()->GetUseVerticalScrollBar());
        reference.SetUseHorizontalScrollBar(frame.editor()->GetUseHorizontalScrollBar());
        reference.SetSize(frame.editor()->GetSize());
        reference.send(SCI_ADDTEXT,source.size(),reinterpret_cast<intptr_t>(source.data()));
        app.configureSyntaxEditor([&](unsigned m,uintptr_t w,intptr_t l) { return reference.send(m,w,l); },configuration);
        reference.send(SCI_SETTABWIDTH,frame.editor()->send(SCI_GETTABWIDTH));
        std::array<char,1024> font{};
        frame.editor()->send(SCI_STYLEGETFONT,STYLE_DEFAULT,reinterpret_cast<intptr_t>(font.data()));
        for (int n = 0;n < 256;++n) {
            reference.send(SCI_STYLESETFONT,n,reinterpret_cast<intptr_t>(font.data()));
            reference.send(SCI_STYLESETSIZEFRACTIONAL,n,frame.editor()->send(SCI_STYLEGETSIZEFRACTIONAL,n));
            reference.send(SCI_STYLESETWEIGHT,n,frame.editor()->send(SCI_STYLEGETWEIGHT,n));
        }
        for (int n = 0;n < 5;++n) reference.send(SCI_SETMARGINWIDTHN,n,frame.editor()->send(SCI_GETMARGINWIDTHN,n));
        frame.editor()->send(SCI_SETWRAPMODE,SC_WRAP_NONE); reference.send(SCI_SETWRAPMODE,SC_WRAP_NONE);
        frame.setSelection(5,5); frame.toggleSyntaxFold(); await(frame);
        reference.send(SCI_TOGGLEFOLD,0); reference.send(SCI_SETSEL,5,5); reference.send(SCI_CHOOSECARETX);
        for (auto move : {SCI_LINEDOWN,SCI_LINEDOWNEXTEND,SCI_LINEUPEXTEND,SCI_LINEUP}) {
            reference.send(move); frame.displayNavigation(move); await(frame);
            require(frame.selectionCaret() == static_cast<uint64_t>(reference.send(SCI_GETCURRENTPOS)) &&
                frame.selectionAnchor() == static_cast<uint64_t>(reference.send(SCI_GETANCHOR)),
                ("folded native navigation "+std::to_string(move)+" expected "+
                    std::to_string(reference.send(SCI_GETCURRENTPOS))+" actual "+
                    std::to_string(frame.selectionCaret())).c_str());
        }
        frame.nativeNavigation(SCI_GOTOPOS,1); await(frame);
        reference.send(SCI_SETSEL,1,1); reference.send(SCI_CHOOSECARETX);
        frame.displayNavigation(SCI_LINEDOWNRECTEXTEND); await(frame); reference.send(SCI_LINEDOWNRECTEXTEND);
        const auto rectangle = frame.globalSelections();
        const auto native = captureDiskSelections([&](unsigned m,uintptr_t w,intptr_t l) { return reference.send(m,w,l); },
            [](intptr_t p) { return uint64_t(p); });
        require(rectangle.rectangular() && rectangle.ranges.size() == native.ranges.size() && rectangle.ranges.size() > 6000 &&
            rectangle.main == native.main,"rectangle extension across a fold retains all hidden document rows");
        for (size_t n = 0;n < rectangle.ranges.size();++n)
            require(rectangle.ranges[n].anchor == native.ranges[n].anchor && rectangle.ranges[n].caret == native.ranges[n].caret &&
                rectangle.ranges[n].anchorSpace == native.ranges[n].anchorSpace &&
                rectangle.ranges[n].caretSpace == native.ranges[n].caretSpace,
                "folded rectangle endpoints match native source positions for every hidden row");
        frame.setSelection(0,0); reference.send(SCI_SETSEL,0,0);
        frame.setDual(true); await(frame); frame.activatePane(true); await(frame);
        frame.navigate(0); await(frame);
        const auto styled = frame.editor()->send(SCI_GETSTYLEAT,0);
        require(styled != 0,"inactive syntax fixture has projected styles");
        auto *secondary = frame.editor();
        frame.activatePane(false); await(frame);
        frame.editor()->send(SCI_INSERTTEXT,0,reinterpret_cast<intptr_t>("x"));
        require(!frame.syntaxCurrent() && secondary->send(SCI_GETSTYLEAT,0) == 0 &&
            secondary->send(SCI_GETFOLDLEVEL,0) == SC_FOLDLEVELBASE,
            "active draft immediately invalidates inactive styles and folds");
        frame.finishShutdown();
    }
    {
        const auto path = (root/"display-budget.txt").u8string();
        std::string error;
        require(writeFileAtomic(path,"prefix\n"+std::string(1100000,'a')+"\nlast\n",error),"write display budget fixture");
        DiskEditorFrame frame(parent,path,(root/"display-budget-cache").u8string()); frame.Show(); await(frame);
        frame.nativeNavigation(SCI_GOTOPOS,10); await(frame);
        const auto before = frame.selectionCaret();
        frame.displayNavigation(SCI_LINEDOWN); await(frame);
        require(frame.selectionCaret() == before && frame.statusText().Contains("预算"),
            "display budget failure retains original selection");
        ResourceLimits limits; limits.displayMiB = 2; frame.setResourceLimits(limits);
        frame.editor()->send(SCI_SETWRAPMODE,SC_WRAP_NONE);
        frame.displayNavigation(SCI_LINEDOWN); await(frame);
        require(frame.selectionCaret() > 1100000,"larger display budget permits complete long-line navigation");
        frame.finishShutdown();
    }
    {
        const auto path = (root/"display-queued.txt").u8string();
        std::string error;
        require(writeFileAtomic(path,"abcdefghij\nx\nabcdefghij\nlast\n",error),"write queued navigation fixture");
        DiskEditorFrame frame(parent,path,(root/"display-queue-cache").u8string()); frame.Show(); await(frame);
        frame.nativeNavigation(SCI_GOTOPOS,8); await(frame);
        frame.displayNavigation(SCI_LINEDOWN);
        wxKeyEvent down(wxEVT_KEY_DOWN); down.m_keyCode = WXK_DOWN;
        frame.editor()->GetEventHandler()->ProcessEvent(down);
        await(frame);
        require(frame.selectionCaret() == 21,"queued navigation preserves preferred X and ordering");
        frame.setDual(true); await(frame); frame.activatePane(true); await(frame);
        frame.nativeNavigation(SCI_GOTOPOS,1); await(frame);
        frame.displayNavigation(SCI_LINEDOWN); await(frame);
        frame.displayNavigation(SCI_LINEDOWN); await(frame);
        require(frame.selectionCaret() == 14,"secondary pane has independent preferred X");
        frame.activatePane(false); await(frame);
        frame.displayNavigation(SCI_LINEUP); await(frame); frame.displayNavigation(SCI_LINEUP); await(frame);
        require(frame.selectionCaret() == 8,"primary pane preferred X survives pane switch");
        frame.nativeNavigation(SCI_GOTOPOS,8); await(frame);
        frame.displayNavigation(SCI_LINEDOWN);
        frame.editor()->GetEventHandler()->ProcessEvent(down);
        for (auto *child : frame.GetChildren()) if (auto *button = dynamic_cast<wxButton *>(child))
            if (button->GetLabel() == "取消后台任务") {
                wxCommandEvent event(wxEVT_BUTTON,button->GetId()); button->GetEventHandler()->ProcessEvent(event);
            }
        await(frame);
        require(frame.selectionCaret() != 21,"cancellation discards queued navigation");
        frame.finishShutdown();
    }
}
