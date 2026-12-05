#pragma once

// Ordinary and disk-backed views share paste geometry and clipboard formats.
// Stage edits on a separate native document so budget failures are atomic.
inline void EditorBridge::sharedClipboard(unsigned message) {
    const auto fail = [&](const std::string &error) { if (clipboardError_) clipboardError_(error); };
    if (message != SCI_PASTE) {
        const bool rectangle = SendMsg(SCI_SELECTIONISRECTANGLE) && message != SCI_LINECOPY;
        bool nonempty = false;
        for (intptr_t n = 0;n < SendMsg(SCI_GETSELECTIONS);++n)
            nonempty |= SendMsg(SCI_GETSELECTIONNANCHOR,n) != SendMsg(SCI_GETSELECTIONNCARET,n) ||
                SendMsg(SCI_GETSELECTIONNANCHORVIRTUALSPACE,n) != SendMsg(SCI_GETSELECTIONNCARETVIRTUALSPACE,n);
        if ((message == SCI_CUT || message == SCI_LINECUT) && SendMsg(SCI_GETREADONLY)) return;
        std::string binary;
        const auto begin = SendMsg(SCI_GETSELECTIONSTART),end = SendMsg(SCI_GETSELECTIONEND);
        if (SendMsg(SCI_GETSELECTIONS) == 1 && end > begin && static_cast<uint64_t>(end-begin) <= clipboardBudget_()) {
            std::vector<char> buffer(static_cast<size_t>(end-begin)+1);
            Sci_TextRange range{{static_cast<Sci_PositionCR>(begin),static_cast<Sci_PositionCR>(end)},buffer.data()};
            SendMsg(SCI_GETTEXTRANGE,0,reinterpret_cast<intptr_t>(&range));
            binary.assign(buffer.data(),static_cast<size_t>(end-begin));
            if (binary.find('\0') == std::string::npos) binary.clear();
        }
        SendMsg(message);
        if ((!rectangle || !nonempty) && binary.empty()) return;
        wxTheClipboard->UsePrimarySelection(false);
        if (!wxTheClipboard->Open()) { fail("无法保存矩形剪贴板格式。"); return; }
        wxTextDataObject text;
        if (wxTheClipboard->GetData(text)) {
            auto *data = new wxDataObjectComposite;
            data->Add(new wxTextDataObject(text.GetText()),true);
            if (rectangle && nonempty) NativePaste::addRectangleFormat(*data);
            if (!binary.empty()) NativePaste::addBinaryFormat(*data,binary);
            if (!wxTheClipboard->SetData(data)) fail("无法保存矩形剪贴板格式。");
        }
        wxTheClipboard->Close(); return;
    }
    if (SendMsg(SCI_GETREADONLY)) return;
    wxTheClipboard->UsePrimarySelection(false);
    if (!wxTheClipboard->Open()) { fail("无法打开系统剪贴板。"); return; }
    std::string bytes;
    const bool ok = NativePaste::clipboardText(bytes),rectangle = ok && NativePaste::rectangularClipboard();
    wxTheClipboard->Close();
    if (!ok) return;
    const auto budget = clipboardBudget_();
    if (bytes.size() > budget) { fail("粘贴文本超过选区文本资源限额，文档保留。"); return; }
    const auto eol = SendMsg(SCI_GETEOLMODE);
    const auto translated = wxTextBuffer::Translate(wxString::FromUTF8(bytes.data(),bytes.size()),
        eol == SC_EOL_CRLF ? wxTextFileType_Dos : eol == SC_EOL_CR ? wxTextFileType_Mac : wxTextFileType_Unix);
    const auto utf8 = translated.ToUTF8();
    const std::string payload(utf8.data() ? utf8.data() : "",utf8.length());
    if (payload.size() > budget) {
        fail("粘贴文本超过选区文本资源限额，文档保留。"); return;
    }
    const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> source =
        [&](unsigned m,uintptr_t w,intptr_t l) { return SendMsg(m,w,l); };
    try {
        NativeEditor stage(GetParent(),wxID_ANY); stage.Hide();
        const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> send =
            [&](unsigned m,uintptr_t w,intptr_t l) { return stage.SendMsg(m,w,l); };
        send(SCI_SETUNDOCOLLECTION,0,0); send(SCI_SETCODEPAGE,SC_CP_UTF8,0);
        for (const auto &pair : {std::pair<unsigned,unsigned>{SCI_SETTABWIDTH,SCI_GETTABWIDTH},
                {SCI_SETINDENT,SCI_GETINDENT},{SCI_SETUSETABS,SCI_GETUSETABS},{SCI_SETEOLMODE,SCI_GETEOLMODE},
                {SCI_SETVIRTUALSPACEOPTIONS,SCI_GETVIRTUALSPACEOPTIONS},{SCI_SETMULTIPASTE,SCI_GETMULTIPASTE},
                {SCI_SETMULTIPLESELECTION,SCI_GETMULTIPLESELECTION},
                {SCI_SETADDITIONALSELECTIONTYPING,SCI_GETADDITIONALSELECTIONTYPING},{SCI_SETZOOM,SCI_GETZOOM}})
            send(pair.first,source(pair.second,0,0),0);
        NativePaste::copyStyles(source,send);
        const auto length = SendMsg(SCI_GETLENGTH);
        for (intptr_t p = 0;p < length;) {
            const auto n = std::min<intptr_t>(65536,length-p);
            std::string styled(static_cast<size_t>(n)*2+2,0),part(static_cast<size_t>(n),0),styles(static_cast<size_t>(n),0);
            Sci_TextRange range{{static_cast<Sci_PositionCR>(p),static_cast<Sci_PositionCR>(p+n)},styled.data()};
            SendMsg(SCI_GETSTYLEDTEXT,0,reinterpret_cast<intptr_t>(&range));
            for (intptr_t i = 0;i < n;++i) { part[i] = styled[2*i]; styles[i] = styled[2*i+1]; }
            send(SCI_ADDTEXT,n,reinterpret_cast<intptr_t>(part.data()));
            send(SCI_STARTSTYLING,p,0); send(SCI_SETSTYLINGEX,n,reinterpret_cast<intptr_t>(styles.data()));
            p += n;
        }
        restoreDiskSelections(send,[](uint64_t p) { return intptr_t(p); },
            captureDiskSelections(source,[](intptr_t p) { return uint64_t(p); }));
        struct Edit { intptr_t position,removed; std::string text; };
        std::vector<Edit> edits;
        stage.Bind(wxEVT_STC_MODIFIED,[&](wxStyledTextEvent &event) {
            if (event.GetModificationType()&SC_MOD_INSERTTEXT) {
                const auto inserted = event.GetString();
                const auto bytes = inserted.ToUTF8();
                edits.push_back({event.GetPosition(),0,std::string(bytes.data(),bytes.length())});
            } else if (event.GetModificationType()&SC_MOD_DELETETEXT)
                edits.push_back({event.GetPosition(),event.GetLength(),{}});
        });
        std::string error;
        if (!NativePaste::apply(send,payload,rectangle,budget,[] { return true; },error)) { fail(error); return; }
        const auto selections = captureDiskSelections(send,[](intptr_t p) { return uint64_t(p); });
        clipboardBusy_ = true;
        SendMsg(SCI_BEGINUNDOACTION);
        for (const auto &edit : edits) {
            SendMsg(SCI_SETTARGETSTART,edit.position); SendMsg(SCI_SETTARGETEND,edit.position+edit.removed);
            SendMsg(SCI_REPLACETARGET,edit.text.size(),reinterpret_cast<intptr_t>(edit.text.data()));
        }
        restoreDiskSelections(source,[](uint64_t p) { return intptr_t(p); },selections);
        SendMsg(SCI_ENDUNDOACTION);
        clipboardBusy_ = false;
        if (recording_ && observer_) {
            SCNotification n{}; n.nmhdr.code = SCN_MACRORECORD; n.message = SCI_PASTE; observer_(n);
        }
    } catch (const std::exception &e) { clipboardBusy_ = false; fail(e.what()); }
}
