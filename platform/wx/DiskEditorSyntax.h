#pragma once
inline void DiskEditorFrame::startSyntax(const std::shared_ptr<const DiskDocument> &source,
    const SyntaxConfiguration &configuration,const DiskSyntax::Options &options,
    const std::shared_ptr<DiskSyntax> &previous,const std::function<void()> &finish) {
    syntaxActive_ = true; syntaxDone_ = false; syntaxProgress_.cancel = false; syntaxProgress_.bytes = 0;
    syntaxError_.clear(); syntaxResult_.reset(); syntaxFinish_ = finish;
    cancel_->Enable(true);
    syntaxWorker_ = std::thread([this,source,configuration,options,previous] {
        try {
            auto snapshot = StreamArtifacts::PrintSnapshot::create(*source,false,syntaxProgress_,syntaxError_,
                previous ? previous->source() : nullptr);
            if (snapshot) syntaxResult_ = DiskSyntax::create(snapshot,configuration,options,syntaxProgress_,syntaxError_,previous);
        } catch (const std::exception &e) { syntaxError_ = e.what(); }
        catch (...) { syntaxError_ = "全文语法分析失败。"; }
        syntaxDone_ = true;
    });
}

inline void DiskEditorFrame::pollSyntax() {
    if (!syntaxActive_ || !syntaxDone_ || busy_) return;
    syntaxWorker_.join(); syntaxActive_ = false;
    auto finish = std::move(syntaxFinish_);
    if (!busy_) {
        if (!syntaxError_.empty()) SetStatusText(DiskEditorUI::wide(syntaxError_));
        if (finish) finish();
        cancel_->Enable(busy_ || playing_ || syntaxActive_ || completionPending());
    }
    if (!syntaxActive_) syntaxResult_.reset();
}

inline void DiskEditorFrame::createSyntaxMenu(wxMenuBar *bar) {
    auto *menu = new wxMenu;
    auto action = [&](const char *label,const std::function<void()> &run) {
        const int id = wxWindow::NewControlId(); menu->Append(id,DiskEditorUI::wide(label));
        Bind(wxEVT_MENU,[this,run](wxCommandEvent &) { if (!busy() && document_) run(); },id);
    };
    action("语言与全文着色…",[this] {
        wxArrayString choices;
        for (const auto &language : languageChoices) choices.Add(DiskEditorUI::wide(language.label));
        if (application_) for (const auto &custom : application_->customLanguages()) choices.Add(DiskEditorUI::wide(custom.name));
        LanguageWindow<wxSingleChoiceDialog> dialog(this,"选择语言后分析完整文档，可取消。","全文语法",choices);
        if (dialog.ShowModal() != wxID_OK) return;
        const int selected = dialog.GetSelection() == 0 ? -1 : dialog.GetSelection();
        SyntaxConfiguration config;
        if (application_) config = application_->syntaxForPath(document_->path(),
            selected < languageChoiceCount ? selected : -1,
            selected >= languageChoiceCount ? application_->customLanguages()[selected-languageChoiceCount].name : "");
        else {
            const auto path = selected >= 0 ? languageChoices[selected].example : document_->path();
            config.lexer = selected >= 0 && *languageChoices[selected].lexer ? languageChoices[selected].lexer : App::lexerForPath(path);
            config.properties.emplace_back("notepadsharp.navigation.language",navigationLanguage(path,config.lexer));
            const auto words = lexerKeywordDefaults(config.lexer);
            for (size_t n = 0;n < words.size() && n < config.keywords.size();++n) config.keywords[n] = words[n];
        }
        rebuildSyntax(config);
    });
    action("重新分析全文",[this] { rebuildSyntax(syntaxConfiguration_); });
    menu->AppendSeparator();
    action("折叠 / 展开当前块",[this] { toggleSyntaxFold(); });
    action("展开全部",[this] { collapsedSyntax_.clear(); renderSyntax(); });
    action("上一个折叠标题",[this] { gotoSyntaxHeader(true); });
    action("下一个折叠标题",[this] { gotoSyntaxHeader(false); });
    action("选择完整折叠块",[this] {
        if (!syntaxCurrent()) { SetStatusText("请先重新分析全文。"); return; }
        const auto syntax = syntax_; const auto rawCaret = selectionCaret();
        auto range = std::make_shared<DiskDocument::Match>();
        start([this,syntax,rawCaret,range] {
            uint64_t caret = 0,line = 0,begin = 0,end = 0; int level = 0;
            if (syntax->source()->utf8Position(rawCaret,caret,progress_,error_) &&
                syntax->lineFromPosition(caret,line,error_) && syntax->line(line,begin,end,level,error_) &&
                syntax->foldRange(line,caret,end,error_,&progress_) &&
                syntax->source()->sourcePosition(begin,range->begin,progress_,error_))
                syntax->source()->sourcePosition(end,range->end,progress_,error_);
        },[this,range] { if (error_.empty()) setSelection(range->begin,range->end); });
    });
    bar->Append(menu,"语法与折叠");
}

