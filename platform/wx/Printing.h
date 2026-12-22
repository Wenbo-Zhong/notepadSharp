#pragma once
#include "ResourceLimits.h"
#include "Tools.h"
#include "EditorBridge.h"
#include "StreamArtifacts.h"
#include "DiskSyntax.h"
#include "NativeMessageDialog.h"
#include <wx/print.h>
#include <wx/printdlg.h>
#include <wx/dcmemory.h>
#include <wx/progdlg.h>
#include <array>
#include <filesystem>
#include <wx/datetime.h>
#include <wx/filename.h>
#include <wx/intl.h>
#include <map>
#include "NotepadSharpExtensions.h"

struct PrintContext {
    std::string file, selection, word, lineText, appPath;
    uint64_t line = 0, column = 0;
    uint64_t sourceLineOffset = 0;
    bool sourceContinuation = false;
    wxDateTime time = wxDateTime::Now();
    wxString expand(const std::string &input,int page) const {
        const auto path = std::filesystem::u8path(file),app = std::filesystem::u8path(appPath);
        const auto parts = originalFileNameParts(path.filename().u8string());
        const auto date = [](const wxString &s) { const auto b = s.ToUTF8(); return std::string(b.data(),b.length()); };
        const std::map<std::string,std::string> tokens = {
            {"FULL_CURRENT_PATH",file},{"CURRENT_DIRECTORY",path.parent_path().u8string()},
            {"FILE_NAME",path.filename().u8string()},{"NAME_PART",parts.name},
            {"EXT_PART",parts.extension},{"CURRENT_WORD",selection.empty() ? word : selection},
            {"CURRENT_LINESTR",lineText},{"CURRENT_LINE",std::to_string(line)},{"CURRENT_COLUMN",std::to_string(column)},
            {"NPP_DIRECTORY",app.parent_path().u8string()},{"NPP_FULL_FILE_PATH",appPath},
            {"SHORT_DATE",date(time.FormatDate())},{"LONG_DATE",date(time.Format(wxLocale::GetOSInfo(wxLOCALE_LONG_DATE_FMT)))},
            {"TIME",date(time.Format("%H:%M"))},{"CURRENT_PRINTING_PAGE",std::to_string(page)}
        };
        std::string output;
        for (size_t i = 0;i < input.size();) {
            if (input.compare(i,2,"$(") == 0) {
                const auto end = input.find(')',i+2);
                if (end != std::string::npos) {
                    const auto found = tokens.find(input.substr(i+2,end-i-2));
                    if (found != tokens.end()) { output += found->second; i = end+1; continue; }
                }
            }
            output += input[i++];
        }
        return wxString::FromUTF8(output);
    }
};

// Cache only requested page starts. Preparation scans source bytes once, while
// a preview can revisit pages in any order without rescanning their prefixes.
class PrintLineIndex {
    struct State { uint64_t lines = 0; char previous = 0; };
    std::map<uint64_t,State> points_{{0,{}}};
    uint64_t sourceOffset_;
    bool sourceContinuation_;
public:
    explicit PrintLineIndex(const PrintContext &context)
        :sourceOffset_(context.sourceLineOffset),sourceContinuation_(context.sourceContinuation) {}
    bool apply(EditorBridge *editor,uint64_t begin,const TextEncoding::ByteReader &read,std::string &error) {
        const auto point = std::prev(points_.upper_bound(begin));
        auto state = point->second;
        for (uint64_t at = point->first;at < begin;) {
            std::string bytes;
            if (!read(at,static_cast<size_t>(std::min<uint64_t>(65536,begin-at)),bytes,error)) return false;
            if (bytes.empty()) { error = "打印行号索引读取没有前进。"; return false; }
            for (char c : bytes) {
                if (c == '\r' || (c == '\n' && state.previous != '\r')) ++state.lines;
                state.previous = c;
            }
            at += bytes.size();
        }
        points_[begin] = state;
        const bool continuation = begin ? state.previous != '\r' && state.previous != '\n' : sourceContinuation_;
        editor->send(NS_SCI_SETPRINTLINECONTEXT,sourceOffset_+state.lines,continuation);
        return true;
    }
};

