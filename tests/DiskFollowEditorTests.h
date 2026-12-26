#pragma once
#include "DiskEditor.h"

inline void runDiskFollowEditorTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    const auto root = temp/"follow-editor"; fs::create_directories(root);
    const auto path = root/"log.txt";
    auto writeLog = [&](const std::string &text,bool append = true) {
        std::ofstream out(path,std::ios::binary|(append ? std::ios::app : std::ios::trunc));
        out.write(text.data(),text.size()); require(!!out,"write editor followed source");
    };
    std::string model;
    for (int n = 0;n < 12000;++n) model += "日志 "+std::to_string(n)+" abcdefghijklmnop\n";
    writeLog(model,false);
    wxFrame parent(nullptr,wxID_ANY,"Paged follow");
    // Keep the short log lines on one display row even after splitting at high DPI.
    parent.SetClientSize(parent.FromDIP(wxSize(1100,820))); parent.Show();
    auto await = [](DiskEditorFrame &frame,const std::function<bool()> &ready = {}) {
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
        do {
            wxYieldIfNeeded(); frame.poll(); wxTheApp->ProcessPendingEvents();
            if (!frame.busy() && (!ready || ready())) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        } while (std::chrono::steady_clock::now() < deadline);
        require(false,"paged follow UI finishes pending work");
    };
    DiskEditorFrame frame(&parent,path.u8string(),(root/"cache").u8string());
    frame.SetSize(parent.GetClientSize()); frame.Show(); await(frame);
    frame.dispatchCommand(CmdMonitorFile); await(frame);
    require(frame.following() && frame.editor()->send(SCI_GETREADONLY) &&
        frame.selectionCaret() == model.size(),"main command starts paged read-only tail");
    const std::string addition = "新增🙂\n";
    writeLog(addition); model += addition; frame.pollFollowing(true); await(frame);
    require(frame.document()->size() == model.size() && frame.selectionCaret() == model.size() &&
        frame.page().end == model.size() && !frame.hasUnsavedChanges(),"append updates bounded tail and clean savepoint");
    frame.setMap(true); await(frame);
    const auto backlog = std::string(3*DiskDocument::PageBytes,'x')+"\n";
    writeLog(backlog); model += backlog;
    frame.pollFollowing(true); await(frame,[&] { return frame.document()->size() == model.size(); });
    const auto layout = frame.screenLayout();
    const auto map = frame.overview()->source();
    const bool currentMap = layout && map && layout->version == frame.document()->version() &&
        map->version == frame.document()->version() && !map->byteAxis &&
        map->total == layout->rowCount() && map->total > frame.document()->lineCount();
    if (frame.page().end != model.size() || frame.editor()->send(SCI_GETLENGTH) > DiskDocument::PageBytes ||
            !currentMap)
        std::fprintf(stderr,"[follow-backlog] page=%llu:%llu expected=%zu text=%lld map=%llu lines=%llu version=%s map-version=%s caret=%llu row=%llu\n",
            static_cast<unsigned long long>(frame.page().begin),static_cast<unsigned long long>(frame.page().end),
            model.size(),static_cast<long long>(frame.editor()->send(SCI_GETLENGTH)),
            static_cast<unsigned long long>(frame.overview()->source() ? frame.overview()->source()->total : 0),
            static_cast<unsigned long long>(frame.document()->lineCount()),frame.document()->version().c_str(),
            frame.overview()->source() ? frame.overview()->source()->version.c_str() : "",
            static_cast<unsigned long long>(frame.selectionCaret()),static_cast<unsigned long long>(frame.viewportRow()));
    require(frame.page().end == model.size() && frame.editor()->send(SCI_GETLENGTH) <= DiskDocument::PageBytes &&
        currentMap,"multi-batch backlog drains with bounded pages and refreshes the current screen-row map");
    frame.editor()->send(SCI_SETWRAPMODE,SC_WRAP_NONE); await(frame);
    require(frame.overview()->source() && !frame.overview()->source()->byteAxis &&
        frame.overview()->source()->version == frame.document()->version() &&
        frame.overview()->source()->total == frame.document()->lineCount(),
        "followed map switches to current logical lines when wrapping is disabled");
    frame.editor()->send(SCI_SETWRAPMODE,SC_WRAP_CHAR); await(frame);
    require(frame.screenLayout() && frame.overview()->source() &&
        frame.overview()->source()->version == frame.document()->version() &&
        frame.overview()->source()->total == frame.screenLayout()->rowCount(),
        "followed map returns to current screen rows when wrapping is restored");
    frame.setMap(false);
    frame.scrollTo(30); await(frame);
    const auto row = frame.viewportRow(),caret = frame.selectionCaret();
    writeLog(addition); model += addition; frame.pollFollowing(true); await(frame);
    require(frame.viewportRow() == row && frame.selectionCaret() == caret,"scrolling off EOF pauses viewport following");
    frame.setDual(true); await(frame);
    frame.activatePane(true); await(frame); frame.scrollTo(200); await(frame);
    frame.activatePane(false); await(frame);
    const auto state = frame.sessionState();
    require(state.following,"session captures monitoring flag");
    frame.setFollowing(false); require(!frame.editor()->send(SCI_GETREADONLY),"stop restores previous writable state");
    frame.restoreSession(state); await(frame);
    require(frame.following() && frame.viewportRow() == row && frame.editor()->send(SCI_GETREADONLY),
        "session resumes follow without moving reader to tail");
    writeLog(addition); model += addition; frame.pollFollowing(true); await(frame);
    const auto after = frame.sessionState();
    require(after.views[1].begin == state.views[1].begin && after.views[1].firstLine == state.views[1].firstLine &&
        frame.views()->secondary()->send(SCI_GETREADONLY),"other pane refresh keeps independent reader position");
    frame.setFollowing(false); frame.dispatchCommand(CmdReadOnly); frame.setFollowing(true,false); await(frame);
    frame.setFollowing(false);
    require(frame.editor()->send(SCI_GETREADONLY),"stop preserves preexisting read-only preference");
    frame.dispatchCommand(CmdReadOnly);
    frame.editor()->send(SCI_ADDTEXT,1,reinterpret_cast<intptr_t>("x"));
    frame.setFollowing(true); require(!frame.following() && frame.hasUnsavedChanges(),"dirty page refuses monitoring");
    frame.editor()->send(SCI_UNDO); await(frame);
    frame.setFollowing(true); await(frame);
    fs::rename(path,root/"old-log.txt");
    std::string encoded,error; require(TextEncoding::encode("轮转🙂\n","UTF-16 LE",encoded,error),error.c_str());
    writeLog(encoded,false); frame.pollFollowing(true); await(frame);
    require(frame.following() && frame.document()->encoding() == "UTF-16 LE" &&
        frame.page().text == "轮转🙂\n" && frame.selectionCaret() == encoded.size(),
        ("rotated encoding refreshes real control and follows new EOF: following="+std::to_string(frame.following())+
         " codec="+frame.document()->encoding()+" page="+std::to_string(frame.page().begin)+":"+std::to_string(frame.page().end)+
         " caret="+std::to_string(frame.selectionCaret())+" text="+frame.page().text).c_str());
    fs::remove(path); frame.pollFollowing(true); await(frame);
    require(!frame.following() && !frame.editor()->send(SCI_GETREADONLY) && frame.page().text == "轮转🙂\n",
        "missing file stops monitoring and retains last complete page");
    writeLog("cancel follow\n",false);
    DiskEditorFrame cancelled(&parent,path.u8string(),(root/"cancel-cache").u8string()); await(cancelled);
    auto cancelCompletedWorker = [&] {
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while (!cancelled.backgroundDone() && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        require(cancelled.backgroundDone(),"follow worker completes before delayed cancellation");
        for (auto *child : cancelled.GetChildren()) if (auto *button = dynamic_cast<wxButton *>(child);
                button && button->GetLabel() == "取消后台任务") {
            wxCommandEvent event(wxEVT_BUTTON,button->GetId()); button->GetEventHandler()->ProcessEvent(event);
        }
        await(cancelled);
    };
    cancelled.setFollowing(true); cancelCompletedWorker();
    require(!cancelled.following() && !cancelled.editor()->send(SCI_GETREADONLY),
        "late cancellation of follow startup stops the reader before UI publication");
    cancelled.setFollowing(true);
    const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(10);
    while (!cancelled.backgroundDone() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    require(cancelled.backgroundDone(),"second follow startup finishes");
    cancelled.poll(); // Publishes startup and starts the bounded tail projection.
    cancelCompletedWorker();
    require(!cancelled.following() && !cancelled.editor()->send(SCI_GETREADONLY) &&
        cancelled.page().text == "cancel follow\n" && !cancelled.hasUnsavedChanges(),
        "late cancellation of tail projection restores writable state and retains clean content");
    cancelled.setFollowing(true); await(cancelled);
    writeLog("published\n"); cancelled.pollFollowing(true); cancelCompletedWorker();
    require(!cancelled.following() && !cancelled.editor()->send(SCI_GETREADONLY) &&
        cancelled.page().text == "cancel follow\npublished\n" && !cancelled.hasUnsavedChanges(),
        "late cancellation retains and displays already published log bytes exactly once");
}