inline void DiskEditorFrame::clearSyntaxProjection() {
    const auto count = editor_->send(SCI_GETLINECOUNT);
    editor_->send(SCI_SHOWLINES,0,count);
    editor_->send(SCI_STARTSTYLING,0,0);
    editor_->send(SCI_SETSTYLING,editor_->send(SCI_GETLENGTH),0);
    for (intptr_t line = 0;line < count;++line) editor_->send(SCI_SETFOLDLEVEL,line,SC_FOLDLEVELBASE);
    collapsedSyntax_.clear();
}

inline void DiskEditorFrame::rebuildSyntax(const SyntaxConfiguration &configuration,const std::function<void(bool)> &finish) {
    if (busy_ || syntaxActive_ || !document_) { if (finish) finish(false); return; }
    if (hex_) {
        syntaxConfiguration_ = configuration; syntax_.reset(); syntaxVersion_.clear();
        if (finish) finish(false); return;
    }
    applyPage([this,configuration,finish] {
        const auto version = document_->version();
        const auto revision = navigationRevision_;
        syntaxAttempt_ = version;
        const auto previous = syntax_;
        const DiskSyntax::Options options{ResourceLimits::mib(limits_.syntaxDiskMiB),
            static_cast<uint64_t>(limits_.syntaxLines),static_cast<size_t>(ResourceLimits::kib(limits_.syntaxTokenKiB)),
            {static_cast<size_t>(limits_.udlNesting),static_cast<size_t>(limits_.udlStates)}};
        std::string error;
        auto source = std::shared_ptr<const DiskDocument>(document_->snapshot(error));
        if (!source) { SetStatusText(DiskEditorUI::wide(error)); if (finish) finish(false); return; }
        syntaxConfiguration_ = configuration;
        applyViewPreferences();
        startSyntax(source,configuration,options,previous,[this,configuration,version,revision,finish] {
            const bool ok = syntaxResult_ && !syntaxProgress_.cancel && document_ &&
                version == document_->version() && revision == navigationRevision_ && !pageDirty();
            if (ok) {
                syntax_ = syntaxResult_; syntaxVersion_ = version; syntaxConfiguration_ = configuration;
                syntaxDraft_ = false;
                collapsedSyntax_.clear();
                otherPane_.collapsedSyntax.clear();
                displayPreference_ = {}; otherPane_.displayPreference = {};
                // Each pane keeps its own projection, while sharing immutable syntax.
                renderSyntax();
                if (views_->dual() && otherPane_.ready && otherPane_.version == syntaxVersion_) {
                    swapPane(); renderSyntax(); swapPane();
                }
                SetStatusText("全文着色与折叠已更新。");
            }
            if (finish) finish(ok);
        });
    });
}