// Both bounded and streaming printouts reserve bands only when configured.
class PrintLayout {
    PrintSettings settings_;
    PrintContext context_;
    wxRect margins_,body_;
    int headerHeight_ = 0,footerHeight_ = 0;
    static wxFont font(const PrintSettings::Band &band) {
        return wxFont(band.size ? band.size : 9,wxFONTFAMILY_SWISS,
            band.style&2 ? wxFONTSTYLE_ITALIC : wxFONTSTYLE_NORMAL,
            band.style&1 ? wxFONTWEIGHT_BOLD : wxFONTWEIGHT_NORMAL,false,wxString::FromUTF8(band.font));
    }
    void drawBand(wxDC &dc,const PrintSettings::Band &band,int y,int height,int page) const {
        if (!band.present()) return;
        dc.SetFont(font(band)); dc.SetTextForeground(*wxBLACK);
        dc.SetClippingRegion(margins_.x,y,margins_.width,height);
        int index = 0;
        for (const auto *text : {&band.left,&band.middle,&band.right}) {
            const auto value = context_.expand(*text,page);
            const auto width = dc.GetTextExtent(value).x;
            const int x = index == 0 ? margins_.x+5 : index == 1 ? margins_.x+(margins_.width-width)/2 :
                margins_.GetRight()+1-width;
            if (!value.empty()) dc.DrawText(value,x,y);
            ++index;
        }
        dc.DestroyClippingRegion();
    }
public:
    PrintLayout(PrintSettings settings = {},PrintContext context = {}):settings_(std::move(settings)),context_(std::move(context)) {}
    wxRect prepare(wxPrintout &print,const wxPageSetupDialogData &setup) {
        print.MapScreenSizeToPageMargins(setup); margins_ = body_ = print.GetLogicalPageMarginsRect(setup);
        auto &dc = *print.GetDC();
        headerHeight_ = footerHeight_ = 0;
        if (settings_.header.present()) {
            dc.SetFont(font(settings_.header)); headerHeight_ = dc.GetCharHeight();
            const int reserve = headerHeight_+headerHeight_/2;
            body_.y += reserve; body_.height -= reserve;
        }
        if (settings_.footer.present()) {
            dc.SetFont(font(settings_.footer)); footerHeight_ = dc.GetCharHeight();
            body_.height -= footerHeight_+footerHeight_/2;
        }
        return body_;
    }
    void draw(wxDC &dc,int page) const {
        drawBand(dc,settings_.header,margins_.y,headerHeight_,page);
        drawBand(dc,settings_.footer,body_.GetBottom()+1+footerHeight_/2,footerHeight_,page);
        dc.SetPen(*wxBLACK_PEN);
        if (headerHeight_) dc.DrawLine(body_.x,body_.y-headerHeight_/4,body_.GetRight()+1,body_.y-headerHeight_/4);
        if (footerHeight_) dc.DrawLine(body_.x,body_.GetBottom()+1+footerHeight_/4,
            body_.GetRight()+1,body_.GetBottom()+1+footerHeight_/4);
    }
    void configure(EditorBridge *editor,bool colours) const {
        for (int i = 0;i < 5;++i) editor->send(SCI_SETMARGINWIDTHN,i,0);
        if (settings_.lineNumbers) {
            editor->send(SCI_SETMARGINTYPEN,0,SC_MARGIN_NUMBER);
            editor->send(SCI_SETMARGINWIDTHN,0,50);
        }
        editor->send(SCI_SETPRINTCOLOURMODE,colours ? settings_.colourMode : SC_PRINT_BLACKONWHITE);
    }
    bool formFeedPageBreak() const { return settings_.formFeedPageBreak; }
    const wxRect &body() const { return body_; }
};

