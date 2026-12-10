#pragma once

inline bool DiskEditorFrame::dispatchCommand(int command) {
    if (application_ && application_->savingForbidden() &&
        (command == CmdReadOnly || command == CmdClearReadOnlyAll || command == CmdSave ||
         command == CmdSaveAs || command == CmdSaveCopy || command == CmdSaveAll)) {
        SetStatusText("此实例启动时禁止解除只读或保存。"); return true;
    }
    if ((application_ && (command == CmdWhitespace || command == CmdEol)) ||
        command == CmdIndentGuides || command == CmdWrapSymbols || command == CmdNonPrinting ||
        command == CmdControlCharacters || command == CmdAllSymbols ||
        command == CmdReadOnlyAll || command == CmdClearReadOnlyAll) {
        if (application_) application_->onCommand(static_cast<Command>(command));
        if (command == CmdReadOnlyAll || command == CmdClearReadOnlyAll) setUserReadOnly(command == CmdReadOnlyAll);
        else applyViewPreferences();
        return true;
    }
    if (command == CmdEncodingAll) {
        if (hostCommand_) { hostCommand_(command); return true; }
        SetStatusText("批量编码转换需要从主窗口调用。"); return true;
    }
    if ((command >= CmdOpenUrl && command <= CmdSearchEngine) || (command >= CmdBrowserFirefox && command <= CmdBrowserIE)) {
        if (hostCommand_) hostCommand_(command);
        return true;
    }
    if ((command == CmdUndo || command == CmdRedo) && !shutdownPrepared_ && document_) {
        editor_->send(command == CmdRedo ? SCI_REDO : SCI_UNDO); return true;
    }
    if ((busy() && !(playing_ && macroCommandDispatch_ && !busy_ && !syntaxActive_)) || shutdownPrepared_ || !document_) {
        SetStatusText("请等待或取消当前分页任务。"); return true;
    }
    if (command >= CmdLanguageBase && command < CmdLanguageBase+languageChoiceCount && application_) {
        languageFromMenu_ = command != CmdLanguageBase;
        rebuildSyntax(application_->syntaxForPath(path().empty() ? bufferName() : path(),
            command == CmdLanguageBase ? -1 : command-CmdLanguageBase));
        return true;
    }
    if (command >= CmdFoldLevel1 && command <= CmdUnfoldLevel8) {
        const bool expand = command >= CmdUnfoldLevel1;
        foldAllSyntax(command-(expand ? CmdUnfoldLevel1 : CmdFoldLevel1),expand); return true;
    }
    if (command >= CmdOriginalEncodingBase && command <= CmdOriginalEncodingBase+68) {
        const auto action = nppEncodingCommand(command,application_ ? application_->settings() : EditorSettings{});
        if (action.encoding.empty()) SetStatusText("原版编码命令无效。");
        else if (action.reload) reinterpretAs(action.encoding,true);
        else convertEncoding(action.encoding,action.mode);
        return true;
    }
    if (occurrenceCommandId(command)) { occurrenceCommand(static_cast<Command>(command)); return true; }
    if (beginEndCommandId(command)) { beginEndSelection(static_cast<Command>(command)); return true; }
    if (markCommandId(command)) { markCommand(static_cast<Command>(command)); return true; }
    if (command == CmdIncrementalFind && hostCommand_) { hostCommand_(command); return true; }
    if (command >= CmdSortDecimalCommaAsc && command <= CmdDateTimeCustom) {
        transformText(static_cast<Command>(command)); return true;
    }
    switch (command) {
    case CmdMenuIndent: case CmdMenuUnindent:
        nativeNavigation(command == CmdMenuIndent ? SCI_TAB : SCI_BACKTAB,0,true); break;
    case CmdNextChange: case CmdPrevChange: case CmdClearChangeHistory:
        changeHistoryCommand(static_cast<Command>(command)); break;
    case CmdCopyBinary: case CmdCutBinary: case CmdPasteBinary: {
        if (hex_) { showError("请在文本视图使用二进制内容命令。"); break; }
        if (command != CmdCopyBinary && editor_->send(SCI_GETREADONLY)) break;
        MacroStep step; step.kind = 1; step.message = command;
        if (command == CmdPasteBinary) {
            std::string error;
            if (!BinaryClipboard::read(step.text,
                ResourceLimits::mib((playing_ ? macroLimits_ : limits_).selectionTextMiB),error)) {
                if (!error.empty()) showError(error);
                break;
            }
        }
        MacroStep recorded; recorded.kind = 1; recorded.message = command; appendMacro(recorded);
        nativeMultiple(step); break;
    }
    case CmdRedact: case CmdRedactBullet: {
        MacroStep step; step.kind = 1; step.message = command;
        appendMacro(step); nativeMultiple(step); break;
    }
    case CmdPasteHtml: case CmdPasteRtf: {
        std::string bytes,error;
        if (!NativePaste::rawFormat(command == CmdPasteHtml,bytes,
            ResourceLimits::mib((playing_ ? macroLimits_ : limits_).selectionTextMiB),error)) {
            if (!error.empty()) showError(error); break;
        }
        MacroStep recorded; recorded.kind = 1; recorded.message = command; appendMacro(recorded);
        MacroStep insert; insert.message = SCI_REPLACESEL; insert.text = std::move(bytes);
        nativeMultiple(insert); break;
    }
    case CmdMonitorFile: setFollowing(!following_); break;
    case CmdSave: save(); break;
    case CmdSaveAs: save(true); break;
    case CmdSaveCopy: {
        const auto target = chooseFilePath(nativeCommandString(application_ ? application_->settings() : EditorSettings{},
            CmdSaveCopy,"保存副本"),true,bufferName());
        if (target.empty()) break;
        applyPage([this,target] {
            start([this,target] { document_->saveCopy(target,progress_,error_); },
                [this] { if (error_.empty()) SetStatusText("副本已保存，当前文档保持原路径与修改状态。"); });
        });
        break;
    }
    case CmdReload: reloadSource(); break;
    case CmdRenameFile: {
        if (following_) { SetStatusText("请先停止日志跟随。"); break; }
        if (path().empty()) {
            std::string name,trimmed;
            const auto settings = application_ ? application_->settings() : EditorSettings{};
            if (promptNativeTabName(this,settings,bufferName(),name) && name != bufferName() &&
                application_ && application_->validateTabName(name,trimmed)) {
                bufferName_ = trimmed; tabRenamed_ = true; updateTitle();
                rebuildSyntax(preferredSyntax(true));
            }
            break;
        }
        const auto target = chooseFilePath(nativeCommandString(application_ ? application_->settings() : EditorSettings{},
            CmdRenameFile,"重命名文件"),true,std::filesystem::u8path(path()).filename().u8string());
        if (target.empty()) break;
        applyPage([this,target] {
            start([this,target] { document_->renameSource(target,progress_,error_); },[this] {
                input_ = document_->path(); updateTitle();
                if (error_.empty()) observeExternalSource();
                if (error_.empty() && application_) rebuildSyntax(preferredSyntax(true));
            });
        });
        break;
    }
    case CmdDeleteFile:
        if (following_) { SetStatusText("请先停止日志跟随。"); break; }
        {
            const auto source = path();
            if (showNativeMessage(this,nativeMessage(application_ ? application_->settings() : EditorSettings{},
                "DoDeleteOrNot","移入回收站","将文件“$STR_REPLACE$”移入回收站并关闭此文件的所有视图？"
                "未保存的编辑将放弃。",0,&source),wxOK|wxCANCEL|wxICON_QUESTION) != wxID_OK) break;
        }
        trashSource();
        break;
    case CmdPinTab: pinned_ = !pinned_; updateTitle(); if (application_) application_->checkpoint(); break;
    case CmdTabColorNone: case CmdTabColor1: case CmdTabColor2: case CmdTabColor3: case CmdTabColor4: case CmdTabColor5: {
        tabColor_ = command == CmdTabColorNone ? -1 : TabColours::palette(command-CmdTabColor1);
        updateTitle(); if (application_) application_->checkpoint(); break;
    }
    case CmdTabColor: {
        wxArrayString choices; choices.Add("选择颜色"); choices.Add("清除颜色");
        LanguageWindow<wxSingleChoiceDialog> choice(this,"标签颜色","标签颜色",choices);
        if (choice.ShowModal() != wxID_OK) break;
        if (choice.GetSelection() == 1) tabColor_ = -1;
        else {
            wxColourDialog dialog(this);
            if (dialog.ShowModal() != wxID_OK) break;
            const auto colour = dialog.GetColourData().GetColour();
            tabColor_ = (colour.Red()<<16)|(colour.Green()<<8)|colour.Blue();
        }
        updateTitle(); if (application_) application_->checkpoint(); break;
    }
    case CmdSelectAll: selectAll(); break;
    case CmdCopy: copySelection(); break;
    case CmdCut: copySelection(true); break;
    case CmdPaste: pasteSelection(); break;
    case CmdDelete: replaceSelectionText({}); break;
    case CmdFind: case CmdReplace: case CmdMarkAll:
        if (hex_) showByteSearch(); else showSearch(command == CmdReplace); break;
    case CmdFindNext: case CmdFindPrev:
        if (hex_) {
            if (byteRequest_.pattern.empty()) showByteSearch();
            else { auto request = byteRequest_; request.action = command == CmdFindNext ?
                DiskSearchRequest::Action::Next : DiskSearchRequest::Action::Previous; searchBytes(request); }
        } else if (searchRequest_.pattern.empty()) showSearch();
        else { auto request = searchRequest_; request.action = command == CmdFindNext ?
            DiskSearchRequest::Action::Next : DiskSearchRequest::Action::Previous; search(request); }
        break;
    case CmdSetFindNext: case CmdSetFindPrevious: case CmdVolatileFindNext: case CmdVolatileFindPrevious:
        findSelection(command == CmdSetFindPrevious || command == CmdVolatileFindPrevious,
            command == CmdVolatileFindNext || command == CmdVolatileFindPrevious); break;
    case CmdFindCharacterRange: {
        CharacterRangeDialog dialog(this,{},application_ ? application_->settings() : EditorSettings{});
        if (dialog.ShowModal() == wxID_OK) findCharacterRange(dialog.request());
        break;
    }
    case CmdClearMarks: marks_.clear(); renderMarks(); break;
    case CmdGoto: {
        promptGoto();
        break;
    }
    case CmdPrint: printFull(false); break;
    case CmdPrintPreview: printFull(true); break;
    case CmdWrap: editor_->send(SCI_SETWRAPMODE,editor_->send(SCI_GETWRAPMODE) ? SC_WRAP_NONE : SC_WRAP_CHAR); break;
    case CmdZoomIn: editor_->send(SCI_ZOOMIN); break;
    case CmdZoomOut: editor_->send(SCI_ZOOMOUT); break;
    case CmdZoomReset: editor_->send(SCI_SETZOOM,0); break;
    case CmdTextRTL: case CmdTextLTR:
        views_->send(SCI_SETBIDIRECTIONAL,command == CmdTextRTL ? SC_BIDIRECTIONAL_R2L : SC_BIDIRECTIONAL_L2R); break;
    case CmdWhitespace: editor_->send(SCI_SETVIEWWS,editor_->send(SCI_GETVIEWWS) ? SCWS_INVISIBLE : SCWS_VISIBLEALWAYS); break;
    case CmdEol: editor_->send(SCI_SETVIEWEOL,!editor_->send(SCI_GETVIEWEOL)); break;
    case CmdLineNumbers: editor_->send(SCI_SETMARGINWIDTHN,0,editor_->send(SCI_GETMARGINWIDTHN,0) ? 0 : 140); break;
    case CmdReadOnly:
        if (following_) { SetStatusText("请先停止日志跟随。"); break; }
        readOnly_ = !readOnly_; enable(true); break;
    case CmdSystemReadOnly: {
        bool value = false; std::string error;
        if (!toggleFileReadOnly(path(),value,error)) showError(error);
        else { fileReadOnly_ = value; enable(true); }
        MacroStep step; step.kind = 1; step.message = command; appendMacro(step);
        break;
    }
    case CmdCompleteWord: completion(); break;
    case CmdCompleteApi: completion(false,false,1); break;
    case CmdCompleteDocumentWord: completion(false,false,2); break;
    case CmdCallTipPrevious: cycleCallTip(-1); break;
    case CmdCallTipNext: cycleCallTip(1); break;
    case CmdCompletePath: completePath(); break;
    case CmdImportApi: {
        if (!application_) break;
        wxFileDialog dialog(this,"导入当前语言 API 签名",{},{},"API 签名|*.api;*.txt|所有文件|*",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
        if (dialog.ShowModal() != wxID_OK) break;
        std::string error;
        if (!application_->importApiForLanguage(apiLanguage(),DiskEditorUI::utf8(dialog.GetPath()),error)) showError(error);
        else SetStatusText("API 签名已导入。");
        break;
    }
    case CmdCallTip: completion(true); break;
    case CmdAutoComplete:
        autoComplete_ = !autoComplete_;
        if (!autoComplete_) { editor_->send(SCI_AUTOCCANCEL); editor_->send(SCI_CALLTIPCANCEL); }
        break;
    case CmdGotoBrace: case CmdSelectBrace: braceCommand(command); break;
    case CmdToggleBookmark: case CmdNextBookmark: case CmdPrevBookmark: case CmdClearBookmarks:
    case CmdBookmarkCopy: case CmdBookmarkCut: case CmdBookmarkDelete: case CmdBookmarkKeep:
    case CmdBookmarkInvert: case CmdBookmarkPaste: bookmarkCommand(static_cast<Command>(command)); break;
    case CmdFoldCurrent: case CmdUnfoldCurrent: {
        if (!syntaxCurrent()) { rebuildSyntax(syntaxConfiguration_,[this,command](bool ok) { if (ok) dispatchCommand(command); }); break; }
        DiskDocument::Progress progress; std::string error; uint64_t position = 0,line = 0,begin = 0,end = 0; int level = 0;
        if (!syntax_->source()->utf8Position(selectionCaret(),position,progress,error) ||
            !syntax_->lineFromPosition(position,line,error) || !syntax_->line(line,begin,end,level,error)) break;
        if (!(level&SC_FOLDLEVELHEADERFLAG)) {
            const int childLevel = level&SC_FOLDLEVELNUMBERMASK;
            while (line) {
                --line;
                if (!syntax_->line(line,begin,end,level,error)) break;
                if ((level&SC_FOLDLEVELHEADERFLAG) && (level&SC_FOLDLEVELNUMBERMASK) < childLevel) break;
            }
        }
        if (!(level&SC_FOLDLEVELHEADERFLAG)) break;
        if (command == CmdUnfoldCurrent) { collapsedSyntax_.erase(line); renderSyntax(); }
        else if (!collapsedSyntax_.count(line)) {
            auto range = std::make_shared<CollapsedSyntax>(); const auto syntax = syntax_;
            start([this,syntax,line,range] { syntax->foldRange(line,range->begin,range->end,error_,&progress_); },
                [this,line,range] { if (error_.empty()) { collapsedSyntax_[line] = *range; renderSyntax(); } });
        }
        break;
    }
    case CmdFoldAll: foldAllSyntax(); break;
    case CmdUnfoldAll: collapsedSyntax_.clear(); renderSyntax(); break;
    case CmdHideLines: hideSyntaxLines(); break;
    case CmdShowAllLines: hiddenSyntax_.clear(); collapsedSyntax_.clear(); renderSyntax(); break;
    case CmdMacroStart: startMacro(); break;
    case CmdMacroStop: stopMacro(); break;
    case CmdMacroPlay: playMacro(); break;
    case CmdMacroSave: case CmdMacroLoad: case CmdMacroName: case CmdMacroLibrary: case CmdMacroDelete:
        macroFileCommand(command); break;
    case CmdMd5: case CmdSha1: case CmdSha256: case CmdSha3: case CmdCrc32: case CmdSha512:
    case CmdCopyMd5Hash: case CmdCopySha256Hash: case CmdCopySha1Hash: case CmdCopySha512Hash: {
        const bool original = command >= CmdCopyMd5Hash && command <= CmdCopySha512Hash;
        const auto selected = selectionRange();
        if (original && (hex_ || selected.begin == selected.end || globalSelections().ranges.size() != 1)) break;
        const auto algorithm = command == CmdMd5 || command == CmdCopyMd5Hash ? StreamArtifacts::Hash::Md5 :
            command == CmdSha1 || command == CmdCopySha1Hash ? StreamArtifacts::Hash::Sha1 : command == CmdSha3 ? StreamArtifacts::Hash::Sha3 :
            command == CmdCrc32 ? StreamArtifacts::Hash::Crc32 :
            command == CmdSha512 || command == CmdCopySha512Hash ? StreamArtifacts::Hash::Sha512 : StreamArtifacts::Hash::Sha256;
        computeHash(algorithm,[this,algorithm,original](const std::string &value,const std::string &error) {
            if (!error.empty()) showError(error);
            else {
                editor_->send(SCI_COPYTEXT,value.size(),reinterpret_cast<intptr_t>(value.data()));
                if (original) return;
                showInterfaceMessage(this,DiskEditorUI::wide(std::string(StreamArtifacts::hashName(algorithm))+
                    (hex_ ? "（原始字节）\n" : "（UTF-8 文本字节）\n")+value+"\n已复制到剪贴板。"),"文档哈希",wxOK);
            }
        },true,original); break;
    }
    case CmdMacroToEnd: playMacro(limits_.macroSteps,true); break;
    case CmdMacroRepeat: {
        LanguageWindow<wxNumberEntryDialog> dialog(this,"重复运行当前宏","次数","重复宏",1,1,limits_.macroSteps);
        const auto count = dialog.ShowModal()==wxID_OK ? dialog.GetValue() : -1;
        if (count > 0) playMacro(static_cast<int>(count)); break;
    }
    case CmdColumnEditor: {
        auto settings = application_ ? application_->settings() : EditorSettings{};
        if (!application_) settings.columnEditor = columnEditorSettings_;
        ColumnDialog dialog(this,settings); const auto action = dialog.ShowModal();
        columnEditorSettings_ = dialog.state();
        if (application_) application_->rememberColumnEditor(columnEditorSettings_);
        if (action == wxID_OK) insertColumn(dialog.result());
        break;
    }
    case CmdEncodingUtf8: convertEncoding("UTF-8"); break;
    case CmdEncodingUtf8Bom: convertEncoding("UTF-8 BOM"); break;
    case CmdEncodingUtf16LE: convertEncoding("UTF-16 LE"); break;
    case CmdEncodingUtf16BE: convertEncoding("UTF-16 BE"); break;
    case CmdEncodingLatin1: convertEncoding("Latin-1"); break;
    case CmdEncodingChoose: case CmdReopenEncoding: {
        const auto encoding = chooseTextEncoding(this,application_ ? application_->settings() : EditorSettings{},
            document_->encoding(),command == CmdReopenEncoding,command);
        if (!encoding.empty()) {
            if (command == CmdReopenEncoding) reinterpretAs(encoding,true); else convertEncoding(encoding);
        }
        break;
    }
    case CmdDefaultCustomLanguage:
        if (application_) {
            languageFromMenu_ = true;
            rebuildSyntax(application_->syntaxForPath(path().empty() ? bufferName() : path(),-1,customLanguageTemplateKey));
        }
        break;
    case CmdChooseCustomLanguage: {
        if (!application_) break;
        wxArrayString choices; for (const auto &language : application_->customLanguages()) choices.Add(DiskEditorUI::wide(language.name));
        LanguageWindow<wxSingleChoiceDialog> dialog(this,"选择自定义语言","全文语法",choices);
        if (dialog.ShowModal() == wxID_OK) {
            languageFromMenu_ = true;
            rebuildSyntax(application_->syntaxForPath(path().empty() ? bufferName() : path(),-1,
                application_->customLanguages()[dialog.GetSelection()].name));
        }
        break;
    }
    case CmdStatistics:
        if (hex_) SetStatusText(DiskEditorUI::wide(std::to_string(document_->size())+" 字节 · "+document_->encoding()));
        else computeStatistics([this](const TextStatistics &stats,uint64_t selected,const std::string &error) {
            if (!error.empty()) { showError(error); return; }
            auto message = documentSummary(application_ ? application_->settings() : EditorSettings{},path(),stats,
                document_->encoding(),editor_->send(SCI_GETEOLMODE) == SC_EOL_CRLF,document_->originalCharset());
            message.body += "\n原编码字节数："+std::to_string(document_->size())+
                "\n选中原编码字节数："+std::to_string(selected)+"\n编码："+document_->encoding();
            showNativeMessage(this,message);
        }); break;
    default:
        if (diskTransformCommand(static_cast<Command>(command))) transformText(static_cast<Command>(command));
        else return false;
    }
    return true;
}

inline void DiskEditorFrame::reloadSource(bool external,bool goEnd,EditorBridge *endView,
    const std::string &forcedEncoding,bool charsetConfirmed) {
    if (path().empty()) return;
    if (following_) { SetStatusText("请先停止日志跟随。"); return; }
    if (!external && !charsetConfirmed && hasUnsavedChanges() && showNativeMessage(this,nativeMessage(
        application_ ? application_->settings() : EditorSettings{},"DocReloadWarning","重新载入",
        "放弃当前修改，重新载入磁盘文件？"),wxYES_NO|wxICON_WARNING) != wxID_YES) return;
    const auto target = path();
    auto savedViews = std::make_shared<PagedSession>(sessionState());
    const int endIndex = (endView ? endView : views_->dual() ? views_->primary() : editor_) == views_->secondary() ? 1 : 0;
    auto replacement = std::make_shared<std::unique_ptr<DiskDocument>>();
    const auto openSettings = application_ ? application_->settings() : EditorSettings{};
    deferredExternalReload_ = false;
    start([this,target,replacement,savedViews,external,openSettings,forcedEncoding] {
            *replacement = DiskDocument::open(target,cacheRoot_,progress_,error_);
            const auto charset = forcedEncoding.empty() ?
                (savedViews->originalCharset ? savedViews->encoding : std::string{}) : forcedEncoding;
            if (*replacement && !charset.empty() && !(*replacement)->contentStart() &&
                !(*replacement)->reinterpretEncoding(charset,progress_,error_,
                    TextEncoding::codecName(charset).compare(0,4,"UTF-") != 0)) {
                replacement->reset(); return;
            }
            if (*replacement && charset.empty() && !hex_ &&
                !applyDiskOpeningEncoding(**replacement,openSettings,progress_,error_)) {
                replacement->reset(); return;
            }
            if (*replacement && !(*replacement)->binary() && !(*replacement)->buildLineIndex(progress_,error_)) {
                replacement->reset(); return;
            }
            if (!*replacement || !external || document_->binary() || (*replacement)->binary()) return;
            uint64_t newTextSize = 0;
            if (!(*replacement)->utf8Position((*replacement)->size(),newTextSize,progress_,error_)) {
                replacement->reset(); return;
            }
            const auto map = [&](uint64_t &raw) {
                uint64_t text = 0;
                return document_->utf8Position(std::min(raw,document_->size()),text,progress_,error_) &&
                    (*replacement)->sourcePosition(std::min(text,newTextSize),raw,progress_,error_);
            };
            for (auto &view : savedViews->views) {
                if (view.hex) continue;
                if (!map(view.begin) || !map(view.anchor) || !map(view.caret)) { replacement->reset(); return; }
                for (auto &range : view.selections.ranges) {
                    if (!map(range.anchor) || !map(range.caret)) { replacement->reset(); return; }
                }
                if (view.selections.rectangular() &&
                    (!map(view.selections.rectangle.anchor) || !map(view.selections.rectangle.caret))) {
                    replacement->reset(); return;
                }
            }
        },
        [this,replacement,savedViews,external,goEnd,endIndex] {
            if (!*replacement || progress_.cancel) return;
            // The new disk document has a different undo stack. Keep the macro
            // session, but open its group lazily on the next editing step.
            if (hostMacroGroup_) document_->endUndoAction();
            hostMacroGroup_ = false;
            document_->discard(); document_ = std::move(*replacement);
            initializeLineEnding();
            observeExternalSource();
            document_->changeHistoryEnabled(historyDisplay_ != 0);
            document_->historyMemoryBudget(static_cast<size_t>(ResourceLimits::mib(limits_.historyMemoryMiB)));
            syntax_.reset(); syntaxAttempt_.clear(); syntaxVersion_.clear(); syntaxDraft_ = false;
            collapsedSyntax_.clear(); otherPane_ = Pane{}; expanded_.reset();
            bookmarks_.clear(); bookmarkSnapshot_.reset(); bookmarkVersion_.clear(); marks_.clear();
            selectionValid_ = false; multiSelections_ = {}; pageReady_ = false;
            hex_ = document_->binary(); mode_->SetSelection(hex_ ? 1 : 0);
            input_ = document_->path();
            if (external) {
                auto state = *savedViews;
                state.encoding = document_->encoding(); state.modified = false; state.preparedSyntax.reset();
                state.originalCharset = document_->originalCharset();
                const auto last = document_->size() > pageSize()/2 ? document_->size()-pageSize()/2 : document_->contentStart();
                for (auto &view : state.views) {
                    view.begin = std::min(view.begin,last);
                    // Coordinate clamping is performed while loading each pane.
                    view.folds.clear(); view.hidden.clear();
                    if (document_->binary()) view.hex = true;
                }
                if (goEnd) {
                    auto &tail = state.views[endIndex];
                    tail.begin = last; tail.anchor = tail.caret = document_->size();
                    tail.selections = {}; tail.selections.ranges.push_back({tail.anchor,tail.caret});
                    tail.firstLine = INT_MAX;
                }
                restoreSession(state);
            } else loadPage(0);
        });
}

inline void DiskEditorFrame::completion(bool callTip,bool automatic,int sourceMode) {
    if (pathCompletionJob_) pathCompletionJob_->cancel = true;
    if (busy() || completionJob_ || hex_ || readOnly_ || fileReadOnly_ || following_ || recording_ || !pageReady_ ||
        (automatic && !autoComplete_) || !editor_->send(SCI_GETSELECTIONEMPTY)) return;
    const auto caret = editor_->send(SCI_GETCURRENTPOS);
    const auto length = editor_->send(SCI_GETLENGTH);
    if (length < 0 || length > static_cast<intptr_t>(draftBudget())) return;
    std::string text(length+1,'\0');
    editor_->send(SCI_GETTEXT,text.size(),reinterpret_cast<intptr_t>(text.data())); text.resize(length);
    std::string apiText,apiError;
    if (application_ && !application_->apiForLanguage(apiLanguage(),apiText,apiError)) {
        SetStatusText(DiskEditorUI::wide(apiError)); return;
    }
    ApiDefinitions api;
    if (!parseApiDefinitions(apiText,api,apiError,limits_)) return;
    auto start = caret;
    while (start > 0) {
        const auto c = static_cast<unsigned char>(text[static_cast<size_t>(start-1)]);
        if (c < 128 && !std::isalnum(c) && c != '_' && api.additionalWordChars.find(static_cast<char>(c)) == std::string::npos) break;
        --start;
    }
    const auto count = caret-start;
    auto preferences = application_ ? application_->settings().completion : CompletionSettings{};
    if (sourceMode >= 0) preferences.mode = sourceMode;
    std::string prefix;
    if (count >= (automatic ? preferences.triggerLength : 1)) {
        prefix = text.substr(static_cast<size_t>(start),static_cast<size_t>(count));
        if (automatic && preferences.ignoreNumbers && std::isdigit(static_cast<unsigned char>(prefix[0]))) prefix.clear();
    }
    if (!callTip && prefix.empty()) { editor_->send(SCI_AUTOCCANCEL); return; }
    std::string error,bytes,preceding; DiskDocument::Progress progress;
    const auto range = pageCommitRange();
    std::unique_ptr<DiskDocument> snapshot;
    if (!encodeDiskFragment(text.substr(0,static_cast<size_t>(caret)),document_->encoding(),preceding,error)) {
        SetStatusText(DiskEditorUI::wide(error)); return;
    }
    if (pageDirty()) {
        if (!encodeDiskFragment(text,document_->encoding(),bytes,error)) { SetStatusText(DiskEditorUI::wide(error)); return; }
        snapshot = document_->snapshotWithEdit(range.begin,range.end-range.begin,bytes,progress,error);
    } else snapshot = document_->snapshot(error);
    if (!snapshot) { SetStatusText(DiskEditorUI::wide(error)); return; }
    std::string keywords;
    for (const auto &words : syntaxConfiguration_.keywords) keywords += ' '+words;
    completionRevision_ = navigationRevision_; completionEditor_ = editor_; completionPosition_ = caret;
    completionPrefixBytes_ = count; completionDocumentVersion_ = document_->version();
    completionDeadline_ = std::chrono::steady_clock::now()+std::chrono::milliseconds(limits_.completionTimeMs);
    completionJob_ = std::make_unique<CompletionJob>(std::move(snapshot),range.begin+preceding.size(),range.begin,
        std::move(prefix),std::move(keywords),symbolLanguage(),
        apiText,callTip,automatic,limits_,preferences);
    cancel_->Enable(true);
}

inline void DiskEditorFrame::completePath() {
    if (busy() || completionPending() || hex_ || readOnly_ || fileReadOnly_ || following_ || !pageReady_ ||
        !editor_->send(SCI_GETSELECTIONEMPTY)) return;
    const auto caret = editor_->send(SCI_GETCURRENTPOS),length = editor_->send(SCI_GETLENGTH);
    if (length < 0 || uint64_t(length) > draftBudget()) return;
    std::string text(length+1,0),bytes,preceding,error;
    editor_->send(SCI_GETTEXT,text.size(),reinterpret_cast<intptr_t>(text.data())); text.pop_back();
    DiskDocument::Progress progress; const auto range = pageCommitRange();
    if (!encodeDiskFragment(text.substr(0,caret),document_->encoding(),preceding,error)) {
        SetStatusText(DiskEditorUI::wide(error)); return;
    }
    std::unique_ptr<DiskDocument> snapshot;
    if (pageDirty()) {
        if (!encodeDiskFragment(text,document_->encoding(),bytes,error)) { SetStatusText(DiskEditorUI::wide(error)); return; }
        snapshot = document_->snapshotWithEdit(range.begin,range.end-range.begin,bytes,progress,error);
    } else snapshot = document_->snapshot(error);
    if (!snapshot) { SetStatusText(DiskEditorUI::wide(error)); return; }
    completionRevision_ = navigationRevision_; completionEditor_ = editor_; completionPosition_ = caret;
    completionDocumentVersion_ = document_->version();
    pathCompletionJob_ = std::make_unique<PathCompletionJob>(std::move(snapshot),range.begin+preceding.size(),
        std::filesystem::absolute(std::filesystem::u8path(path())).parent_path().u8string(),limits_);
    cancel_->Enable(true);
}

inline void DiskEditorFrame::pollCompletion() {
    if (pathCompletionJob_) {
        const bool current = document_ && completionRevision_ == navigationRevision_ && completionEditor_ == editor_ &&
            completionDocumentVersion_ == document_->version() && completionPosition_ == editor_->send(SCI_GETCURRENTPOS) &&
            editor_->send(SCI_GETSELECTIONEMPTY) && !editor_->send(SCI_GETREADONLY);
        if (!current) pathCompletionJob_->cancel = true;
        if (pathCompletionJob_->done()) {
            auto job = std::move(pathCompletionJob_);
            cancel_->Enable(busy_ || playing_ || syntaxActive_ || completionJob_);
            if (current && !job->cancel && !busy_ && !shutdownPrepared_) {
                const auto &result = job->result;
                if (!result.error.empty()) SetStatusText(DiskEditorUI::wide(result.error));
                else if (result.candidates.empty()) editor_->send(SCI_AUTOCCANCEL);
                else {
                    std::string list; for (const auto &name : result.candidates) { if (!list.empty()) list += '\n'; list += name; }
                    editor_->send(SCI_AUTOCSETSEPARATOR,'\n'); editor_->send(SCI_AUTOCSETIGNORECASE,0);
                    editor_->send(SCI_AUTOCSETDROPRESTOFWORD,0); editor_->send(SCI_AUTOCSETMAXHEIGHT,10);
                    editor_->send(SCI_AUTOCSHOW,result.prefixBytes,reinterpret_cast<intptr_t>(list.c_str()));
                }
            }
        }
    }
    if (!completionJob_) return;
    const bool current = document_ && completionRevision_ == navigationRevision_ && completionEditor_ == editor_ &&
        completionDocumentVersion_ == document_->version() && completionPosition_ == editor_->send(SCI_GETCURRENTPOS);
    if (!current) completionJob_->progress.cancel = true;
    if (std::chrono::steady_clock::now() > completionDeadline_) completionJob_->progress.cancel = true;
    if (!completionJob_->done()) return;
    auto job = std::move(completionJob_);
    cancel_->Enable(busy_ || playing_ || syntaxActive_);
    if (!current || job->progress.cancel || busy_ || hex_ || shutdownPrepared_) return;
    if (!job->error.empty()) { SetStatusText(DiskEditorUI::wide(job->error)); return; }
    if (!job->tip.text.empty()) {
        const auto selected = currentCallTip_.selected,position = currentCallTip_.position;
        currentCallTip_ = std::move(job->tip);
        currentCallTip_.position = currentCallTip_.position > job->pageBegin ? currentCallTip_.position-job->pageBegin : 0;
        if (position == currentCallTip_.position && selected < currentCallTip_.overloads.size()) currentCallTip_.selected = selected;
        cycleCallTip(0);
    } else {
        editor_->send(SCI_CALLTIPCANCEL);
        if (job->candidates.empty()) { editor_->send(SCI_AUTOCCANCEL); return; }
        std::string list; for (const auto &word : job->candidates) { if (!list.empty()) list += '\n'; list += word; }
        const auto preferences = application_ ? application_->settings().completion : CompletionSettings{};
        ApiDefinitions api; std::string error,apiText;
        if (application_ && !application_->apiForLanguage(apiLanguage(),apiText,error)) {
            SetStatusText(DiskEditorUI::wide(error)); return;
        }
        if (!parseApiDefinitions(apiText,api,error,limits_)) return;
        editor_->send(SCI_AUTOCSETSEPARATOR,'\n'); editor_->send(SCI_AUTOCSETIGNORECASE,preferences.ignoreCase || api.ignoreCase);
        editor_->send(SCI_AUTOCSETDROPRESTOFWORD,1); editor_->send(SCI_AUTOCSETMAXHEIGHT,10);
        editor_->send(SCI_AUTOCSHOW,completionPrefixBytes_,reinterpret_cast<intptr_t>(list.c_str()));
    }
}
inline void DiskEditorFrame::cycleCallTip(int direction) {
    if (currentCallTip_.text.empty()) return;
    currentCallTip_.select(direction);
    editor_->send(SCI_AUTOCCANCEL);
    editor_->send(SCI_CALLTIPSHOW,currentCallTip_.position,reinterpret_cast<intptr_t>(currentCallTip_.text.c_str()));
    editor_->send(SCI_CALLTIPSETHLT,currentCallTip_.highlightStart,currentCallTip_.highlightEnd);
}