inline void DiskEditorFrame::themeSyntax() {
    // Repainting syntax must preserve each restored pane's input and virtual-column state.
    applyViewPreferences(false);
    if (application_) application_->themeSyntaxEditor([this](unsigned m,uintptr_t w,intptr_t l) {
        return editor_->send(m,w,l);
    },syntaxConfiguration_);
    else {
        editor_->send(SCI_STYLECLEARALL);
        for (const auto &style : defaultLexerStyles(syntaxConfiguration_.lexer,false)) {
            editor_->send(SCI_STYLESETFORE,style.style,style.foreground);
            editor_->send(SCI_STYLESETBOLD,style.style,style.bold);
        }
        if (const auto *custom = syntaxConfiguration_.custom.get())
            applyCustomLanguageStyles(*custom,[this](unsigned m,uintptr_t w,intptr_t p) { return editor_->send(m,w,p); });
    }
}

inline void DiskEditorFrame::renderSyntax() {
    if (!pageReady_ || hex_) { clearSyntaxProjection(); return; }
    if (!syntaxCurrent() || pageVersion_ != syntaxVersion_) { clearSyntaxProjection(); return; }
    themeSyntax();
    const auto count = editor_->send(SCI_GETLINECOUNT);
    editor_->send(SCI_SHOWLINES,0,count);
    editor_->send(SCI_SETMARGINMASKN,3,SC_MASK_FOLDERS);
    editor_->send(SCI_SETMARGINSENSITIVEN,3,1);
    DiskDocument::Progress progress; std::string error,styles;
    uint64_t start = 0;
    if (!syntax_->source()->utf8Position(page_.begin,start,progress,error) ||
        !syntax_->styles(start,static_cast<size_t>(editor_->send(SCI_GETLENGTH)),styles,error)) {
        clearSyntaxProjection(); SetStatusText(DiskEditorUI::wide(error)); return;
    }
    editor_->send(SCI_STARTSTYLING,0,0);
    editor_->send(SCI_SETSTYLINGEX,styles.size(),reinterpret_cast<intptr_t>(styles.data()));
    std::vector<CollapsedSyntax> intervals;
    std::vector<CollapsedSyntax> pending;
    for (const auto &collapsed : collapsedSyntax_) pending.push_back(collapsed.second);
    for (const auto &hidden : hiddenSyntax_) pending.push_back({hidden.begin,hidden.end});
    std::sort(pending.begin(),pending.end(),[](const CollapsedSyntax &a,const CollapsedSyntax &b) { return a.begin < b.begin; });
    for (const auto &range : pending) {
        if (!intervals.empty() && range.begin <= intervals.back().end)
            intervals.back().end = std::max(intervals.back().end,range.end);
        else intervals.push_back(range);
    }
    size_t interval = 0;
    intptr_t hideBegin = -1;
    uint64_t global = 0,begin = 0,end = 0; int level = SC_FOLDLEVELBASE;
    if (!syntax_->lineFromPosition(start,global,error) || !syntax_->line(global,begin,end,level,error)) {
        clearSyntaxProjection(); SetStatusText(DiskEditorUI::wide(error)); return;
    }
    for (intptr_t n = 0;n < count;++n) {
        const auto position = start+editor_->send(SCI_POSITIONFROMLINE,n);
        // Both projections advance monotonically. Walk the source index rather
        // than repeating a disk-backed binary search for every visible line.
        while (position >= end && global+1 < syntax_->lineCount()) {
            if (!syntax_->line(++global,begin,end,level,error)) {
                clearSyntaxProjection(); SetStatusText(DiskEditorUI::wide(error)); return;
            }
        }
        editor_->send(SCI_SETFOLDLEVEL,n,position == begin ? level : level&~SC_FOLDLEVELHEADERFLAG);
        editor_->send(SCI_SETFOLDEXPANDED,n,collapsedSyntax_.count(global) ? 0 : 1);
        while (interval < intervals.size() && position >= intervals[interval].end) ++interval;
        const bool hidden = interval < intervals.size() && position >= intervals[interval].begin;
        if (n && hidden && hideBegin < 0) hideBegin = n;
        if ((!hidden || n+1 == count) && hideBegin >= 0) {
            editor_->send(SCI_HIDELINES,hideBegin,hidden && n+1 == count ? n : n-1); hideBegin = -1;
        }
    }
    updateLineNumberWidth();
}

