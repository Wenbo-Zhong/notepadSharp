#pragma once
#include "App.h"
#include "NativeEditor.h"
#include "DialogLanguage.h"
#include "NativeMessageDialog.h"
#include <wx/srchctrl.h>
#include <wx/clipbrd.h>
#include <map>
#include <set>
#include <algorithm>
#include <numeric>

class SearchResultsPanel final : public LanguagePanel {
public:
    SearchResultsPanel(wxWindow *parent,std::function<void(const SearchResult &)> navigate,
                       std::function<void(const std::vector<size_t> &)> replace,
                       std::function<void()> cancel,std::function<void()> close)
        : LanguagePanel(parent),navigate_(std::move(navigate)),replace_(std::move(replace)),close_(std::move(close)) {
        auto *root = new wxBoxSizer(wxVERTICAL),*tools = new wxBoxSizer(wxHORIZONTAL);
        auto *caption=new wxStaticText(this,wxID_ANY,"搜索结果"); caption->SetName("search_result_caption");
        language_.misc(caption,"find-result-caption");
        tools->Add(caption,0,wxALIGN_CENTER_VERTICAL|wxRIGHT,FromDIP(8));
        filter_ = new wxSearchCtrl(this,wxID_ANY);
        filter_->SetDescriptiveText("过滤文件名或结果内容");
        tools->Add(filter_,1,wxRIGHT,FromDIP(8));
        auto *copy = new wxButton(this,wxID_ANY,"复制");
        auto *paths = new wxButton(this,wxID_ANY,"复制路径");
        clear_ = new wxButton(this,wxID_ANY,"清除历史");
        auto *find = new wxButton(this,wxID_ANY,"在结果中查找…"); find->SetName("find_in_results_button");
        find->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { if (findInResults_) findInResults_(sourceFiles()); });
        selected_ = new wxButton(this,wxID_ANY,"替换选中的文件…");
        all_ = new wxButton(this,wxID_ANY,"全部替换…");
        cancel_ = new wxButton(this,wxID_ANY,"取消任务");
        auto *hide = new wxButton(this,wxID_ANY,"隐藏");
        for (const auto &binding : std::vector<std::pair<wxWindow *,const char *>>{
            {find,"finder-find-in-finder"},{copy,"finder-copy"},{paths,"finder-copy-selected-paths"},
            {clear_,"finder-clear-all"},{cancel_,"common-cancel"}}) language_.misc(binding.first,binding.second);
        copy->SetName("search_copy_lines"); clear_->SetName("search_clear_all");
        for (auto *button : {find,copy,paths,clear_,selected_,all_,cancel_,hide}) tools->Add(button,0,wxRIGHT,FromDIP(4));
        root->Add(tools,0,wxEXPAND|wxALL,FromDIP(5));
        status_ = new wxStaticText(this,wxID_ANY,"");
        root->Add(status_,0,wxEXPAND|wxLEFT|wxRIGHT|wxBOTTOM,FromDIP(5));
        editor_ = new NativeEditor(this);
        editor_->SetName("search_result_history");
        editor_->SendMsg(SCI_SETCODEPAGE,SC_CP_UTF8);
        editor_->SendMsg(SCI_SETREADONLY,true);
        editor_->SendMsg(SCI_SETUNDOCOLLECTION,false);
        editor_->SendMsg(SCI_USEPOPUP,SC_POPUP_NEVER);
        editor_->SendMsg(SCI_SETMARGINTYPEN,0,SC_MARGIN_SYMBOL);
        editor_->SendMsg(SCI_SETMARGINMASKN,0,SC_MASK_FOLDERS);
        editor_->SendMsg(SCI_SETMARGINSENSITIVEN,0,true);
        editor_->SendMsg(SCI_SETMARGINWIDTHN,0,FromDIP(20));
        editor_->SendMsg(SCI_SETMARGINWIDTHN,1,0);
        for (int marker = SC_MARKNUM_FOLDEREND;marker <= SC_MARKNUM_FOLDEROPEN;++marker)
            editor_->SendMsg(SCI_MARKERDEFINE,marker,
                marker == SC_MARKNUM_FOLDER || marker == SC_MARKNUM_FOLDEREND ? SC_MARK_BOXPLUS :
                marker == SC_MARKNUM_FOLDEROPEN || marker == SC_MARKNUM_FOLDEROPENMID ? SC_MARK_BOXMINUS : SC_MARK_EMPTY);
        root->Add(editor_,1,wxEXPAND);
        SetSizer(root);
        setSettings({});
        filter_->Bind(wxEVT_TEXT,[this](wxCommandEvent &) { rebuild(); });
        editor_->Bind(wxEVT_STC_MARGINCLICK,[this](wxStyledTextEvent &e) {
            const auto line = editor_->SendMsg(SCI_LINEFROMPOSITION,e.GetPosition());
            if (line >= 0 && size_t(line) < lines_.size() && lines_[line].kind != Kind::Match) toggleFold(line);
        });
        editor_->Bind(wxEVT_STC_DOUBLECLICK,[this](wxStyledTextEvent &e) { activate(e.GetPosition()); });
        editor_->Bind(wxEVT_KEY_DOWN,[this](wxKeyEvent &e) {
            if (e.GetKeyCode() == WXK_RETURN) activate(editor_->SendMsg(SCI_GETCURRENTPOS));
            else if (e.GetKeyCode() == WXK_F4) navigateNext(!e.ShiftDown());
            else e.Skip();
        });
        editor_->Bind(wxEVT_CONTEXT_MENU,[this](wxContextMenuEvent &) {
            wxMenu menu; buildMenu(menu);
            PopupMenu(&menu);
        });
        copy->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { copyResults(); });
        paths->SetName("search_copy_paths");
        paths->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { copyPaths(); });
        clear_->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { if (!volatile_) clearHistory(); });
        selected_->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { confirmReplace(false); });
        all_->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { confirmReplace(true); });
        cancel_->Bind(wxEVT_BUTTON,[cancel=std::move(cancel)](wxCommandEvent &) { cancel(); });
        hide->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { if (close_) close_(); });
        selected_->Disable(); all_->Disable(); cancel_->Disable();
    }
    void buildMenu(wxMenu &menu) {
        const auto collapse=wxWindow::NewControlId(),expand=wxWindow::NewControlId(),
            remove=wxWindow::NewControlId(),find=wxWindow::NewControlId(),
            verbatim=wxWindow::NewControlId(),copy=wxWindow::NewControlId(),paths=wxWindow::NewControlId(),
            select=wxWindow::NewControlId(),clear=wxWindow::NewControlId(),open=wxWindow::NewControlId(),
            wrap=wxWindow::NewControlId(),purge=wxWindow::NewControlId();
        const auto append=[&](int id,const char *key,const char *fallback) {
            menu.Append(id,wxString::FromUTF8(nativeMiscString(resultLanguage_,key,fallback)));
        };
        append(find,"finder-find-in-finder","在这些搜索结果中查找…");
        if (volatile_) append(remove,"finder-close-this","关闭这些搜索结果");
        menu.AppendSeparator();
        append(collapse,"finder-collapse-all","折叠全部"); append(expand,"finder-uncollapse-all","展开全部");
        menu.AppendSeparator();
        menu.Append(verbatim,wxString::FromUTF8(nativeCommandString(resultLanguage_,CmdCopy,"复制")));
        append(copy,"finder-copy","复制所选行"); append(paths,"finder-copy-selected-paths","复制所选路径");
        menu.Append(select,wxString::FromUTF8(nativeCommandString(resultLanguage_,CmdSelectAll,"全选")));
        append(clear,"finder-clear-all","清除全部");
        menu.AppendSeparator(); append(open,"finder-open-selected-paths","打开所选路径");
        menu.AppendSeparator();
        menu.AppendCheckItem(wrap,wxString::FromUTF8(nativeMiscString(resultLanguage_,"finder-wrap-long-lines","长行自动换行")));
        menu.AppendCheckItem(purge,wxString::FromUTF8(nativeMiscString(resultLanguage_,"finder-purge-for-every-search","每次搜索前清除")));
        menu.Enable(verbatim,editor_->SendMsg(SCI_GETSELECTIONSTART)!=editor_->SendMsg(SCI_GETSELECTIONEND));
        menu.Enable(clear,!volatile_); menu.Enable(purge,!volatile_);
        menu.Check(wrap,wrap_); menu.Check(purge,purge_ && !volatile_);
        menu.Bind(wxEVT_MENU,[this](wxCommandEvent &) { if (findInResults_) findInResults_(sourceFiles()); },find);
        menu.Bind(wxEVT_MENU,[this](wxCommandEvent &) { foldAll(true); },collapse);
        menu.Bind(wxEVT_MENU,[this](wxCommandEvent &) { foldAll(false); },expand);
        menu.Bind(wxEVT_MENU,[this](wxCommandEvent &) { if (volatile_ && close_) close_(); },remove);
        menu.Bind(wxEVT_MENU,[this](wxCommandEvent &) { editor_->SendMsg(SCI_COPY); },verbatim);
        menu.Bind(wxEVT_MENU,[this](wxCommandEvent &) { copyResults(); },copy);
        menu.Bind(wxEVT_MENU,[this](wxCommandEvent &) { copyPaths(); },paths);
        menu.Bind(wxEVT_MENU,[this](wxCommandEvent &) { editor_->SendMsg(SCI_SELECTALL); },select);
        menu.Bind(wxEVT_MENU,[this](wxCommandEvent &) { if (!volatile_) clearHistory(); },clear);
        menu.Bind(wxEVT_MENU,[this](wxCommandEvent &) {
            const auto paths=selectedPaths(); if (openPaths_ && !paths.empty()) openPaths_(paths);
        },open);
        menu.Bind(wxEVT_MENU,[this](wxCommandEvent &) { changePreferences(!wrap_,purge_); },wrap);
        menu.Bind(wxEVT_MENU,[this](wxCommandEvent &) { if (!volatile_) changePreferences(wrap_,!purge_); },purge);
    }
    void setSettings(const EditorSettings &settings) {
        resultLanguage_.commandTranslations.clear();
        for (int command : {CmdCopy,CmdSelectAll}) {
            const auto found=settings.commandTranslations.find(command);
            if (found!=settings.commandTranslations.end()) resultLanguage_.commandTranslations.emplace(*found);
        }
        resultLanguage_.dialogTranslations.clear();
        for (const auto &[key,value] : settings.dialogTranslations)
            if (key.compare(0,12,"MiscStrings/")==0 || key=="@NativeLanguage") resultLanguage_.dialogTranslations.emplace(key,value);
        language_.apply(this,settings);
        budget_ = ResourceLimits::mib(settings.resources.searchMemoryMiB);
        if (!volatile_) { purge_=settings.finderPurge; wrap_=settings.finderWrap; }
        onePerLine_ = settings.finderOneEntryPerLine;
        editor_->SendMsg(SCI_SETWRAPMODE,wrap_ ? SC_WRAP_WORD : SC_WRAP_NONE);
        const bool dark = settings.theme == "Dark";
        const auto background = dark ? 0x282828 : 0xFFFFFF,foreground = dark ? 0xE0E0E0 : 0x202020;
        editor_->SendMsg(SCI_STYLESETFORE,STYLE_DEFAULT,foreground);
        editor_->SendMsg(SCI_STYLESETBACK,STYLE_DEFAULT,background);
        auto font = wxFontInfo(settings.fontSize).Family(wxFONTFAMILY_TELETYPE);
        if (!settings.fontFace.empty()) font.FaceName(wxString::FromUTF8(settings.fontFace));
        editor_->StyleSetFont(STYLE_DEFAULT,wxFont(font));
        editor_->SendMsg(SCI_STYLECLEARALL);
        editor_->SendMsg(SCI_STYLESETBOLD,1,true); editor_->SendMsg(SCI_STYLESETBOLD,2,true);
        editor_->SendMsg(SCI_STYLESETFORE,1,dark ? 0xFFC080 : 0x804000);
        editor_->SendMsg(SCI_STYLESETFORE,2,dark ? 0xC0E0A0 : 0x305020);
        editor_->SendMsg(SCI_STYLESETFORE,3,dark ? 0xB0B0B0 : 0x707070);
        editor_->SendMsg(SCI_STYLESETBACK,4,dark ? 0x306080 : 0x80E8FF);
        editor_->SendMsg(SCI_STYLESETBOLD,4,true);
        editor_->SendMsg(SCI_STYLESETFORE,5,dark ? 0xB0E0B0 : 0x306030);
        prune(); rebuild();
    }
    void focusResults() { editor_->SetFocus(); }
    void setVolatile(bool value) { volatile_=value; if (value) purge_=false; clear_->Enable(!value); }
    void setOpenPaths(std::function<void(const std::vector<std::string> &)> open) { openPaths_=std::move(open); }
    void setPreferencesHandler(std::function<bool(bool,bool)> save) { savePreferences_=std::move(save); }
    void setFindInResults(std::function<void(const std::vector<ResultSearchSource> &)> find) { findInResults_ = std::move(find); }
    std::vector<ResultSearchSource> sourceFiles() const {
        std::vector<ResultSearchSource> files;
        std::map<std::pair<std::string,int>,size_t> indices;
        for (const auto &batch : batches_) for (const auto &hit : batch.rows) {
            const auto key = std::make_pair(hit.path,hit.path.empty() ? hit.doc : 0);
            auto [entry,added] = indices.emplace(key,files.size());
            if (added) files.push_back({hit.doc,hit.path,hit.label,{}});
            files[entry->second].lines.push_back(hit.line);
        }
        for (auto &file : files) {
            std::sort(file.lines.begin(),file.lines.end());
            file.lines.erase(std::unique(file.lines.begin(),file.lines.end()),file.lines.end());
        }
        return files;
    }
    void setResults(const std::string &summary,const std::vector<SearchResult> &rows,bool preview,bool retainSource = false) {
        invalidate();
        if (purge_ && !retainSource) clearHistory();
        busy_ = false; cancel_->Disable();
        for (const auto &batch : batches_) collapsed_.insert(batchKey(batch.id));
        Batch batch; batch.id = ++serial_; batch.rows = rows;
        auto search = summary.find("搜索：");
        auto end = search == std::string::npos ? std::string::npos : summary.find('\n',search);
        batch.title = search == std::string::npos ? summary.substr(0,summary.find('\n')) : summary.substr(search,end-search);
        if (batch.title.size() > 300) {
            size_t end = 300;
            while (end && (static_cast<unsigned char>(batch.title[end])&0xc0) == 0x80) --end;
            batch.title.resize(end);
        }
        batch.bytes = estimate(rows)+batch.title.size();
        if (batch.bytes > budget_) {
            status_->SetLabel("结果历史超过当前搜索内存预算；请提高预算后重试。"); rebuild(); return;
        }
        const auto id = batch.id;
        batches_.insert(batches_.begin(),std::move(batch)); prune();
        previewBatch_ = preview ? id : 0;
        selected_->Enable(preview); all_->Enable(preview);
        status_->SetLabel(wxString::Format("本次 %zu 个匹配；保留 %zu 轮搜索。双击跳转；F4 / Shift+F4。",rows.size(),batches_.size()));
        currentBatch_ = id; currentHit_ = SIZE_MAX;
        rebuild(); editor_->SendMsg(SCI_SETSEL,0,0); Layout();
    }
    void setProgress(const std::string &message,bool busy) {
        busy_ = busy;
        if (busy) { invalidate(); if (!message.empty()) status_->SetLabel(wxString::FromUTF8(message)); }
        cancel_->Enable(busy);
    }
    void invalidate() {
        if (previewBatch_) status_->SetLabel("源文档已变化；请重新预览后替换。历史跳转会校验源内容。");
        previewBatch_ = 0; selected_->Disable(); all_->Disable();
    }
    void clearHistory() {
        batches_.clear(); collapsed_.clear(); currentBatch_ = 0; currentHit_ = SIZE_MAX; invalidate(); rebuild();
    }
    size_t batchCount() const { return batches_.size(); }
    size_t visibleCount() const { return visibleHits_; }
    size_t matchLineCount() const {
        return std::count_if(lines_.begin(),lines_.end(),[](const auto &line) { return line.kind == Kind::Match; });
    }
    wxSearchCtrl *filterControl() const { return filter_; }
    NativeEditor *resultControl() const { return editor_; }
    bool replacementEnabled() const { return all_->IsEnabled(); }
    bool navigateNext(bool forward) {
        if (batches_.empty()) return false;
        const auto line = editor_->SendMsg(SCI_LINEFROMPOSITION,editor_->SendMsg(SCI_GETCURRENTPOS));
        auto id = line >= 0 && size_t(line) < lines_.size() ? lines_[line].batch : batches_.front().id;
        auto *batch = findBatch(id);
        if (!batch || batch->rows.empty()) return true;
        auto next = currentBatch_ != id || currentHit_ == SIZE_MAX ? (forward ? 0 : batch->rows.size()-1) :
            forward ? (currentHit_+1)%batch->rows.size() : (currentHit_+batch->rows.size()-1)%batch->rows.size();
        reveal(id,next); currentBatch_ = id; currentHit_ = next;
        navigate_(batch->rows[next]); return true;
    }
