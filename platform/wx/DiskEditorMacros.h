#pragma once
#include <fstream>
#include <sstream>
#include <wx/numdlg.h>
#include <wx/weakref.h>

inline void DiskEditorFrame::createMacroMenu() {
    auto *bar = new wxMenuBar;
    createSelectionMenu(bar);
    createTransformMenu(bar);
    createPaneMenu(bar);
    createBookmarkMenu(bar);
    auto *menu = new wxMenu;
    auto action = [&](const char *label,const std::function<void()> &run) {
        const int id = wxWindow::NewControlId();
        menu->Append(id,DiskEditorUI::wide(label));
        Bind(wxEVT_MENU,[this,run](wxCommandEvent &) { if (!busy()) run(); },id);
    };
    action("开始录制\tCtrl+Shift+R",[this] { startMacro(); });
    action("停止录制",[this] { stopMacro(); });
    action("回放\tCtrl+Shift+P",[this] { macroUiCommand(CmdMacroPlay); });
    action("重复运行…",[this] {
        if (hostCommand_) { macroUiCommand(CmdMacroRepeat); return; }
        LanguageWindow<wxNumberEntryDialog> dialog(this,"重复运行当前宏","次数","重复宏",1,1,limits_.macroSteps);
        const auto count = dialog.ShowModal()==wxID_OK ? dialog.GetValue() : -1;
        if (count > 0) playMacro(static_cast<int>(count));
    });
    action("运行到文件尾",[this] { macroUiCommand(CmdMacroToEnd); });
    menu->AppendSeparator();
    action("命名保存…",[this] { macroFileCommand(CmdMacroName); });
    action("运行已保存的宏…",[this] { macroFileCommand(CmdMacroLibrary); });
    action("删除已保存的宏…",[this] { macroFileCommand(CmdMacroDelete); });
    menu->AppendSeparator();
    action("导入宏文件…",[this] { macroFileCommand(CmdMacroLoad); });
    action("导出宏文件…",[this] { macroFileCommand(CmdMacroSave); });
    bar->Append(menu,"宏");
    commands_ = std::make_unique<wxMenu>();
    while (bar->GetMenuCount()) {
        const auto label = bar->GetMenuLabel(0);
        commands_->AppendSubMenu(bar->Remove(0),label);
    }
    delete bar;
}