inline void DiskEditorFrame::rebuildLiveSyntax() {
    if (busy_ || syntaxActive_ || !document_ || hex_ || !pageDirty()) return;
    const auto length = editor_->send(SCI_GETLENGTH);
    if (length < 0 || length > static_cast<intptr_t>(draftBudget())) return;
    std::string text(length+1,'\0'),bytes,error;
    editor_->send(SCI_GETTEXT,text.size(),reinterpret_cast<intptr_t>(text.data())); text.resize(length);
    if (!encodeDiskFragment(text,document_->encoding(),bytes,error)) { SetStatusText(DiskEditorUI::wide(error)); return; }
    const auto range = pageCommitRange();
    const auto version = document_->version();
    const auto revision = navigationRevision_;
    auto *view = editor_;
    liveSyntaxAttempt_ = revision;
    const auto previous = syntax_;
    const auto configuration = syntaxConfiguration_;
    const DiskSyntax::Options options{ResourceLimits::mib(limits_.syntaxDiskMiB),
        static_cast<uint64_t>(limits_.syntaxLines),static_cast<size_t>(ResourceLimits::kib(limits_.syntaxTokenKiB)),
        {static_cast<size_t>(limits_.udlNesting),static_cast<size_t>(limits_.udlStates)}};
    DiskDocument::Progress progress;
    auto source = std::shared_ptr<const DiskDocument>(document_->snapshotWithEdit(range.begin,range.end-range.begin,bytes,progress,error));
    if (!source) { SetStatusText(DiskEditorUI::wide(error)); return; }
    startSyntax(source,configuration,options,previous,[this,version,revision,view] {
        if (!syntaxResult_ || syntaxProgress_.cancel || !document_ || version != document_->version() ||
            revision != navigationRevision_ || editor_ != view || !pageDirty()) return;
        syntax_ = syntaxResult_; syntaxVersion_ = version; syntaxDraft_ = true;
        syntaxDraftRevision_ = revision; syntaxDraftEditor_ = view;
        renderSyntax();
        SetStatusText("当前编辑的语法已更新。");
    });
}

inline void DiskEditorFrame::foldAllSyntax(int target,bool expand) {
    if (hex_) return;
    if (!syntaxCurrent()) { rebuildSyntax(syntaxConfiguration_,[this,target,expand](bool ok) { if (ok) foldAllSyntax(target,expand); }); return; }
    const auto syntax = syntax_; const auto limit = static_cast<size_t>(limits_.syntaxFolds);
    auto result = std::make_shared<std::map<uint64_t,CollapsedSyntax>>();
    const bool indentation = indentationBasedFolds(syntaxConfiguration_.lexer);
    start([this,syntax,result,limit,target,indentation] {
        struct Header { uint64_t line,begin; int level; bool selected; };
        std::vector<Header> stack;
        for (uint64_t n = 0;n <= syntax->lineCount();++n) {
            if (progress_.cancel) { error_ = "已取消折叠全部。"; return; }
            uint64_t begin = syntax->size(),end = begin; int level = SC_FOLDLEVELBASE;
            if (n < syntax->lineCount() && !syntax->line(n,begin,end,level,error_)) return;
            if (!(level&SC_FOLDLEVELWHITEFLAG)) while (!stack.empty() &&
                (n == syntax->lineCount() || (level&SC_FOLDLEVELNUMBERMASK) <= stack.back().level)) {
                const auto header = stack.back(); stack.pop_back();
                if (begin > header.begin && header.selected) (*result)[header.line] = {header.begin,begin};
            }
            if (level&SC_FOLDLEVELHEADERFLAG) {
                if (result->size()+stack.size() >= limit) { error_ = "折叠标题达到资源限额，未发布部分折叠。"; return; }
                const int depth = indentation ? static_cast<int>(stack.size()) :
                    (level&SC_FOLDLEVELNUMBERMASK)-SC_FOLDLEVELBASE;
                stack.push_back({n,end,level&SC_FOLDLEVELNUMBERMASK,target < 0 || depth == target});
            }
            progress_.bytes = begin;
        }
    },[this,result,target,expand] {
        if (!error_.empty() || progress_.cancel) return;
        if (target < 0 && !expand) collapsedSyntax_ = std::move(*result);
        else for (const auto &entry : *result) {
            if (expand) collapsedSyntax_.erase(entry.first);
            else collapsedSyntax_[entry.first] = entry.second;
        }
        renderSyntax();
    });
}

