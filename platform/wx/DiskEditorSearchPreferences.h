#pragma once

inline void DiskEditorFrame::prepareSearchSeed(const std::function<void(const FindRequest &)> &finish,bool fill) {
    const auto unavailable = [this,finish] {
        auto seed = application_ ? application_->searchRequest() : FindRequest{};
        seed.selectionAvailable = false; finish(seed);
    };
    if (busy() || !document_ || hex_) { if (!fill) unavailable(); return; }
    applyPage([this,finish,fill] {
        auto seed = application_ ? application_->searchRequest() : FindRequest{};
        seed.selectionSeed = true; seed.autoFilled = false;
        if (!searchRequest_.pattern.empty()) {
            seed.find = searchRequest_.pattern; seed.replace = searchRequest_.replacement;
            seed.matchCase = searchRequest_.options.matchCase; seed.wholeWord = searchRequest_.options.wholeWord;
            seed.regex = searchRequest_.options.regex; seed.extended = searchRequest_.options.extended;
            seed.unicode = searchRequest_.options.unicode; seed.dotMatchesNewline = searchRequest_.options.dotAll;
            seed.wrapAround = searchRequest_.options.wrap; seed.backwards = searchRequest_.options.backwards;
            seed.inSelection = searchRequest_.inSelection;
        }
        auto settings = application_ ? application_->settings() : EditorSettings{};
        if (!fill) settings.fillFindSelection = false;
        const auto state = globalSelections();
        auto range = selectionRange();
        range.begin = std::max(range.begin,document_->contentStart());
        const bool single = !state.rectangular() && state.ranges.size() == 1;
        DiskNavigationRequest copyRequest; copyRequest.message = SCI_COPY;
        const auto eol = editor_->send(SCI_GETEOLMODE);
        copyRequest.eol = eol == SC_EOL_CRLF ? "\r\n" : eol == SC_EOL_CR ? "\r" : "\n";
        struct Prepared { FindRequest seed; DiskDocument::Match range; bool expanded = false; };
        auto prepared = std::make_shared<Prepared>(); prepared->seed = seed; prepared->range = range;
        start([this,prepared,settings,single,state,copyRequest] {
            auto &selected = prepared->range;
            if (single && selected.begin == selected.end && settings.fillFindSelection && settings.fillFindCaret) {
                if (!diskWordSelection(*document_,selected.begin,selected,progress_,error_)) return;
                prepared->expanded = selected.end > selected.begin;
            }
            uint64_t characters = 0,end = selected.begin;
            const auto maximum = uint64_t(std::max(settings.fillFindThreshold,settings.inSelectionThreshold))+1;
            if (!TextEncoding::scan(
                [this](uint64_t p,size_t n,std::string &bytes,std::string &error) {
                    return document_->read(p,n,bytes,error);
                },selected.end,selected.begin,document_->encoding(),
                [&](uint32_t,uint64_t,uint64_t next) {
                    ++characters; end = next; return characters < maximum;
                },[this] { return progress_.cancel.load(); },error_,true)) return;
            setFindSelectionScope(prepared->seed,settings,characters,single && characters != 0);
            if (settings.fillFindSelection && characters > 0 &&
                characters <= uint64_t(settings.fillFindThreshold) && end == selected.end &&
                selected.end-selected.begin <= ResourceLimits::mib(settings.resources.selectionTextMiB)) {
                std::string bytes,text; size_t consumed = 0;
                if (single) {
                    if (!document_->read(selected.begin,size_t(selected.end-selected.begin),bytes,error_) ||
                        !TextEncoding::decodeAvailable(bytes,document_->encoding(),text,consumed,error_) ||
                        consumed != bytes.size()) return;
                } else {
                    DiskClipboardPlan copy;
                    if (!prepareDiskClipboard(*document_,state,copyRequest,copy,settings.resources,progress_,error_)) return;
                    text = std::move(copy.text);
                }
                if (text.find('\0') == std::string::npos) {
                    prepared->seed.find = std::move(text); prepared->seed.autoFilled = true;
                }
            }
        },[this,prepared,finish,fill] {
            if (!error_.empty()) {
                if (!fill) { prepared->seed.selectionAvailable = false; finish(prepared->seed); }
                return;
            }
            if (prepared->expanded) setSelection(prepared->range.begin,prepared->range.end);
            finish(prepared->seed);
        },!fill);
    },fill ? std::function<void()>{} : unavailable);
}
