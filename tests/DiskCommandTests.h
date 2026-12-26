#pragma once
#include "RemainingParityTests.h"

template<class Await>
inline void runDiskCommandTests(const std::filesystem::path &root,wxWindow *parent,const Await &await) {
    runRemainingParityTests(root,parent,await);
    const auto path = root/"command-parity.go";
    const std::string text = "package main\nfunc main() {\n  println(\"literal\")\n}\n";
    { std::ofstream out(path,std::ios::binary); out << text; }
    DiskEditorFrame frame(parent,path.u8string(),(root/"command-cache").u8string());
    frame.Show(); await(frame);
    require(frame.syntaxCurrent(),"paged language is analysed on opening");
    for (auto *child : frame.GetChildren()) if (auto *box = dynamic_cast<wxCheckBox *>(child))
        if (box->GetLabel() == "输入停顿 1 秒自动写入恢复区") box->SetValue(false);
    const auto version = frame.document()->version();
    frame.editor()->AppendText("// uncommitted comment\n");
    const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(20);
    while (!frame.syntaxCurrent() && std::chrono::steady_clock::now() < deadline) {
        wxYieldIfNeeded(); frame.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    require(frame.syntaxCurrent() && !frame.busy() && frame.document()->version() == version &&
        !frame.document()->modified() && frame.hasUnsavedChanges(),
        "live syntax updates with autosave disabled without committing document or undo history");
    require(frame.editor()->send(SCI_GETSTYLEAT,text.size()+3) == 2,
        "uncommitted comment receives language style");
    frame.dispatchCommand(CmdPinTab);
    require(frame.pinned() && frame.sessionState().pinned,"pin command and session metadata agree");
    frame.dispatchCommand(CmdReadOnly);
    require(frame.editor()->send(SCI_GETREADONLY) && frame.sessionState().readOnly,"paged read-only state is persisted");
    frame.dispatchCommand(CmdReadOnly);
    frame.dispatchCommand(CmdFoldAll); await(frame);
    require(!frame.sessionState().views[0].folds.empty(),"fold all uses whole-document syntax");
    frame.dispatchCommand(CmdUnfoldAll);
    require(frame.sessionState().views[0].folds.empty(),"unfold all restores independent fold state");
    frame.setSelection(13,48); await(frame);
    require(frame.document()->modified() && frame.syntaxCurrent(),"page publication promotes matching live syntax");
    frame.dispatchCommand(CmdHideLines); await(frame);
    if (frame.sessionState().views[0].hidden.empty())
        std::fprintf(stderr,"[hide-lines] selection=%llu:%llu native=%ld:%ld page=%llu:%llu text=%s\n",
            static_cast<unsigned long long>(frame.selectionRange().begin),static_cast<unsigned long long>(frame.selectionRange().end),
            long(frame.editor()->send(SCI_GETANCHOR)),long(frame.editor()->send(SCI_GETCURRENTPOS)),
            static_cast<unsigned long long>(frame.page().begin),static_cast<unsigned long long>(frame.page().end),
            frame.editor()->GetText().ToUTF8().data());
    require(!frame.sessionState().views[0].hidden.empty(),"hide lines stores full-document intervals");
    frame.dispatchCommand(CmdShowAllLines);
    require(frame.sessionState().views[0].hidden.empty(),"show all removes manual hidden intervals");
    frame.navigate(0); await(frame);
    require(frame.document()->modified() && frame.syntaxCurrent(),"page publication promotes matching live syntax");
    frame.dispatchCommand(CmdUndo); await(frame);
    // Idle scheduling should rebuild automatically after disk history changes.
    frame.poll(); await(frame);
    require(frame.editor()->GetText() == wxString::FromUTF8(text) && frame.syntaxCurrent() &&
        !frame.hasUnsavedChanges(),"undo restores original text, syntax and the clean savepoint");
    frame.dispatchCommand(CmdRedo); await(frame);
    require(frame.hasUnsavedChanges(),"redoing the committed draft leaves the savepoint");
    frame.dispatchCommand(CmdSave); await(frame);
    require(!frame.hasUnsavedChanges(),"paged save establishes a new clean position");
    frame.dispatchCommand(CmdUndo); await(frame);
    require(frame.hasUnsavedChanges(),"undo before the new paged savepoint marks the editor dirty");
    frame.dispatchCommand(CmdRedo); await(frame);
    require(!frame.hasUnsavedChanges(),"redo to the paged savepoint clears the editor dirty state");

    const auto draftPath = root/"large-draft.txt";
    { std::ofstream out(draftPath,std::ios::binary); out << "draft\n"; }
    DiskEditorFrame draft(parent,draftPath.u8string(),(root/"draft-cache").u8string());
    draft.Show(); await(draft);
    const std::string inserted(700000,'q');
    draft.editor()->AppendText(wxString::FromUTF8(inserted));
    FolderSnapshot snapshot; std::string error,value;
    require(draft.captureFolderSnapshot(snapshot,error) && snapshot.disk->size() == inserted.size()+6,
        "native page draft over 256 KiB commits without truncation");
    DiskDocument::Progress progress;
    require(snapshot.disk->readText(0,snapshot.disk->size(),1024*1024,value,progress,error) && value == "draft\n"+inserted,
        "bounded text export includes the entire committed large draft");
    draft.dispatchCommand(CmdUndo); await(draft);
    require(draft.editor()->GetText() == "draft\n","large page draft is one complete undo action");

    const auto queuePath = root/"deep-input-queue.txt";
    { std::ofstream out(queuePath,std::ios::binary); out << "word word\n"; }
    DiskEditorFrame queued(parent,queuePath.u8string(),(root/"queue-cache").u8string());
    queued.Show(); await(queued);
    queued.setSelection(0,4); queued.occurrenceCommand(CmdSelectAllOccurrences); await(queued);
    require(queued.globalSelections().ranges.size() == 2,"queue fixture has two full-document selections");
    for (int n = 0;n < 300;++n) {
        wxKeyEvent event(wxEVT_CHAR); event.m_keyCode = 'x'; event.m_uniChar = 'x';
        queued.editor()->GetEventHandler()->ProcessEvent(event);
    }
    await(queued);
    require(queued.document()->read(0,queued.document()->size(),value,error) &&
        value == std::string(300,'x')+" "+std::string(300,'x')+"\n",
        "more than 256 queued native input steps preserve every character in order");
}