inline void DiskEditorFrame::hideSyntaxLines() {
    if (hex_) return;
    if (!syntaxCurrent()) { rebuildSyntax(syntaxConfiguration_,[this](bool ok) { if (ok) hideSyntaxLines(); }); return; }
    const auto selected = selectionRange();
    const auto syntax = syntax_;
    auto result = std::make_shared<DiskDocument::Match>();
    start([this,selected,syntax,result] {
        uint64_t first = 0,last = 0,a = 0,b = 0,begin = 0,end = 0; int level = 0;
        if (!syntax->source()->utf8Position(selected.begin,a,progress_,error_) ||
            !syntax->source()->utf8Position(selected.end,b,progress_,error_) ||
            !syntax->lineFromPosition(a,first,error_) || !syntax->lineFromPosition(b,last,error_) ||
            !syntax->line(last,begin,end,level,error_)) return;
        if (last > first && b == begin) --last;
        first = std::max<uint64_t>(1,first);
        if (last < first) return;
        if (!syntax->line(first,result->begin,end,level,error_) ||
            !syntax->line(last,begin,result->end,level,error_)) return;
    },[this,result] {
        if (!error_.empty() || progress_.cancel || result->begin >= result->end) return;
        auto ranges = hiddenSyntax_; ranges.push_back(*result);
        std::sort(ranges.begin(),ranges.end(),[](const auto &a,const auto &b) { return a.begin < b.begin; });
        std::vector<DiskDocument::Match> merged;
        for (const auto &range : ranges) {
            if (!merged.empty() && range.begin <= merged.back().end) merged.back().end = std::max(merged.back().end,range.end);
            else merged.push_back(range);
        }
        if (merged.size() > static_cast<size_t>(limits_.syntaxFolds)) { SetStatusText("隐藏行达到资源限额。"); return; }
        hiddenSyntax_ = std::move(merged); renderSyntax();
    });
}

inline void DiskEditorFrame::toggleSyntaxFold() {
    if (!syntaxCurrent() || hex_ || busy_) { SetStatusText("请先重新分析全文。"); return; }
    DiskDocument::Progress progress; std::string error;
    uint64_t caret = 0,line = 0;
    if (!syntax_->source()->utf8Position(selectionCaret(),caret,progress,error) ||
        !syntax_->lineFromPosition(caret,line,error)) { SetStatusText(DiskEditorUI::wide(error)); return; }
    const auto found = collapsedSyntax_.find(line);
    if (found != collapsedSyntax_.end()) { collapsedSyntax_.erase(found); renderSyntax(); }
    else {
        if (collapsedSyntax_.size() >= static_cast<size_t>(limits_.syntaxFolds)) { SetStatusText("折叠标题达到资源限额。"); return; }
        const auto syntax = syntax_;
        auto range = std::make_shared<CollapsedSyntax>();
        start([this,syntax,line,range] { syntax->foldRange(line,range->begin,range->end,error_,&progress_); },
            [this,line,range] {
                if (!error_.empty()) return;
                collapsedSyntax_[line] = *range; renderSyntax();
            });
    }
}

inline void DiskEditorFrame::gotoSyntaxHeader(bool backwards) {
    if (!syntaxCurrent() || hex_ || busy_) { SetStatusText("请先重新分析全文。"); return; }
    const auto syntax = syntax_; const auto caret = selectionCaret();
    auto target = std::make_shared<uint64_t>(0);
    start([this,syntax,caret,target,backwards] {
        uint64_t position = 0,line = 0,begin = 0,end = 0; int level = 0;
        if (syntax->source()->utf8Position(caret,position,progress_,error_) &&
            syntax->nextHeader(position,backwards,line,error_,&progress_) &&
            syntax->line(line,begin,end,level,error_))
            syntax->source()->sourcePosition(begin,*target,progress_,error_);
    },[this,target] { if (error_.empty()) loadPage(*target); });
}