struct PrintSyntax {
    struct Style {
        std::string font;
        int foreground = 0, background = 0xffffff, size = 1200, weight = 400;
        bool italic = false, underline = false;
    };
    std::array<Style,256> palette;
    std::string styles;
    static PrintSyntax capture(const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> &send,int begin,int length) {
        PrintSyntax value;
        send(SCI_COLOURISE,0,-1); // Include context before a selected range.
        std::string bytes(static_cast<size_t>(length)*2+2,'\0');
        Sci_TextRange range{{begin,begin+length},bytes.data()};
        send(SCI_GETSTYLEDTEXT,0,reinterpret_cast<intptr_t>(&range));
        value.styles.resize(length);
        for (int i = 0; i < length; ++i) value.styles[i] = bytes[i*2+1];
        value.palette = capturePalette(send).palette;
        return value;
    }
    static PrintSyntax capturePalette(const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> &send) {
        PrintSyntax value;
        for (size_t i = 0; i < value.palette.size(); ++i) {
            auto &style = value.palette[i];
            std::array<char,1024> font{};
            send(SCI_STYLEGETFONT,i,reinterpret_cast<intptr_t>(font.data())); style.font = font.data();
            style.foreground = static_cast<int>(send(SCI_STYLEGETFORE,i,0));
            style.background = static_cast<int>(send(SCI_STYLEGETBACK,i,0));
            style.size = static_cast<int>(send(SCI_STYLEGETSIZEFRACTIONAL,i,0));
            style.weight = static_cast<int>(send(SCI_STYLEGETWEIGHT,i,0));
            style.italic = send(SCI_STYLEGETITALIC,i,0) != 0;
            style.underline = send(SCI_STYLEGETUNDERLINE,i,0) != 0;
        }
        return value;
    }
    void applyPalette(EditorBridge *editor) const {
        for (size_t i = 0;i < palette.size();++i) {
            const auto &style = palette[i];
            editor->send(SCI_STYLESETFONT,i,reinterpret_cast<intptr_t>(style.font.c_str()));
            editor->send(SCI_STYLESETSIZEFRACTIONAL,i,style.size);
            editor->send(SCI_STYLESETWEIGHT,i,style.weight);
            editor->send(SCI_STYLESETITALIC,i,style.italic);
            editor->send(SCI_STYLESETUNDERLINE,i,style.underline);
            editor->send(SCI_STYLESETFORE,i,style.foreground);
            editor->send(SCI_STYLESETBACK,i,style.background);
        }
    }
};

