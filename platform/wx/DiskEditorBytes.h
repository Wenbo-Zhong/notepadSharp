#pragma once

inline void DiskEditorFrame::searchBytes(const DiskByteRequest &request,bool presentResults) {
    if (busy_ || !document_) return;
    using Action = DiskSearchRequest::Action;
    const bool replace = request.action == Action::ReplaceOne || request.action == Action::ReplaceAll;
    if (replace && editor_->send(SCI_GETREADONLY)) { SetStatusText("文档只读，无法替换。"); return; }
    DiskBytePattern pattern,replacement; std::string error;
    if (!parseDiskBytePattern(request.pattern,request.hex,request.encoding,true,pattern,error) ||
        pattern.bytes.empty() || (replace && !parseDiskBytePattern(request.replacement,request.hex,request.encoding,false,replacement,error))) {
        showError(error.empty() ? "请输入要查找的字节。" : error); return;
    }
    auto options = request.options;
    const DiskByteOptions defaults;
    options.resultLimit = options.resultLimit == defaults.resultLimit ? static_cast<size_t>(limits_.byteResults) :
        std::min(options.resultLimit,static_cast<size_t>(limits_.byteResults));
    options.replaceLimit = options.replaceLimit == defaults.replaceLimit ? static_cast<uint64_t>(limits_.byteReplacements) :
        std::min(options.replaceLimit,static_cast<uint64_t>(limits_.byteReplacements));
    options.growthLimit = options.growthLimit == defaults.growthLimit ? ResourceLimits::mib(limits_.byteGrowthMiB) :
        std::min(options.growthLimit,ResourceLimits::mib(limits_.byteGrowthMiB));
    options.backwards = request.action == Action::Previous;
    if (request.inSelection) {
        const auto range = selectionRange();
        if (range.begin == range.end) { SetStatusText("请先选择字节范围。"); return; }
        options.begin = range.begin; options.end = range.end;
    }
    uint64_t offset = selectionCaret();
    const bool same = byteVersion_ == document_->version() && !pageDirty() &&
        byteRequest_.pattern == request.pattern && byteRequest_.encoding == request.encoding &&
        byteRequest_.hex == request.hex && searchResult_.found &&
        selectionRange().begin == searchResult_.match.begin && selectionRange().end == searchResult_.match.end;
    if (same) offset = request.action == Action::ReplaceOne ? searchResult_.match.begin :
        options.backwards ? searchResult_.match.end-1 : searchResult_.match.begin+1;
    byteRequest_ = request;
    const auto action = request.action;
    auto replaced = std::make_shared<uint64_t>(0);
    applyPage([this,pattern,replacement,options,offset,action,replaced,presentResults] {
        start([this,pattern,replacement,options,offset,action,replaced] {
            searchResult_ = {};
            if (action == Action::ReplaceAll) {
                replaceDiskBytes(*document_,pattern,replacement.bytes,options,nullptr,*replaced,progress_,error_); return;
            }
            const bool enumeration = action == Action::All || action == Action::Count || action == Action::Mark;
            auto query = options;
            if (action == Action::Count) query.resultLimit = 0;
            if (!searchDiskBytes(*document_,pattern,query,offset,enumeration,searchResult_,progress_,error_)) return;
            if (action == Action::ReplaceOne && searchResult_.found)
                replaceDiskBytes(*document_,pattern,replacement.bytes,options,&searchResult_.match,*replaced,progress_,error_);
        },[this,action,replacement,replaced,presentResults] {
            if (!error_.empty()) return;
            byteVersion_ = document_->version();
            if (action == Action::ReplaceOne || action == Action::ReplaceAll) {
                marks_.clear();
                const auto position = action == Action::ReplaceOne && *replaced ?
                    searchResult_.match.begin+replacement.bytes.size() : page_.begin;
                regexMessage_ = "字节替换 "+std::to_string(*replaced)+" 处，可撤销。";
                searchResult_ = {}; loadPage(position); return;
            }
            if (action == Action::Count || action == Action::All || action == Action::Mark) {
                SetStatusText("字节匹配："+std::to_string(searchResult_.count)+(searchResult_.limited ? "（显示结果已达上限）" : ""));
                if (action == Action::Mark) { marks_ = searchResult_.matches; renderMarks(); }
                if (action == Action::All && presentResults && !searchResult_.matches.empty()) {
                    DiskSearchResults dialog(this,searchResult_);
                    if (dialog.ShowModal() == wxID_OK && dialog.selection() >= 0)
                        selectMatch(searchResult_.matches[static_cast<size_t>(dialog.selection())]);
                }
                return;
            }
            if (searchResult_.found) selectMatch(searchResult_.match);
            else SetStatusText("没有找到字节匹配。");
        });
    });
}
