#pragma once
#include "CaseConversion.h"

inline void DiskEditorFrame::nativeMultiple(const MacroStep &step,bool rectangularPaste) {
    const bool binaryCopy = step.kind == 1 && step.message == CmdCopyBinary;
    const bool binaryCut = step.kind == 1 && step.message == CmdCutBinary;
    const bool binaryPaste = step.kind == 1 && step.message == CmdPasteBinary;
    const bool navigation = step.kind == 0 && diskNavigationMessage(step.message) && !diskNativeEditMessage(step.message);
    if (busy_ || !document_ || hex_ || (!navigation && !binaryCopy && editor_->send(SCI_GETREADONLY))) return;
    const bool readOnly = editor_->send(SCI_GETREADONLY);
    const auto selection = globalSelections();
    const auto limits = playing_ ? macroLimits_ : limits_;
    auto buffer = std::make_shared<DiskNativeBuffer>();
    auto result = std::make_shared<DiskSelections>();
    auto settings = application_ ? application_->settings() : EditorSettings{};
    settings.resources = limits;
    const auto syntax = syntaxCurrent() ? syntax_ : std::shared_ptr<DiskSyntax>{};
    const auto configuration = syntaxConfiguration_;
    auto styles = std::make_shared<std::string>();
    auto clipboard = std::make_shared<std::optional<std::string>>();
    const uint64_t followingLines = rectangularPaste ? NativePaste::followingLines(step.text) : 2;
    applyPage([this,step,selection,limits,buffer,result,settings,readOnly,rectangularPaste,syntax,styles,followingLines,configuration,
            binaryCopy,binaryCut,binaryPaste,clipboard] {
        start([this,selection,limits,buffer,syntax,styles,followingLines] {
            if (!buffer->prepare(*document_,selection,limits,progress_,error_,followingLines)) return;
            if (syntax) for (const auto &span : buffer->originalSpans()) {
                uint64_t position = 0;
                if (!syntax->source()->utf8Position(span.source,position,progress_,error_)) return;
                for (size_t n = 0;n < span.length;) {
                    std::string part;
                    const auto count = std::min<size_t>(1024*1024,span.length-n);
                    if (progress_.cancel || !syntax->styles(position+n,count,part,error_)) return;
                    *styles += part; n += count;
                }
            }
        },[this,step,selection,buffer,result,settings,readOnly,rectangularPaste,styles,limits,configuration,
                binaryCopy,binaryCut,binaryPaste,clipboard] {
            if (!error_.empty() || progress_.cancel) return;
            try {
                wxFrame storage(nullptr,wxID_ANY,"Native multi-selection edit");
                bool collecting = false;
                EditorBridge native(&storage,[&](const SCNotification &n) {
                    if (!collecting || !error_.empty() || n.nmhdr.code != SCN_MODIFIED) return;
                    if (n.modificationType&SC_MOD_INSERTTEXT) {
                        if (!n.text || n.length < 0) { error_ = "原生编辑插入事件无效。"; return; }
                        buffer->insert(n.position,std::string(n.text,static_cast<size_t>(n.length)),error_);
                    }
                    if (n.modificationType&SC_MOD_DELETETEXT) buffer->erase(n.position,n.length,error_);
                });
                native.send(SCI_SETCODEPAGE,SC_CP_UTF8); native.send(SCI_SETUNDOCOLLECTION,0);
                for (const auto &pair : {std::pair<unsigned,unsigned>{SCI_SETTABWIDTH,SCI_GETTABWIDTH},
                        {SCI_SETINDENT,SCI_GETINDENT},{SCI_SETUSETABS,SCI_GETUSETABS},
                        {SCI_SETTABINDENTS,SCI_GETTABINDENTS},{SCI_SETBACKSPACEUNINDENTS,SCI_GETBACKSPACEUNINDENTS},
                        {SCI_SETEOLMODE,SCI_GETEOLMODE},{SCI_SETOVERTYPE,SCI_GETOVERTYPE},
                        {SCI_SETMULTIPLESELECTION,SCI_GETMULTIPLESELECTION},
                         {SCI_SETADDITIONALSELECTIONTYPING,SCI_GETADDITIONALSELECTIONTYPING},
                         {SCI_SETVIRTUALSPACEOPTIONS,SCI_GETVIRTUALSPACEOPTIONS},{SCI_SETMULTIPASTE,SCI_GETMULTIPASTE}})
                    native.send(pair.first,editor_->send(pair.second));
                const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> source =
                    [&](unsigned m,uintptr_t w,intptr_t l) { return editor_->send(m,w,l); };
                const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> send =
                    [&](unsigned m,uintptr_t w,intptr_t l) { return native.send(m,w,l); };
                NativePaste::copyStyles(source,send);
                storage.SetClientSize(editor_->GetClientSize()); native.SetSize(editor_->GetClientSize());
                for (int n = 0;n < 5;++n) native.send(SCI_SETMARGINWIDTHN,n,editor_->send(SCI_GETMARGINWIDTHN,n));
                native.send(SCI_SETMARGINLEFT,0,editor_->send(SCI_GETMARGINLEFT));
                native.send(SCI_SETMARGINRIGHT,0,editor_->send(SCI_GETMARGINRIGHT));
                native.send(SCI_SETEDGEMODE,editor_->send(SCI_GETEDGEMODE));
                native.send(SCI_SETEDGECOLUMN,editor_->send(SCI_GETEDGECOLUMN));
                native.send(SCI_SETZOOM,editor_->send(SCI_GETZOOM));
                native.send(SCI_ADDTEXT,buffer->text().size(),reinterpret_cast<intptr_t>(buffer->text().data()));
                if (!styles->empty()) {
                    native.send(SCI_STARTSTYLING);
                    native.send(SCI_SETSTYLINGEX,styles->size(),reinterpret_cast<intptr_t>(styles->data()));
                }
                restoreDiskSelections([&](unsigned m,uintptr_t w,intptr_t l) { return native.send(m,w,l); },
                    [&](uint64_t p) { return buffer->local(p); },selection);
                native.send(SCI_SETREADONLY,readOnly);
                collecting = true;
                if (binaryCopy || binaryCut || binaryPaste)
                    binaryEdit(binaryCopy ? BinaryAction::Copy : binaryCut ? BinaryAction::Cut : BinaryAction::Paste,send,
                        [&](std::string &bytes,uint64_t,std::string &) { bytes = step.text; return true; },
                        [&](const std::string &bytes,std::string &) { *clipboard = bytes; return true; },
                        ResourceLimits::mib(limits.selectionTextMiB),error_);
                else if (step.message == SCI_PASTE && step.kind == 0)
                    NativePaste::apply(send,step.text,rectangularPaste,ResourceLimits::mib(limits.selectionTextMiB),
                        [&] { return !progress_.cancel.load(); },error_);
                else if (step.kind == 1 || step.kind == 3)
                    App::executeEditorMacro(step,[&](unsigned m,uintptr_t w,intptr_t l) { return native.send(m,w,l); },
                        document_->path(),settings,error_,&configuration);
                else if (step.message == SCI_REPLACESEL && step.w == 1) {
                    if (step.text.find('\0') != std::string::npos) {
                        NativePaste::apply(send,step.text,false,ResourceLimits::mib(limits.selectionTextMiB),
                            [&] { return !progress_.cancel.load(); },error_);
                    } else {
                        if (step.text.empty()) native.send(SCI_CLEAR);
                        TextEncoding::scan([&](uint64_t p,size_t n,std::string &bytes,std::string &) {
                        bytes = step.text.substr(static_cast<size_t>(p),n); return true;
                    },step.text.size(),0,"UTF-8",[&](uint32_t cp,uint64_t,uint64_t) {
                        if (progress_.cancel || !error_.empty()) return false;
                        if (cp == '\n') native.send(SCI_NEWLINE);
                        else {
                            wxKeyEvent event(wxEVT_CHAR); event.m_keyCode = static_cast<int>(cp); event.m_uniChar = cp;
                            native.GetEventHandler()->ProcessEvent(event);
                        }
                        return error_.empty();
                        },[&] { return progress_.cancel.load(); },error_);
                    }
                } else if (App::macroTextMessage(step.message))
                    native.send(step.message,step.w,reinterpret_cast<intptr_t>(step.text.c_str()));
                else native.send(step.message,step.w,step.l);
                collecting = false;
                if (!error_.empty()) { showError(error_); return; }
                if (native.send(SCI_GETSELECTIONS) > limits.selectionCount) {
                    showError("原生操作产生的选区超过全文多选位置资源限额，文档保留。"); return;
                }
                *result = captureDiskSelections([&](unsigned m,uintptr_t w,intptr_t l) { return native.send(m,w,l); },
                    [&](intptr_t p) { return buffer->raw(p); });
            } catch (const std::exception &e) { error_ = e.what(); showError(error_); return; }
            const bool scroll = !((step.kind == 1 && selectionCaseCommand(static_cast<Command>(step.message))) ||
                (step.kind == 0 && (step.message == SCI_UPPERCASE || step.message == SCI_LOWERCASE)));
            if (binaryCopy) {
                if (*clipboard && !BinaryClipboard::write(**clipboard,error_)) showError(error_);
                return;
            }
            if (binaryCut) {
                if (!*clipboard) return;
                auto adoption = std::make_shared<std::unique_ptr<DiskDocument::Adoption>>();
                start([this,buffer,adoption] { *adoption = buffer->prepareAdoption(*document_,progress_,error_); },
                    [this,buffer,result,clipboard,adoption] {
                        if (!error_.empty() || progress_.cancel || !*adoption) return;
                        if (!BinaryClipboard::write(**clipboard,error_)) { showError(error_); return; }
                        if (!document_->adopt(**adoption,error_)) { showError(error_); return; }
                        remapMarks(buffer->edits()); marks_.clear(); publishSelections(std::move(*result));
                    });
                return;
            }
            start([this,buffer] { buffer->apply(*document_,progress_,error_); },[this,result,scroll,buffer] {
                if (!error_.empty()) return;
                remapMarks(buffer->edits());
                marks_.clear(); publishSelections(std::move(*result),scroll);
            });
        });
    });
}