private:
    enum class Kind { Batch, File, Match };
    struct Batch { uint64_t id = 0; std::string title; std::vector<SearchResult> rows; size_t bytes = 0; };
    struct Span { size_t begin,end,index; };
    struct Line {
        Kind kind; uint64_t batch; std::string key;
        std::vector<size_t> hits; std::vector<Span> spans;
    };
    struct Position {
        Kind kind=Kind::Batch;
        uint64_t batch=0;
        std::string key;
        size_t hit=SIZE_MAX,column=0;
        bool span=false;
    };
    std::vector<Batch> batches_;
    std::vector<Line> lines_;
    std::set<std::string> collapsed_;
    uint64_t serial_ = 0,previewBatch_ = 0,currentBatch_ = 0;
    size_t currentHit_ = SIZE_MAX,visibleHits_ = 0,budget_ = 0;
    bool busy_ = false,purge_ = false,onePerLine_ = true,wrap_ = false,volatile_ = false;
    std::function<void(const SearchResult &)> navigate_;
    std::function<void(const std::vector<size_t> &)> replace_;
    std::function<void(const std::vector<ResultSearchSource> &)> findInResults_;
    std::function<void()> close_;
    std::function<void(const std::vector<std::string> &)> openPaths_;
    std::function<bool(bool,bool)> savePreferences_;
    wxSearchCtrl *filter_ = nullptr;
    NativeEditor *editor_ = nullptr;
    wxStaticText *status_ = nullptr;
    wxButton *selected_ = nullptr,*all_ = nullptr,*cancel_ = nullptr,*clear_ = nullptr;
    DialogLanguage language_;
    EditorSettings resultLanguage_;
    void changePreferences(bool wrap,bool purge) {
        if (!volatile_ && savePreferences_ && !savePreferences_(wrap,purge)) return;
        wrap_=wrap; purge_=volatile_ ? false : purge;
        editor_->SendMsg(SCI_SETWRAPMODE,wrap_ ? SC_WRAP_WORD : SC_WRAP_NONE);
    }
    std::pair<intptr_t,intptr_t> selectedLines() const {
        const auto a=editor_->SendMsg(SCI_GETSELECTIONSTART),b=editor_->SendMsg(SCI_GETSELECTIONEND);
        return {editor_->SendMsg(SCI_LINEFROMPOSITION,a),editor_->SendMsg(SCI_LINEFROMPOSITION,b>a ? b-1 : b)};
    }
    std::vector<std::string> selectedPaths() const {
        std::vector<std::string> paths;
        std::set<std::string> seen;
        const auto [first,last]=selectedLines();
        for (auto i=first;i<=last && i>=0 && size_t(i)<lines_.size();++i) {
            const auto &line=lines_[i]; const auto *batch=findBatch(line.batch);
            if (!batch || line.kind==Kind::Batch) continue;
            for (size_t index : line.hits) {
                const auto &path=batch->rows[index].path;
                if (!path.empty() && seen.insert(path).second) paths.push_back(path);
            }
        }
        return paths;
    }
    static void copyText(const std::string &text) {
        if (!text.empty() && wxTheClipboard->Open()) {
            wxTheClipboard->SetData(new wxTextDataObject(wxString::FromUTF8(text))); wxTheClipboard->Close();
        }
    }
    std::string hits(size_t count) const {
        auto text=nativeMiscString(resultLanguage_,"find-result-hits","($INT_REPLACE$ 个匹配)");
        replaceNativeLanguageToken(text,"$INT_REPLACE$",std::to_string(count));
        return text;
    }
    Position capturePosition(intptr_t position) const {
        const auto index=editor_->SendMsg(SCI_LINEFROMPOSITION,position);
        if (index<0 || size_t(index)>=lines_.size()) return {};
        const auto &line=lines_[index];
        const auto begin=editor_->SendMsg(SCI_POSITIONFROMLINE,index);
        Position result{line.kind,line.batch,line.key,line.hits.empty() ? SIZE_MAX : line.hits.front(),
            size_t(std::max<intptr_t>(0,position-begin)),false};
        for (const auto &span : line.spans) if (result.column>=span.begin && result.column<=span.end) {
            result.hit=span.index; result.column-=span.begin; result.span=true; break;
        }
        return result;
    }
    intptr_t restorePosition(const Position &position) const {
        if (!position.batch) return 0;
        for (size_t i=0;i<lines_.size();++i) {
            const auto &line=lines_[i];
            if (line.kind!=position.kind || line.batch!=position.batch || line.key!=position.key ||
                (position.kind==Kind::Match && std::find(line.hits.begin(),line.hits.end(),position.hit)==line.hits.end())) continue;
            const auto begin=editor_->SendMsg(SCI_POSITIONFROMLINE,i);
            if (position.span) for (const auto &span : line.spans) if (span.index==position.hit)
                return begin+span.begin+std::min(position.column,span.end-span.begin);
            const auto end=editor_->SendMsg(SCI_GETLINEENDPOSITION,i);
            return begin+std::min<intptr_t>(position.column,end-begin);
        }
        return 0;
    }
    static std::string batchKey(uint64_t id) { return "batch:"+std::to_string(id); }
    static size_t estimate(const std::vector<SearchResult> &rows) {
        size_t bytes = sizeof(Batch);
        for (const auto &hit : rows)
            bytes += 4*(sizeof(SearchResult)+hit.path.size()+hit.label.size()+hit.snippet.size()+hit.replacement.size()+
                hit.sourceHash.size()+hit.encoding.size()+hit.diskVersion.size());
        return bytes;
    }
    Batch *findBatch(uint64_t id) {
        for (auto &batch : batches_) if (batch.id == id) return &batch;
        return nullptr;
    }
    const Batch *findBatch(uint64_t id) const {
        for (const auto &batch : batches_) if (batch.id == id) return &batch;
        return nullptr;
    }
    void prune() {
        size_t bytes = 0;
        for (const auto &batch : batches_) bytes += batch.bytes;
        while (!batches_.empty() && bytes > budget_) {
            bytes -= batches_.back().bytes; batches_.pop_back();
        }
        // Forget fold keys for discarded history as well.
        for (auto it = collapsed_.begin();it != collapsed_.end();) {
            bool retained = false;
            for (const auto &batch : batches_) {
                const auto key = batchKey(batch.id);
                if (*it == key || it->compare(0,key.size()+1,key+":") == 0) { retained = true; break; }
            }
            if (!retained) it = collapsed_.erase(it); else ++it;
        }
        if (previewBatch_ && !findBatch(previewBatch_)) invalidate();
    }
    static std::string display(const std::string &text,std::vector<size_t> *positions = nullptr) {
        std::string value;
        for (char ch : text) {
            if (positions) positions->push_back(value.size());
            if (ch == '\r') value += "\\r"; else if (ch == '\n') value += "\\n";
            else if (ch == '\0') value += "\\0"; else value += ch;
        }
        if (positions) positions->push_back(value.size());
        return value;
    }
    void rebuild() {
        const auto anchor=capturePosition(editor_->SendMsg(SCI_GETANCHOR)),
            caret=capturePosition(editor_->SendMsg(SCI_GETCURRENTPOS));
        const auto firstVisible=editor_->SendMsg(SCI_GETFIRSTVISIBLELINE),horizontal=editor_->SendMsg(SCI_GETXOFFSET);
        lines_.clear(); visibleHits_ = 0;
        std::string text,styles;
        std::vector<int> levels;
        const auto filter = filter_->GetValue().Lower();
        auto add = [&](Line line,std::string value,int style,int level) {
            lines_.push_back(std::move(line)); levels.push_back(level);
            text += value+'\n'; styles.append(value.size()+1,char(style));
        };
        for (const auto &batch : batches_) {
            std::vector<std::pair<std::string,std::vector<size_t>>> files;
            std::map<std::string,size_t> fileIndices;
            for (size_t i = 0;i < batch.rows.size();++i) {
                const auto &hit = batch.rows[i];
                if (!filter.empty() && !wxString::FromUTF8(hit.path+" "+hit.label+" "+hit.snippet+" "+hit.replacement).Lower().Contains(filter)) continue;
                const auto identity = hit.path+"\n"+std::to_string(hit.doc)+"\n"+hit.label;
                auto [it,inserted] = fileIndices.emplace(identity,files.size());
                if (inserted) files.push_back({hit.path.empty() ? hit.label : hit.path,{}});
                files[it->second].second.push_back(i); ++visibleHits_;
            }
            if (files.empty() && !filter.empty()) continue;
            std::vector<size_t> all;
            for (const auto &file : files) all.insert(all.end(),file.second.begin(),file.second.end());
            add({Kind::Batch,batch.id,batchKey(batch.id),all,{}},
                display(batch.title)+"  ("+std::to_string(all.size())+" 个匹配，"+std::to_string(files.size())+" 个文件)",1,
                SC_FOLDLEVELBASE|SC_FOLDLEVELHEADERFLAG);
            for (const auto &file : files) {
                add({Kind::File,batch.id,batchKey(batch.id)+":"+file.first,file.second,{}},
                    "  "+display(file.first)+" "+hits(file.second.size()),2,
                    (SC_FOLDLEVELBASE+1)|SC_FOLDLEVELHEADERFLAG);
                std::vector<std::vector<size_t>> groups;
                std::map<std::pair<size_t,uint64_t>,size_t> lineIndices;
                for (size_t index : file.second) {
                    if (!onePerLine_) { groups.push_back({index}); continue; }
                    const auto &hit = batch.rows[index];
                    auto [it,inserted] = lineIndices.emplace(std::make_pair(hit.line,hit.snippetSourceBegin),groups.size());
                    if (inserted) groups.emplace_back();
                    groups[it->second].push_back(index);
                }
                for (const auto &indices : groups) {
                    Line line{Kind::Match,batch.id,{},indices,{}};
                    std::string value = "    "+nativeMiscString(resultLanguage_,"find-result-line-prefix","行")+" "+
                        std::to_string(batch.rows[indices.front()].line)+": ";
                    const auto prefix = value.size();
                    std::map<uint64_t,std::pair<size_t,std::vector<size_t>>> fragments;
                    for (size_t index : indices) {
                        const auto &hit = batch.rows[index];
                        auto it = fragments.find(hit.snippetSourceBegin);
                        if (it == fragments.end()) {
                            if (!fragments.empty()) value += " … ";
                            const auto offset = value.size();
                            std::vector<size_t> positions;
                            value += display(hit.snippet,&positions);
                            it = fragments.emplace(hit.snippetSourceBegin,std::make_pair(offset,std::move(positions))).first;
                        }
                        const auto &positions = it->second.second;
                        const auto a = std::min(hit.snippetMatchBegin,positions.size()-1);
                        const auto b = std::min(hit.snippetMatchEnd,positions.size()-1);
                        line.spans.push_back({it->second.first+positions[a],it->second.first+positions[b],index});
                    }
                    const auto replacementStart = value.size();
                    if (batch.id == previewBatch_) {
                        value += "  → ";
                        for (size_t n = 0;n < indices.size();++n) {
                            if (n) value += " | ";
                            const auto &hit = batch.rows[indices[n]];
                            value += hit.replaceable ? display(hit.replacement) : "跳过（只读或无变化）";
                        }
                    }
                    const auto base = text.size();
                    add(std::move(line),value,0,SC_FOLDLEVELBASE+2);
                    std::fill(styles.begin()+base,styles.begin()+base+prefix,char(3));
                    for (const auto &span : lines_.back().spans)
                        std::fill(styles.begin()+base+span.begin,styles.begin()+base+span.end,char(4));
                    std::fill(styles.begin()+base+replacementStart,styles.end()-1,char(5));
                }
            }
        }
        editor_->SendMsg(SCI_SETREADONLY,false); editor_->SendMsg(SCI_CLEARALL);
        editor_->SendMsg(SCI_ADDTEXT,text.size(),reinterpret_cast<intptr_t>(text.data()));
        editor_->SendMsg(SCI_STARTSTYLING,0);
        editor_->SendMsg(SCI_SETSTYLINGEX,styles.size(),reinterpret_cast<intptr_t>(styles.data()));
        editor_->SendMsg(SCI_SHOWLINES,0,lines_.size());
        for (size_t i = 0;i < lines_.size();++i) {
            editor_->SendMsg(SCI_SETFOLDLEVEL,i,levels[i]);
            editor_->SendMsg(SCI_SETFOLDEXPANDED,i,true);
        }
        for (size_t i = 0;i < lines_.size();++i)
            if (lines_[i].kind != Kind::Match && collapsed_.count(lines_[i].key))
                editor_->SendMsg(SCI_FOLDLINE,i,SC_FOLDACTION_CONTRACT);
        editor_->SendMsg(SCI_SETREADONLY,true);
        editor_->SendMsg(SCI_SETSEL,restorePosition(anchor),restorePosition(caret));
        editor_->SendMsg(SCI_SETFIRSTVISIBLELINE,firstVisible); editor_->SendMsg(SCI_SETXOFFSET,horizontal);
    }
    void toggleFold(size_t line) {
        const bool expanded = editor_->SendMsg(SCI_GETFOLDEXPANDED,line);
        if (expanded) collapsed_.insert(lines_[line].key); else collapsed_.erase(lines_[line].key);
        editor_->SendMsg(SCI_FOLDLINE,line,SC_FOLDACTION_TOGGLE);
    }
    void foldAll(bool collapse) {
        for (size_t i = 0;i < lines_.size();++i) if (lines_[i].kind != Kind::Match) {
            if (collapse) collapsed_.insert(lines_[i].key); else collapsed_.erase(lines_[i].key);
        }
        rebuild();
    }
    void reveal(uint64_t id,size_t index) {
        for (size_t i = 0;i < lines_.size();++i) {
            const auto &line = lines_[i];
            if (line.batch != id || line.kind != Kind::Match) continue;
            for (const auto &span : line.spans) if (span.index == index) {
                editor_->SendMsg(SCI_ENSUREVISIBLE,i);
                for (size_t parent = 0;parent < i;++parent)
                    if (lines_[parent].kind != Kind::Match && editor_->SendMsg(SCI_GETFOLDEXPANDED,parent))
                        collapsed_.erase(lines_[parent].key);
                const auto begin = editor_->SendMsg(SCI_POSITIONFROMLINE,i);
                editor_->SendMsg(SCI_SETSEL,begin+span.begin,begin+span.end);
                editor_->SendMsg(SCI_SCROLLCARET); return;
            }
        }
    }
    void activate(intptr_t position) {
        const auto number = editor_->SendMsg(SCI_LINEFROMPOSITION,position);
        if (number < 0 || size_t(number) >= lines_.size()) return;
        const auto &line = lines_[number];
        if (line.kind != Kind::Match) { toggleFold(number); return; }
        auto *batch = findBatch(line.batch);
        if (!batch || line.hits.empty()) return;
        const auto offset = position-editor_->SendMsg(SCI_POSITIONFROMLINE,number);
        size_t index = line.hits.front();
        for (const auto &span : line.spans) if (offset >= intptr_t(span.begin)) {
            index = span.index; if (offset <= intptr_t(span.end)) break;
        }
        currentBatch_ = batch->id; currentHit_ = index;
        navigate_(batch->rows[index]);
    }
    std::vector<size_t> selection(uint64_t id) const {
        std::set<size_t> selected;
        const auto a = editor_->SendMsg(SCI_GETSELECTIONSTART),b = editor_->SendMsg(SCI_GETSELECTIONEND);
        const auto first = editor_->SendMsg(SCI_LINEFROMPOSITION,a);
        const auto last = editor_->SendMsg(SCI_LINEFROMPOSITION,b > a ? b-1 : b);
        for (auto i = first;i <= last && size_t(i) < lines_.size();++i)
            if (i >= 0 && lines_[i].batch == id) selected.insert(lines_[i].hits.begin(),lines_[i].hits.end());
        return {selected.begin(),selected.end()};
    }
    void confirmReplace(bool all) {
        if (!previewBatch_ || busy_) return;
        const auto id = previewBatch_;
        auto *batch = findBatch(id); if (!batch) return;
        auto selected = selection(id);
        if (all) { selected.resize(batch->rows.size()); std::iota(selected.begin(),selected.end(),0); }
        std::set<std::string> files;
        selected.erase(std::remove_if(selected.begin(),selected.end(),[&](size_t i) { return !batch->rows[i].replaceable; }),selected.end());
        for (size_t index : selected) files.insert(batch->rows[index].path);
        if (files.empty()) { status_->SetLabel("请选中本轮预览中要替换的文件或结果行。"); return; }
        NativeMessageDialog dialog(this,wxString::Format("应用 %zu 个文件中的全部预览匹配？\n打开文档可撤销；关闭文件直接写入磁盘。",files.size()),
                               "确认目录替换",wxYES_NO|wxNO_DEFAULT|wxICON_QUESTION);
        dialog.SetLayoutDirection(GetLayoutDirection());
        dialog.SetYesNoLabels("应用替换","取消");
        if (dialog.ShowModal() == wxID_YES && previewBatch_ == id && !busy_) replace_(selected);
    }
    void copyResults() {
        auto [first,last]=selectedLines();
        if (first<0 || size_t(first)>=lines_.size()) return;
        if (first==last && lines_[first].kind!=Kind::Match)
            last=editor_->SendMsg(SCI_GETLASTCHILD,first,-1);
        std::string text,previous;
        for (auto i=first;i<=last && i>=0 && size_t(i)<lines_.size();++i) {
            const auto &line=lines_[i]; const auto *batch=findBatch(line.batch);
            if (!batch || line.kind!=Kind::Match || line.hits.empty()) continue;
            std::string value(editor_->SendMsg(SCI_LINELENGTH,i)+1,'\0');
            const auto length=editor_->SendMsg(SCI_GETLINE,i,reinterpret_cast<intptr_t>(value.data()));
            value.resize(length);
            while (!value.empty() && (value.back()=='\r' || value.back()=='\n')) value.pop_back();
            if (batch->id==previewBatch_) {
                std::string suffix="  → ";
                for (size_t n=0;n<line.hits.size();++n) {
                    if (n) suffix+=" | ";
                    const auto &hit=batch->rows[line.hits[n]];
                    suffix+=hit.replaceable ? display(hit.replacement) : "跳过（只读或无变化）";
                }
                if (value.size()>=suffix.size()) value.resize(value.size()-suffix.size());
            }
            if (value==previous) continue;
            previous=value;
            const auto prefix="    "+nativeMiscString(resultLanguage_,"find-result-line-prefix","行")+" "+
                std::to_string(batch->rows[line.hits.front()].line)+": ";
            text+=value.substr(prefix.size())+'\n';
        }
        copyText(text);
    }
    void copyPaths() {
        // wxTextDataObject handles platform line endings; supply one logical
        // newline per pathname so native clipboard conversion cannot add gaps.
        std::string text; for (const auto &path : selectedPaths()) text+=path+'\n';
        copyText(text);
    }
};