class TextPrintout final : public wxPrintout {
    std::unique_ptr<wxFrame> storage_;
    EditorBridge *snapshot_ = nullptr;
    wxPageSetupDialogData setup_;
    std::string text_, styles_;
    std::vector<int> pages_;
    wxRect rectangle_;
    bool valid_ = true;
    ResourceLimits limits_;
    PrintLayout layout_;
    PrintLineIndex lineIndex_;
    void load(int begin) {
        size_t end = std::min(text_.size(),static_cast<size_t>(begin)+static_cast<size_t>(ResourceLimits::kib(limits_.printWindowKiB)));
        if (end < text_.size()) {
            while (end > static_cast<size_t>(begin) && (static_cast<unsigned char>(text_[end])&0xc0) == 0x80) --end;
            if (end > static_cast<size_t>(begin) && text_[end-1] == '\r' && text_[end] == '\n') --end;
        }
        if (layout_.formFeedPageBreak()) end = std::min(end,text_.find('\f',begin));
        snapshot_->send(SCI_CLEARALL);
        snapshot_->send(SCI_ADDTEXT,end-begin,reinterpret_cast<intptr_t>(text_.data()+begin));
        std::string error;
        lineIndex_.apply(snapshot_,begin,[this](uint64_t at,size_t count,std::string &bytes,std::string &) {
            bytes = text_.substr(at,count); return true;
        },error);
        if (!styles_.empty()) {
            snapshot_->send(SCI_STARTSTYLING,0,255);
            snapshot_->send(SCI_SETSTYLINGEX,end-begin,reinterpret_cast<intptr_t>(styles_.data()+begin));
        }
    }
    void prepareDc() {
        rectangle_ = layout_.prepare(*this,setup_);
    }
public:
    TextPrintout(wxWindow *,const wxString &title,const std::string &text,const wxString &font,int pointSize,
                 const wxPageSetupDialogData &setup,const PrintSyntax *syntax = nullptr,bool colours = true,
                 const ResourceLimits &limits = {},const PrintSettings &print = {},const PrintContext &context = {})
        : wxPrintout(title),setup_(setup),text_(text),limits_(limits),layout_(print,context),lineIndex_(context) {
        storage_ = std::make_unique<wxFrame>(nullptr,wxID_ANY,"Print snapshot");
        snapshot_ = new EditorBridge(storage_.get(),[](const SCNotification &) {});
        snapshot_->Hide();
        snapshot_->send(SCI_SETCODEPAGE,SC_CP_UTF8,0);
        snapshot_->send(SCI_SETUNDOCOLLECTION,0);
        const auto bytes = font.ToUTF8();
        snapshot_->send(SCI_STYLESETFONT,STYLE_DEFAULT,reinterpret_cast<intptr_t>(bytes.data()));
        snapshot_->send(SCI_STYLESETSIZE,STYLE_DEFAULT,pointSize);
        snapshot_->send(SCI_STYLECLEARALL,0,0);
        if (syntax && syntax->styles.size() == text.size()) {
            syntax->applyPalette(snapshot_);
            styles_ = syntax->styles;
        }
        layout_.configure(snapshot_,colours);
        snapshot_->send(SCI_SETPRINTWRAPMODE,SC_WRAP_WORD,0);
        load(0);
    }
    void OnPreparePrinting() override {
        pages_.clear(); pages_.push_back(0); valid_ = GetDC() != nullptr;
        if (!valid_ || !validateResourceLimits(limits_) || text_.size() > ResourceLimits::mib(limits_.printInputMiB)) {
            valid_ = false; return;
        }
        prepareDc();
        if (rectangle_.width < 20 || rectangle_.height < 20) { valid_ = false; return; }
        const int length = static_cast<int>(text_.size());
        while (pages_.back() < length) {
            const int begin = pages_.back();
            load(begin);
            const int available = snapshot_->GetTextLength();
            const auto ff = layout_.formFeedPageBreak() ? text_.find('\f',begin) : std::string::npos;
            const bool endsAtFF = ff == static_cast<size_t>(begin+available);
            int next = available ? snapshot_->FormatRange(false,0,available,GetDC(),GetDC(),rectangle_,GetLogicalPageRect()) : 0;
            if (endsAtFF && next >= available) next = available+1;
            if (next <= 0 || (!endsAtFF && next >= available && begin+available < length) ||
                pages_.size() > static_cast<size_t>(limits_.printPages)) { valid_ = false; break; }
            pages_.push_back(begin+next);
        }
        if (pages_.size() == 1) pages_.push_back(0); // Empty documents have one printable page.
    }
    bool HasPage(int page) override { return valid_ && page > 0 && static_cast<size_t>(page) < pages_.size(); }
    void GetPageInfo(int *minimum,int *maximum,int *from,int *to) override {
        *minimum = *from = 1; *maximum = *to = valid_ ? std::max(1,static_cast<int>(pages_.size())-1) : 0;
    }
    bool OnPrintPage(int page) override {
        if (!HasPage(page) || !GetDC()) return false;
        prepareDc();
        load(pages_[page-1]);
        auto *dc = GetDC();
        layout_.draw(*dc,page);
        int length = pages_[page]-pages_[page-1];
        if (layout_.formFeedPageBreak() && length && text_[pages_[page]-1] == '\f') --length;
        if (!length) return true;
        return snapshot_->FormatRange(true,0,length,dc,dc,rectangle_,GetLogicalPageRect()) >= length;
    }
    size_t pageCount() const { return valid_ && pages_.size() > 1 ? pages_.size()-1 : 0; }
    const std::vector<int> &pageOffsets() const { return pages_; }
    EditorBridge *snapshot() const { return snapshot_; }
    const wxRect &bodyRect() const { return layout_.body(); }
};
inline wxPageSetupDialogData printSetup(const PrintSettings &settings) {
    wxPrintData print;
    print.SetPaperId(static_cast<wxPaperSize>(settings.paper));
    print.SetOrientation(settings.landscape ? wxLANDSCAPE : wxPORTRAIT);
    wxPageSetupDialogData setup(print);
    setup.SetMarginTopLeft(wxPoint(settings.left,settings.top));
    setup.SetMarginBottomRight(wxPoint(settings.right,settings.bottom));
    return setup;
}