inline void DiskEditorFrame::braceCommand(int command) {
    if (busy_ || !document_ || hex_ || (command != CmdGotoBrace && command != CmdSelectBrace)) return;
    MacroStep step; step.kind = 1; step.message = command; appendMacro(step);
    const auto caret = selectionCaret();
    const auto configuration = syntaxConfiguration_;
    const auto limits = playing_ ? macroLimits_ : limits_;
    const DiskSyntax::Options options{ResourceLimits::mib(limits.syntaxDiskMiB),
        static_cast<uint64_t>(limits.syntaxLines),static_cast<size_t>(ResourceLimits::kib(limits.syntaxTokenKiB)),
        {static_cast<size_t>(limits.udlNesting),static_cast<size_t>(limits.udlStates)}};
    auto range = std::make_shared<DiskDocument::Match>();
    auto result = std::make_shared<DiskBraceResult>();
    applyPage([this,caret,command,configuration,options,range,result] {
        const auto syntax = syntaxCurrent() ? syntax_ : std::shared_ptr<DiskSyntax>{};
        start([this,caret,command,configuration,options,syntax,range,result] {
            auto styled = syntax;
            auto source = styled ? styled->source() : StreamArtifacts::PrintSnapshot::create(*document_,false,progress_,error_);
            if (!source) return;
            if (!styled && (configuration.lexer != "null" || configuration.custom)) {
                styled = DiskSyntax::create(source,configuration,options,progress_,error_);
                if (!styled) return;
            }
            uint64_t position = 0;
            if (!source->utf8Position(caret,position,progress_,error_) ||
                !matchDiskBrace(*source,styled.get(),position,*result,progress_,error_) || !result->found) return;
            const auto begin = command == CmdGotoBrace ? result->match : std::min(result->brace,result->match)+1;
            const auto end = command == CmdGotoBrace ? result->match : std::max(result->brace,result->match);
            if (!source->sourcePosition(begin,range->begin,progress_,error_)) return;
            source->sourcePosition(end,range->end,progress_,error_);
        },[this,range,result] {
            if (!error_.empty() || progress_.cancel) return;
            if (!result->found) { SetStatusText("没有匹配括号。"); return; }
            const auto before = DiskDocument::PageBytes/4;
            loadPage(range->begin > before ? range->begin-before : document_->contentStart(),
                [this,range] { setSelection(range->begin,range->end); editor_->send(SCI_SCROLLCARET); });
        });
    });
}

inline void DiskEditorFrame::showFullPrint(std::shared_ptr<StreamArtifacts::PrintSnapshot> source,
    std::shared_ptr<DiskSyntax> syntax,const PrintSyntax &palette,bool preview,const ResourceLimits &limits,bool prompt) {
    const auto title = DiskEditorUI::wide(bufferName()+"（全文快照）");
    PrintContext context; context.file = path().empty() ? bufferName() : path();
    auto makePrintout = [&] { return new StreamingTextPrintout(this,title,source,pageSetup_,true,{},syntax,&palette,
        printColours_,limits,printSettings_,context); };
    wxPrintDialogData data(pageSetup_.GetPrintData());
    if (preview) {
        auto *preview = new wxPrintPreview(makePrintout(),makePrintout(),&data);
        if (!preview->IsOk()) { delete preview; showError("无法创建全文预览，请检查打印机及页面设置。"); return; }
        auto *frame = new wxPreviewFrame(preview,this,"全文打印预览",wxDefaultPosition,wxSize(900,700));
        frame->Initialize(); frame->CentreOnParent(); frame->Show();
    } else {
        std::unique_ptr<StreamingTextPrintout> printout(makePrintout());
        wxPrinter printer(&data);
        const bool printed = printer.Print(this,printout.get(),prompt);
        if (!printout->error().empty()) showError(printout->error());
        else if (!printed && wxPrinter::GetLastError() == wxPRINTER_ERROR)
            showNativePrintError(this,application_ ? application_->settings() : EditorSettings{});
        else if (printed) pageSetup_.SetPrintData(printer.GetPrintDialogData().GetPrintData());
    }
}