inline void DiskEditorFrame::macroFileCommand(int command) {
    if (hostCommand_) { macroUiCommand(command); return; }
    if (command == CmdMacroSave) {
        stopMacro();
        if (macro_.empty()) { showError("没有可保存的宏。"); return; }
        wxFileDialog dialog(this,"导出宏",{},"macro.nsm","NotepadSharp 宏|*.nsm",wxFD_SAVE|wxFD_OVERWRITE_PROMPT);
        if (dialog.ShowModal() != wxID_OK) return;
        std::ostringstream out; App::writeMacroSteps(out,macro_); std::string error;
        if (!writeFileAtomic(DiskEditorUI::utf8(dialog.GetPath()),out.str(),error)) showError(error);
    } else if (command == CmdMacroLoad) {
        wxFileDialog dialog(this,"导入宏",{},{},"宏文件|*.nsm;*.xml|所有文件|*",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
        if (dialog.ShowModal() != wxID_OK) return;
        std::vector<NamedMacro> imported; std::string error;
        if (!App::readMacroFile(DiskEditorUI::utf8(dialog.GetPath()),imported,error,limits_)) { showError(error); return; }
        size_t selected = 0;
        if (imported.size() > 1) {
            wxArrayString names; for (const auto &m : imported) names.Add(DiskEditorUI::wide(m.name));
            LanguageWindow<wxSingleChoiceDialog> choice(this,"选择要载入的宏","导入宏",names);
            if (choice.ShowModal() != wxID_OK || choice.GetSelection() < 0) return;
            selected = static_cast<size_t>(choice.GetSelection());
        }
        if (!setMacro(imported[selected].steps)) { showError("宏动作超过预算或无效。"); return; }
        SetStatusText("宏已载入。");
    } else if (command == CmdMacroName) {
        LanguageWindow<wxTextEntryDialog> dialog(this,"输入共享宏库中的名称","保存宏");
        if (dialog.ShowModal() == wxID_OK && !saveNamedMacro(DiskEditorUI::utf8(dialog.GetValue())))
            showError("无法保存：请检查名称、宏资源预算和配置目录写锁。");
    } else {
        if (!application_) { showError("当前窗口未连接应用宏库。"); return; }
        const auto names = application_->macroNames(); wxArrayString choices;
        for (const auto &name : names) choices.Add(DiskEditorUI::wide(name));
        LanguageWindow<wxSingleChoiceDialog> dialog(this,command == CmdMacroDelete ? "选择要删除的宏" : "选择要运行的宏","共享宏库",choices);
        if (dialog.ShowModal() != wxID_OK || dialog.GetSelection() < 0) return;
        const auto &name = names[static_cast<size_t>(dialog.GetSelection())];
        if (command == CmdMacroDelete) {
            if (!application_->deleteNamedMacro(name)) showError("无法删除宏：配置目录不可写或宏库超过预算。");
        } else if (!runNamedMacro(name)) showError(macroError_);
    }
}

inline void DiskEditorFrame::appendMacro(MacroStep step) {
    if (!recording_ || playing_ || loadingPage_) return;
    if (sharedMacroRecording_ && application_) { application_->recordExternalMacroStep(std::move(step)); return; }
    const auto budget = ResourceLimits::mib(recordingLimits_.macroMemoryMiB);
    if (macroBytes_ > budget || step.memoryBytes() > budget-macroBytes_) {
        stopMacro(); SetStatusText("宏录制超过设置中的内存预算，录制停止。"); return;
    }
    macroBytes_ += step.memoryBytes(); macro_.push_back(std::move(step));
}
inline void DiskEditorFrame::recordNavigation(uint64_t line,uint64_t column) {
    if (!line || column > static_cast<uint64_t>(INTPTR_MAX)) return;
    MacroStep step; step.kind = 4; step.w = line; step.l = static_cast<intptr_t>(column);
    appendMacro(std::move(step));
}
inline void DiskEditorFrame::recordSearch(const DiskSearchRequest &request) {
    MacroStep step; step.kind = 2;
    auto &q = step.query; q.cancelled = false; q.find = request.pattern; q.replace = request.replacement;
    q.regex = request.options.regex; q.matchCase = request.options.matchCase; q.wholeWord = request.options.wholeWord;
    q.dotMatchesNewline = request.options.dotAll; q.wrapAround = request.options.wrap;
    q.unicode = request.options.unicode; q.extended = request.options.extended;
    q.inSelection = request.inSelection;
    q.purge = request.purge; q.markLine = request.markLine;
    using Action = DiskSearchRequest::Action;
    switch (request.action) {
    case Action::Next: q.action = FindAction::Next; break;
    case Action::Previous: q.action = FindAction::Previous; q.backwards = true; break;
    case Action::Count: q.action = FindAction::Count; break;
    case Action::All: q.action = FindAction::FindAllCurrent; break;
    case Action::ReplaceOne: q.action = FindAction::ReplaceOne; break;
    case Action::ReplaceAll: q.action = FindAction::ReplaceAll; break;
    case Action::Mark: q.action = FindAction::MarkAll; break;
    case Action::ClearMarks: q.action = FindAction::ClearMarks; break;
    }
    appendMacro(std::move(step));
}
inline bool DiskEditorFrame::saveNamedMacro(const std::string &name) {
    if (busy_ || playing_) return false;
    stopMacro(); return application_ && application_->saveNamedMacro(name,macro_);
}
inline bool DiskEditorFrame::setMacro(const std::vector<MacroStep> &steps) {
    if (busy_ || playing_ || !App::validateMacroSteps(steps,limits_)) return false;
    stopMacro(); macro_ = steps; macroBytes_ = 0;
    for (const auto &step : macro_) macroBytes_ += step.memoryBytes();
    return true;
}
inline bool DiskEditorFrame::runNamedMacro(const std::string &name,int repetitions) {
    if (hostCommand_ && application_) return application_->runNamedMacro(name,repetitions);
    std::vector<MacroStep> steps;
    if (!application_ || !application_->namedMacro(name,steps)) {
        macroError_ = "无法读取命名宏或窗口正忙。"; return false;
    }
    return playMacroSteps(steps,repetitions);
}
inline bool DiskEditorFrame::macroSearch(const FindRequest &query,DiskSearchRequest &request,std::string &error) const {
    if (query.action == FindAction::FindAllOpen || query.action == FindAction::ReplaceAllOpen ||
        query.action == FindAction::FindFiles || query.action == FindAction::ReplaceFiles ||
        query.action == FindAction::FindProjects || query.action == FindAction::ReplaceProjects) {
        if (!application_) { error = "跨文档搜索宏需要主窗口。"; return false; }
        PreparedSearch prepared;
        return prepareSearch(query,prepared,error,query.action == FindAction::ReplaceAllOpen ||
            query.action == FindAction::ReplaceFiles || query.action == FindAction::ReplaceProjects);
    }
    if (hex_) {
        error = "分页宏搜索需要文本模式。"; return false;
    }
    using Action = DiskSearchRequest::Action;
    switch (query.action) {
    case FindAction::Next: request.action = query.backwards ? Action::Previous : Action::Next; break;
    case FindAction::Previous: request.action = Action::Previous; break;
    case FindAction::Count: request.action = Action::Count; break;
    case FindAction::FindAllCurrent: request.action = Action::All; break;
    case FindAction::ReplaceOne: request.action = Action::ReplaceOne; break;
    case FindAction::ReplaceAll: request.action = Action::ReplaceAll; break;
    case FindAction::MarkAll: request.action = Action::Mark; break;
    case FindAction::ClearMarks: request.action = Action::ClearMarks; break;
    default: error = "分页宏尚不支持此搜索/标记动作。"; return false;
    }
    PreparedSearch prepared;
    if (query.action != FindAction::ClearMarks && !prepareSearch(query,prepared,error,true)) return false;
    request.pattern = query.find; request.replacement = query.replace;
    request.options.regex = query.regex; request.options.matchCase = query.matchCase;
    request.options.wholeWord = query.wholeWord; request.options.wrap = query.wrapAround;
    request.options.dotAll = query.dotMatchesNewline;
    request.options.unicode = query.unicode; request.options.extended = query.extended;
    request.inSelection = query.inSelection;
    request.purge = query.purge; request.markLine = query.markLine;
    return true;
}
inline bool DiskEditorFrame::preflightMacro(const std::vector<MacroStep> &steps,std::string &error) const {
    if (steps.empty() || !App::validateMacroSteps(steps,limits_)) { error = "宏为空、超过预算或包含无效动作。"; return false; }
    for (size_t i = 0;i < steps.size();++i) {
        const auto &step = steps[i]; std::string failure;
        if (step.kind == 4 && hex_) failure = "行列定位需要文本模式。";
        if (hex_ && (step.kind == 3 || diskTransformCommand(diskMacroCommand(step)) ||
            diskNativeLineCommand(diskMacroCommand(step)) || diskBookmarkCommand(diskMacroCommand(step))))
            failure = "文本处理需要文本模式。";
        if (hex_ && step.text.size() > draftBudget()) failure = "单步文本超过分页编辑内存预算。";
        if (step.kind == 2) { DiskSearchRequest request; macroSearch(step.query,request,failure); }
        if (!failure.empty()) { error = "第 "+std::to_string(i+1)+" 步："+failure+" 宏未执行。"; return false; }
    }
    return true;
}
inline void DiskEditorFrame::playMacro(int repetitions,bool untilEnd) {
    playMacroSteps(macro_,repetitions,untilEnd);
}
inline bool DiskEditorFrame::playMacroSteps(const std::vector<MacroStep> &steps,int repetitions,bool untilEnd) {
    if (busy_ || playing_ || !document_) { macroError_ = "分页窗口正在处理任务或尚未打开文档。"; return false; }
    if (hostCommand_ && application_ && !application_->macroPlaying()) {
        wxWeakRef<DiskEditorFrame> live(this);
        auto *application = application_;
        const auto playback = steps;
        const bool success = application->playMacroSteps(playback,repetitions,untilEnd);
        // A host command may close the page which initiated playback.
        if (live) live->macroError_ = application->macroPlaybackError();
        return success;
    }
    stopMacro(); macroError_.clear();
    if (repetitions < 1) macroError_ = "重复次数应大于零。";
    else preflightMacro(steps,macroError_);
    if (!macroError_.empty()) { SetStatusText(DiskEditorUI::wide(macroError_)); return false; }
    playbackSteps_ = steps;
    macroGlobal_ = hostMacroGroupRequested_ || selectionValid_ || untilEnd || std::any_of(playbackSteps_.begin(),playbackSteps_.end(),[](const auto &s) {
        const auto command = diskMacroCommand(s);
        return s.kind == 2 || s.kind == 3 || s.kind == 4 || diskTransformCommand(command) || diskNativeLineCommand(command) ||
            diskBookmarkCommand(command) ||
            occurrenceCommandId(command) || beginEndCommandId(command) || markCommandId(command) ||
            command == CmdCopy || command == CmdCut || command == CmdDelete || command == CmdSelectAll || (s.kind == 0 &&
             (diskNavigationMessage(s.message) || diskNativeEditMessage(s.message) || DiskDisplay::message(s.message) ||
              diskTextEditMessage(s.message) || s.message == SCI_SELECTALL || s.message == SCI_PASTE ||
             s.message == SCI_SEARCHANCHOR || s.message == SCI_SEARCHNEXT || s.message == SCI_SEARCHPREV));
    });
    playing_ = true; macroReady_ = false; macroIndex_ = macroActions_ = 0; macroIteration_ = 0;
    macroLimits_ = limits_;
    macroRepetitions_ = repetitions; macroUntilEnd_ = untilEnd;
    macroDeadline_ = std::chrono::steady_clock::now()+std::chrono::milliseconds(macroLimits_.macroTimeMs);
    macroInitialSize_ = document_->size(); macroBefore_ = currentOffset(); progress_.cancel = false;
    auto begin = [this] {
        if (hostMacroGroupRequested_ && !hostMacroGroup_) {
            document_->beginUndoAction(); hostMacroGroup_ = true;
        }
        if (macroGlobal_) { document_->beginUndoAction(); macroGroup_ = true; }
        macroReady_ = true; advanceMacro();
    };
    if (macroGlobal_) applyPage(begin); else begin();
    if (!busy_ && !macroError_.empty()) finishMacro(macroError_);
    return macroError_.empty();
}
inline void DiskEditorFrame::finishMacro(const std::string &error) {
    macroCommandDispatch_ = false; macroExternalSearch_ = false;
    std::string message = error;
    if (macroGroup_ && pageDirty() && !macroFinishing_) {
        macroFinishing_ = true; macroReady_ = false;
        applyPage([this,message] { finishMacro(message); });
        if (busy_ || !playing_) return;
        message += " 当前页草稿未写入恢复区："+macroError_;
    }
    macroFinishing_ = false;
    macroError_ = message;
    if (macroGroup_) { document_->endUndoAction(); macroGroup_ = false; }
    playing_ = macroReady_ = false; enable(true);
    playbackSteps_.clear();
    if (document_) updateTitle();
    SetStatusText(DiskEditorUI::wide(message.empty() ? "宏回放完成。" : message));
}
inline void DiskEditorFrame::advanceMacro() {
    if (!playing_ || busy_ || !macroReady_) return;
    macroCommandDispatch_ = false;
    if (macroExternalSearch_) {
        application_->pollBackground();
        if (application_->macroSearchBusy()) {
            if (std::chrono::steady_clock::now() > macroDeadline_ || progress_.cancel) application_->cancelBackground();
            return;
        }
        macroExternalSearch_ = false;
        macroError_ = application_->macroSearchError();
    }
    if (!macroError_.empty()) { finishMacro(macroError_); return; }
    if (progress_.cancel || std::chrono::steady_clock::now() > macroDeadline_ ||
        macroActions_ >= static_cast<size_t>(macroLimits_.macroSteps) ||
        document_->size() > macroInitialSize_+ResourceLimits::mib(macroLimits_.macroGrowthMiB)) {
        finishMacro("宏已停止：已取消或达到时间、动作数、增长资源限额；已执行修改可撤销。"); return;
    }
    auto *view = views_->activeView();
    view->send(SCI_BEGINUNDOACTION);
    const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(2);
    while (macroIteration_ < macroRepetitions_) {
        if (macroIndex_ == playbackSteps_.size()) {
            ++macroIteration_; macroIndex_ = 0;
            if (macroUntilEnd_) {
                const auto position = currentOffset();
                if (position >= document_->size()) break;
                if (position <= macroBefore_) { macroError_ = "宏未向文件尾推进，已停止；已执行修改可撤销。"; break; }
                macroBefore_ = position;
            }
            if (macroIteration_ == macroRepetitions_) break;
        }
        if (++macroActions_ > static_cast<size_t>(macroLimits_.macroSteps)) {
            macroError_ = "宏已达到动作数资源限额，已执行修改可撤销。"; break;
        }
        if (std::chrono::steady_clock::now() > deadline) {
            --macroActions_; view->send(SCI_ENDUNDOACTION); return;
        }
        const auto &step = playbackSteps_[macroIndex_++];
        const auto command = diskMacroCommand(step);
        if (step.kind == 1 && (command == CmdIndentGuides || command == CmdWrapSymbols ||
            command == CmdMenuIndent || command == CmdMenuUnindent ||
            command == CmdCopyBinary || command == CmdCutBinary || command == CmdPasteBinary ||
            command == CmdRedact || command == CmdRedactBullet || command == CmdPasteHtml || command == CmdPasteRtf ||
            command == CmdTextRTL || command == CmdTextLTR || command == CmdNonPrinting || command == CmdControlCharacters ||
            command == CmdReadOnlyAll || command == CmdClearReadOnlyAll ||
            command == CmdWrap || command == CmdWhitespace || command == CmdEol ||
            command == CmdZoomIn || command == CmdZoomOut || command == CmdZoomReset || command == CmdReadOnly || command == CmdSystemReadOnly ||
            command == CmdFoldAll || command == CmdUnfoldAll || command == CmdFoldCurrent || command == CmdUnfoldCurrent ||
            command == CmdHideLines || command == CmdShowAllLines || command == CmdEncodingUtf8 ||
            command == CmdEncodingUtf8Bom || command == CmdEncodingUtf16LE || command == CmdEncodingUtf16BE)) {
            view->send(SCI_ENDUNDOACTION); macroCommandDispatch_ = true; dispatchCommand(command); return;
        }
        if (step.kind == 1 && (command == CmdCopyAllNames || command == CmdCopyAllPaths)) {
            if (!hostCommand_) { macroError_ = "复制全部文件列表需要从主窗口回放。"; break; }
            hostCommand_(command); continue;
        }
        if (step.kind == 1 && (command == CmdCopyFullPath || command == CmdCopyFileName || command == CmdCopyDirectory)) {
            const auto path = std::filesystem::u8path(document_->path());
            const auto value = command == CmdCopyFullPath ? path.u8string() :
                command == CmdCopyFileName ? path.filename().u8string() : path.parent_path().u8string();
            if (!wxTheClipboard->Open()) { macroError_ = "无法打开剪贴板。"; break; }
            const bool copied = wxTheClipboard->SetData(new wxTextDataObject(DiskEditorUI::wide(value)));
            wxTheClipboard->Close();
            if (!copied) { macroError_ = "无法复制路径。"; break; }
            continue;
        }
        if (!hex_ && step.kind == 0 && step.message == SCI_PASTE) {
            view->send(SCI_ENDUNDOACTION); pasteSelection(); return;
        }
        if (!hex_ && step.kind == 0 && DiskDisplay::message(step.message)) {
            view->send(SCI_ENDUNDOACTION); displayNavigation(step.message); return;
        }
        if (!hex_ && step.kind == 0 && (step.message == SCI_SEARCHANCHOR ||
                step.message == SCI_SEARCHNEXT || step.message == SCI_SEARCHPREV)) {
            view->send(SCI_ENDUNDOACTION); nativeSearch(step); return;
        }
        if (!hex_ && step.kind == 0 && diskTextEditMessage(step.message)) {
            view->send(SCI_ENDUNDOACTION); nativeTextEdit(step); return;
        }
        if (!hex_ && step.kind == 0 && (diskNavigationMessage(step.message) || diskNativeEditMessage(step.message))) {
            view->send(SCI_ENDUNDOACTION); nativeNavigation(step.message,step.w); return;
        }
        if (command == CmdSelectAll) {
            view->send(SCI_ENDUNDOACTION); selectAll(); return;
        }
        if (command == CmdGotoBrace || command == CmdSelectBrace) {
            view->send(SCI_ENDUNDOACTION); braceCommand(command); return;
        }
        if (occurrenceCommandId(command) ||
            (step.kind == 0 && (step.message == SCI_MULTIPLESELECTADDNEXT || step.message == SCI_MULTIPLESELECTADDEACH))) {
            view->send(SCI_ENDUNDOACTION);
            occurrenceCommand(occurrenceCommandId(command) ? command :
                step.message == SCI_MULTIPLESELECTADDNEXT ? CmdSelectNextOccurrence : CmdSelectAllOccurrences); return;
        }
        if (beginEndCommandId(command) || markCommandId(command)) {
            view->send(SCI_ENDUNDOACTION);
            if (beginEndCommandId(command)) beginEndSelection(command); else markCommand(command);
            return;
        }
        if (diskBookmarkCommand(command)) {
            view->send(SCI_ENDUNDOACTION); bookmarkCommand(command); return;
        }
        if (step.kind == 3 || diskTransformCommand(command) || diskNativeLineCommand(command)) {
            view->send(SCI_ENDUNDOACTION);
            if (step.kind == 3) insertColumn(step.column); else transformText(command);
            return;
        }
        if (command == CmdCopy || command == CmdCut || command == CmdDelete) {
            view->send(SCI_ENDUNDOACTION);
            if (command == CmdDelete) replaceSelectionText({}); else copySelection(command == CmdCut);
            return;
        }
        if (step.kind == 2 || step.kind == 4 || (step.kind == 0 &&
            (step.message == SCI_GOTOLINE || step.message == SCI_DOCUMENTSTART || step.message == SCI_DOCUMENTEND))) {
            view->send(SCI_ENDUNDOACTION);
            if (step.kind == 2) {
                DiskSearchRequest request; macroSearch(step.query,request,macroError_);
                const auto action = step.query.action;
                if (macroError_.empty() && (action == FindAction::FindAllOpen || action == FindAction::ReplaceAllOpen ||
                    action == FindAction::FindFiles || action == FindAction::ReplaceFiles ||
                    action == FindAction::FindProjects || action == FindAction::ReplaceProjects)) {
                    macroExternalSearch_ = true;
                    if (!application_->executeMacroSearch(step.query)) {
                        macroError_ = application_->macroSearchError(); macroExternalSearch_ = false;
                    }
                } else if (macroError_.empty()) search(request,false);
            } else if (step.kind == 4) gotoLine(step.w,static_cast<uint64_t>(step.l));
            else if (step.message == SCI_GOTOLINE) gotoLine(step.w+1);
            else navigate(step.message == SCI_DOCUMENTSTART ? document_->contentStart() : document_->size());
            return;
        }
        const unsigned message = step.message;
        const auto selection = selectionRange();
        if ((selection.begin < page_.begin || selection.end > page_.end) &&
             step.kind == 1) {
            macroError_ = "此导航或书签动作尚未接通全文选区；当前步骤未执行。"; break;
        }
        const auto length = view->send(SCI_GETLENGTH);
        const auto removed = message == SCI_REPLACESEL ? view->send(SCI_GETSELECTIONEND)-view->send(SCI_GETSELECTIONSTART) : 0;
        if (App::macroTextMessage(message) && message != SCI_SEARCHNEXT && message != SCI_SEARCHPREV &&
            length-removed+static_cast<intptr_t>(step.text.size()) > static_cast<intptr_t>(draftBudget())) {
            macroError_ = "宏单页文本将超过分页编辑内存预算，当前步骤未执行。"; break;
        }
        if (step.kind == 1 || step.kind == 3) {
            auto settings = application_ ? application_->settings() : EditorSettings{};
            settings.resources = macroLimits_;
            App::executeEditorMacro(step,[view](unsigned m,uintptr_t w,intptr_t l) { return view->send(m,w,l); },
                document_->path(),settings,macroError_,&syntaxConfiguration_);
        } else view->send(message,step.w,App::macroTextMessage(message) ? reinterpret_cast<intptr_t>(step.text.c_str()) : step.l);
        if (view->send(SCI_GETLENGTH) > static_cast<intptr_t>(draftBudget())) {
            view->send(SCI_ENDUNDOACTION); view->send(SCI_UNDO);
            finishMacro("宏单页超过分页编辑内存预算，本批页编辑已撤销。"); return;
        }
        if (!macroError_.empty()) break;
    }
    view->send(SCI_ENDUNDOACTION);
    if (!macroError_.empty()) { finishMacro(macroError_); return; }
    macroReady_ = false;
    if (macroGlobal_) applyPage([this] { finishMacro(); }); else finishMacro();
    if (!busy_ && !macroError_.empty()) finishMacro(macroError_);
}