class StreamingTextPrintout final : public wxPrintout {
    wxWindow *parent_;
    std::shared_ptr<const StreamArtifacts::PrintSnapshot> source_;
    std::shared_ptr<const DiskSyntax> syntax_;
    std::unique_ptr<wxFrame> storage_;
    EditorBridge *snapshot_ = nullptr;
    wxPageSetupDialogData setup_;
    std::vector<uint64_t> pages_;
    wxRect rectangle_;
    std::string error_;
    bool interactive_;
    ResourceLimits limits_;
    PrintLayout layout_;
    PrintLineIndex lineIndex_;
    std::string loadedText_;
    bool loadedFormFeed_ = false;
    std::function<bool(uint64_t,size_t)> progress_;
    void prepareDc() {
        rectangle_ = layout_.prepare(*this,setup_);
    }
    bool load(uint64_t begin,size_t budget) {
        std::string text;
        if (!source_->window(begin,budget,text,error_)) return false;
        const auto ff = layout_.formFeedPageBreak() ? text.find('\f') : std::string::npos;
        loadedFormFeed_ = ff != std::string::npos;
        if (loadedFormFeed_) text.resize(ff);
        snapshot_->send(SCI_CLEARALL);
        snapshot_->send(SCI_ADDTEXT,text.size(),reinterpret_cast<intptr_t>(text.data()));
        if (!lineIndex_.apply(snapshot_,begin,[this](uint64_t at,size_t count,std::string &bytes,std::string &error) {
            return source_->read(at,count,bytes,error);
        },error_)) return false;
        if (syntax_) {
            for (size_t n = 0;n < text.size();) {
                std::string styles;
                const auto count = std::min<size_t>(1024*1024,text.size()-n);
                if (!syntax_->styles(begin+n,count,styles,error_)) return false;
                snapshot_->send(SCI_STARTSTYLING,n,0);
                snapshot_->send(SCI_SETSTYLINGEX,styles.size(),reinterpret_cast<intptr_t>(styles.data()));
                n += count;
            }
        }
        loadedText_ = std::move(text); return true;
    }
public:
    static constexpr size_t WindowLimit = 1024*1024, PageLimit = 10000;
    StreamingTextPrintout(wxWindow *parent,const wxString &title,
        std::shared_ptr<const StreamArtifacts::PrintSnapshot> source,const wxPageSetupDialogData &setup,
        bool interactive = true,std::function<bool(uint64_t,size_t)> progress = {},
        std::shared_ptr<const DiskSyntax> syntax = {},const PrintSyntax *palette = nullptr,bool colours = true,
        const ResourceLimits &limits = {},const PrintSettings &print = {},const PrintContext &context = {})
        : wxPrintout(title),parent_(parent),source_(std::move(source)),syntax_(std::move(syntax)),setup_(setup),
          interactive_(interactive),limits_(limits),layout_(print,context),lineIndex_(context),progress_(std::move(progress)) {
        storage_ = std::make_unique<wxFrame>(nullptr,wxID_ANY,"Streaming print snapshot");
        snapshot_ = new EditorBridge(storage_.get(),[](const SCNotification &) {});
        snapshot_->Hide();
        snapshot_->send(SCI_SETCODEPAGE,SC_CP_UTF8);
        snapshot_->send(SCI_SETUNDOCOLLECTION,0);
        snapshot_->send(SCI_STYLESETFONT,STYLE_DEFAULT,reinterpret_cast<intptr_t>("Courier"));
        snapshot_->send(SCI_STYLESETSIZE,STYLE_DEFAULT,12);
        snapshot_->send(SCI_STYLECLEARALL);
        if (palette) palette->applyPalette(snapshot_);
        layout_.configure(snapshot_,colours);
        snapshot_->send(SCI_SETPRINTWRAPMODE,SC_WRAP_WORD);
    }
    void OnPreparePrinting() override {
        pages_.assign(1,0); error_.clear();
        if (!source_ || !GetDC()) { error_ = "没有打印快照或打印设备。"; return; }
        if (!validateResourceLimits(limits_)) { error_ = "打印资源限额无效。"; return; }
        if (syntax_ && syntax_->source() != source_) { error_ = "语法样式与打印快照版本不一致。"; return; }
        prepareDc();
        if (rectangle_.width < 20 || rectangle_.height < 20) { error_ = "页面边距没有留下足够的打印区域。"; return; }
        std::unique_ptr<wxProgressDialog> dialog;
        if (interactive_) dialog = std::make_unique<wxProgressDialog>("全文打印分页","正在计算打印页…",1000,parent_,
            wxPD_CAN_ABORT|wxPD_APP_MODAL|wxPD_AUTO_HIDE|wxPD_ELAPSED_TIME);
        while (pages_.back() < source_->size()) {
            const auto begin = pages_.back();
            if ((progress_ && !progress_(begin,pages_.size()-1)) ||
                (dialog && !dialog->Update(static_cast<int>(1000.0*begin/source_->size()),
                    wxString::Format("已计算 %zu 页，可取消",pages_.size()-1)))) {
                error_ = "已取消全文打印分页。"; break;
            }
            if (pages_.size() > static_cast<size_t>(limits_.printPages)) { error_ = "全文打印超过页数资源限额。"; break; }
            int next = 0;
            const auto window = static_cast<size_t>(ResourceLimits::kib(limits_.printWindowKiB));
            for (size_t budget = DiskDocument::PageBytes;;budget = std::min(window,budget*2)) {
                if (!load(begin,budget)) break;
                const auto length = snapshot_->GetTextLength();
                next = length ? snapshot_->FormatRange(false,0,length,GetDC(),GetDC(),rectangle_,GetLogicalPageRect()) : 0;
                if (loadedFormFeed_ && next >= length) next = length+1;
                if (next > 0 && (loadedFormFeed_ || next < length || begin+length == source_->size())) break;
                if (budget == window) { error_ = "单张打印页超过排版窗口资源限额。"; break; }
            }
            if (!error_.empty()) break;
            if (next <= 0) { error_ = "打印分页没有前进，请检查纸张和边距。"; break; }
            // Scintilla may stop after CR; keep a CRLF pair together.
            std::string ending;
            if (begin+next < source_->size() && next > 0 &&
                source_->window(begin+next-1,4,ending,error_) && ending.size() >= 2 &&
                ending[0] == '\r' && ending[1] == '\n') ++next;
            if (!error_.empty()) break;
            pages_.push_back(begin+static_cast<uint64_t>(next));
        }
        if (error_.empty() && pages_.size() == 1) pages_.push_back(0);
        dialog.reset();
        if (interactive_ && !error_.empty())
            showInterfaceMessage(parent_,wxString::FromUTF8(error_),"全文打印");
    }
    bool HasPage(int page) override { return error_.empty() && page > 0 && static_cast<size_t>(page) < pages_.size(); }
    void GetPageInfo(int *minimum,int *maximum,int *from,int *to) override {
        *minimum = *from = 1; *maximum = *to = static_cast<int>(pageCount());
    }
    bool OnPrintPage(int page) override {
        if (!HasPage(page) || !GetDC()) return false;
        prepareDc();
        const auto begin = pages_[page-1],end = pages_[page];
        if (!load(begin,static_cast<size_t>(ResourceLimits::kib(limits_.printWindowKiB))) ||
            end-begin > static_cast<uint64_t>(snapshot_->GetTextLength())+(loadedFormFeed_ ? 1 : 0)) {
            if (error_.empty()) error_ = "打印页超出快照窗口。";
            return false;
        }
        auto *dc = GetDC();
        layout_.draw(*dc,page);
        int length = static_cast<int>(end-begin);
        if (loadedFormFeed_ && static_cast<size_t>(length) == loadedText_.size()+1) --length;
        const auto drawn = length ? snapshot_->FormatRange(true,0,length,dc,dc,rectangle_,GetLogicalPageRect()) : 0;
        if (drawn < length) { error_ = "打印设备的页面尺寸发生变化，请重新分页。"; return false; }
        return true;
    }
    size_t pageCount() const { return error_.empty() && pages_.size() > 1 ? pages_.size()-1 : 0; }
    const std::vector<uint64_t> &pageOffsets() const { return pages_; }
    const std::string &error() const { return error_; }
    EditorBridge *snapshot() const { return snapshot_; }
    const wxRect &bodyRect() const { return layout_.body(); }
};
