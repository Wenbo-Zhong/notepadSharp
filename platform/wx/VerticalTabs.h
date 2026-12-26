#pragma once
#include "Settings.h"
#include "TabColours.h"
#include "TabColourState.h"
#include "AppleDesign.h"
#include <wx/scrolwin.h>
#include <wx/dcbuffer.h>
#include <wx/aui/auibook.h>
#include <wx/aui/tabart.h>
#include <wx/dc.h>
#include <wx/settings.h>
#include <algorithm>
#include <functional>

inline wxColour tabWxColour(int rgb) { return wxColour((rgb>>16)&255,(rgb>>8)&255,rgb&255); }

inline wxString compactTabCaption(const wxString &title,int length) {
    if (length <= 0 || title.length() <= static_cast<size_t>(length)) return title;
    // Buffer::setFileName passes only the filename to PathCompactPathExW:
    // the count includes the three trailing dots, not a retained suffix.
    return length <= 3 ? wxString('.',length) : title.Left(length-3)+"...";
}

// Use the same native horizontal tab geometry for drawing and hit testing.
class PreferenceTabArt final : public wxAuiFlatTabArt {
    EditorSettings settings_;
    std::function<bool(wxWindow *)> pinned_;
    std::function<TabColourState(wxWindow *)> colour_;
    wxColour GetButtonColour(wxAuiButtonId,wxAuiPaneButtonState state) const override {
        const auto palette = ApplePalette::current(&settings_);
        return state == wxAUI_BUTTON_STATE_DISABLED ? palette.secondary : palette.text;
    }
    void buttons(wxAuiNotebookPage &page) const {
        const bool visible = page.active || page.hover || settings_.tabInactiveButtons;
        for (auto &button : page.buttons) {
            bool hidden = false;
            if (button.id == wxAUI_BUTTON_CLOSE) hidden = !settings_.tabCloseButton || !visible;
            if (button.id == wxAUI_BUTTON_PIN) {
                const bool pinned = page.kind == wxAuiTabKind::Pinned;
                hidden = !settings_.tabPinButton || (!visible && !pinned) || (settings_.tabOnlyPinnedButton && !pinned);
                if (pinned) button.curState |= wxAUI_BUTTON_STATE_CHECKED;
                else button.curState &= ~wxAUI_BUTTON_STATE_CHECKED;
            }
            if (hidden) { button.curState |= wxAUI_BUTTON_STATE_HIDDEN; button.rect = {}; }
            else button.curState &= ~wxAUI_BUTTON_STATE_HIDDEN;
        }
        if (settings_.tabPinButton && visible && (!settings_.tabOnlyPinnedButton || page.kind == wxAuiTabKind::Pinned) &&
            std::none_of(page.buttons.begin(),page.buttons.end(),[](const auto &b) {
                return b.id == wxAUI_BUTTON_PIN;
            })) {
            page.buttons.emplace_back(wxAUI_BUTTON_PIN,wxRIGHT);
            if (page.kind == wxAuiTabKind::Pinned) page.buttons.back().curState |= wxAUI_BUTTON_STATE_CHECKED;
        }
    }
public:
    explicit PreferenceTabArt(const EditorSettings &settings,std::function<bool(wxWindow *)> pinned = {},
        std::function<TabColourState(wxWindow *)> colour = {})
        : settings_(settings),pinned_(std::move(pinned)),colour_(std::move(colour)) {
        auto font = wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
        font.SetPointSize(settings.tabReduced ? std::max(11,font.GetPointSize()-1) : std::max(13,font.GetPointSize()));
        SetNormalFont(font); SetSelectedFont(font.Bold()); SetMeasuringFont(font.Bold());
        UpdateColoursFromSystem();
    }
    void UpdateColoursFromSystem() override {
        // FlatTabArt uses these as button foreground colours, not surfaces.
        const auto palette = ApplePalette::current(&settings_);
        SetColour(palette.secondary); SetActiveColour(palette.text);
    }
    void DrawBorder(wxDC &dc,wxWindow *,const wxRect &rect) override {
        dc.SetPen(wxPen(ApplePalette::current(&settings_).separator));
        dc.SetBrush(*wxTRANSPARENT_BRUSH); dc.DrawRectangle(rect);
    }
    void DrawBackground(wxDC &dc,wxWindow *,const wxRect &rect) override {
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.SetBrush(wxBrush(ApplePalette::current(&settings_).surface));
        dc.DrawRectangle(rect);
    }
    wxAuiTabArt *Clone() override {
        auto *art = new PreferenceTabArt(settings_,pinned_,colour_); art->SetFlags(m_flags); return art;
    }
    int DrawPageTab(wxDC &dc,wxWindow *window,wxAuiNotebookPage &page,const wxRect &rect) override {
        const auto original = page.kind;
        if (pinned_) page.kind = pinned_(page.window) ? wxAuiTabKind::Pinned : wxAuiTabKind::Normal;
        buttons(page);
        const auto state = colour_ ? colour_(page.window) : TabColourState{};
        // Preserve wx's geometry (including close/pin hit boxes), but apply the
        // original background and active indicator colours to the complete tab.
        int result = 0;
        const auto size = GetPageTabSize(dc,window,page,&result);
        page.rect = wxRect(rect.GetPosition(),size);
        wxDCClipper clip(dc,rect);
        const auto palette = ApplePalette::current(&settings_);
        const bool dark = palette.dark;
        const int normal = TabColours::widget(settings_,"Inactive tabs",true,dark ? 0x1e1e20 : 0xf5f5f7);
        const int active = dark ? 0x303034 : 0xffffff;
        int background = page.active ? active : state.value >= 0 ?
            TabColours::resolve(state.value,settings_,false,page.hover) : normal;
        dc.SetPen(*wxTRANSPARENT_PEN); dc.SetBrush(wxBrush(tabWxColour(background)));
        auto shape = page.rect; shape.Deflate(window->FromDIP(2));
        dc.DrawRoundedRectangle(shape,window->FromDIP(6));
        if (page.active) {
            const int indicator = state.value >= 0 ? TabColours::resolve(state.value,settings_,state.focused) :
                TabColours::widget(settings_,state.focused ? "Active tab focused indicator" :
                    "Active tab unfocused indicator",false,state.focused ?
                    (palette.accent.Red()<<16)|(palette.accent.Green()<<8)|palette.accent.Blue() :
                    dark ? 0x727278 : 0x8e8e93);
            dc.SetBrush(wxBrush(tabWxColour(indicator)));
            const int height = window->FromDIP(2);
            dc.DrawRoundedRectangle(rect.x+window->FromDIP(8),
                (m_flags&wxAUI_NB_BOTTOM) ? rect.y+window->FromDIP(2) : rect.y+size.y-height-window->FromDIP(2),
                std::max(0,size.x-window->FromDIP(16)),height,1);
        }
        int left = rect.x+window->FromDIP(8),right = rect.x+size.x-window->FromDIP(8);
        if (page.bitmap.IsOk()) {
            const auto bitmap = page.bitmap.GetBitmapFor(window); const auto icon = bitmap.GetLogicalSize();
            dc.DrawBitmap(bitmap,left,rect.y+(size.y-icon.y-1)/2,true); left += icon.x+window->FromDIP(3);
        }
        int buttonWidth = 0;
        for (const auto &button : page.buttons)
            if (const auto *bitmap = GetButtonBitmapBundle(button)) buttonWidth += bitmap->GetBitmapFor(window).GetLogicalWidth();
        int x = right-buttonWidth;
        for (auto &button : page.buttons) if (const auto *bundle = GetButtonBitmapBundle(button)) {
            const auto bitmap = bundle->GetBitmapFor(window); const auto icon = bitmap.GetLogicalSize();
            button.rect = wxRect(x,rect.y+(size.y-icon.y-1)/2,icon.x,icon.y);
            auto point = button.rect.GetPosition();
            if (button.curState&wxAUI_BUTTON_STATE_PRESSED) point += wxPoint(1,1);
            dc.DrawBitmap(bitmap,point,true); x += icon.x;
        }
        if (buttonWidth) right -= buttonWidth+window->FromDIP(3);
        dc.SetFont(page.active ? m_selectedFont : m_normalFont);
        dc.SetTextForeground(tabWxColour(TabColours::widget(settings_,page.active ? "Active tab text" : "Inactive tabs",
            false,dark ? page.active ? 0xf5f5f7 : 0xaeaeb2 : page.active ? 0x1d1d1f : 0x515154)));
        const auto text = wxControl::Ellipsize(page.caption,dc,wxELLIPSIZE_END,std::max(0,right-left));
        dc.DrawText(text,left,rect.y+(size.y-dc.GetTextExtent(text).y-1)/2);
        page.kind = original; return result;
    }
    wxSize GetPageTabSize(wxReadOnlyDC &dc,wxWindow *window,const wxAuiNotebookPage &page,int *extent = nullptr) override {
        auto copy = page;
        if (pinned_) copy.kind = pinned_(copy.window) ? wxAuiTabKind::Pinned : wxAuiTabKind::Normal;
        buttons(copy);
        auto size = wxAuiFlatTabArt::GetPageTabSize(dc,window,copy,extent);
        size.x += window->FromDIP(8);
        if (extent) *extent = size.x;
        size.y = std::max(size.y,window->FromDIP(settings_.tabReduced ? 28 : 34));
        return size;
    }
};

struct VerticalTabRow {
    int id = 0;
    wxString title,label;
    bool pinned = false;
    int colour = -1;
};
class VerticalTabs final : public wxScrolledWindow {
    std::vector<VerticalTabRow> rows_;
    std::vector<wxRect> rectangles_;
    EditorSettings settings_;
    int active_ = 0,pressed_ = 0,hovered_ = 0,columns_ = 1,pressedButton_ = 0;
    bool layingOut_ = false,focused_ = true;
    wxPoint pressedPoint_;
    std::function<void(int)> select_,close_,pin_,context_;
    std::function<void(int,int)> move_;
    std::function<wxString(int,const wxString &)> tooltip_;
    std::function<void(int)> preview_;
    void clearHover() {
        if (hovered_ && preview_) preview_(0);
        hovered_ = 0; UnsetToolTip(); Refresh();
    }
    bool visibleButton(const VerticalTabRow &row) const {
        return row.id == active_ || row.id == hovered_ || settings_.tabInactiveButtons;
    }
    bool pinButton(const VerticalTabRow &row) const {
        return settings_.tabPinButton && (row.pinned || visibleButton(row)) && (!settings_.tabOnlyPinnedButton || row.pinned);
    }
    bool closeButton(const VerticalTabRow &row) const {
        return settings_.tabCloseButton && visibleButton(row);
    }
    int buttonSlots(const VerticalTabRow &row) const {
        return int(settings_.tabCloseButton)+
            int(settings_.tabPinButton && (!settings_.tabOnlyPinnedButton || row.pinned));
    }
    wxRect buttonRect(size_t row,bool pin) const {
        const auto &rect = rectangles_[row]; const int size = FromDIP(20);
        return wxRect(rect.x+(rect.width-size)/2,
            rect.y+FromDIP(3)+(pin && settings_.tabCloseButton ? size : 0),size,size);
    }
    int hitTest(wxPoint point) const {
        point = CalcUnscrolledPosition(point);
        for (size_t i = 0;i < rectangles_.size();++i) if (rectangles_[i].Contains(point)) return int(i);
        return wxNOT_FOUND;
    }
    void layoutTabs() {
        if (layingOut_) return;
        layingOut_ = true;
        wxClientDC dc(this); dc.SetFont(GetFont());
        const int thickness = std::max(FromDIP(settings_.tabReduced ? 26 : 34),dc.GetCharHeight()+FromDIP(12));
        const int height = std::max(FromDIP(60),GetClientSize().y);
        int column = 0,y = 0,totalHeight = 0;
        rectangles_.clear();
        for (const auto &row : rows_) {
            const int length = std::min(height,std::max(FromDIP(56),
                dc.GetTextExtent(row.label).x+FromDIP(14+buttonSlots(row)*20)));
            if (settings_.tabMultiLine && y && y+length > height) { ++column; y = 0; }
            rectangles_.emplace_back(column*thickness,y,thickness,length);
            y += length; totalHeight = std::max(totalHeight,y);
        }
        columns_ = column+1;
        const int width = columns_*thickness+(totalHeight > height ?
            wxSystemSettings::GetMetric(wxSYS_VSCROLL_X,this) : 0);
        SetVirtualSize(columns_*thickness,totalHeight);
        if (GetMinSize().x != width) {
            SetMinSize(wxSize(width,-1));
            if (GetParent()->GetSizer()) GetParent()->Layout();
        }
        layingOut_ = false; Refresh();
    }
    void paint(wxPaintEvent &) {
        wxAutoBufferedPaintDC dc(this); PrepareDC(dc);
        const auto palette = ApplePalette::current(&settings_);
        dc.SetBackground(wxBrush(palette.surface)); dc.Clear();
        dc.SetFont(GetFont());
        for (size_t n = 0;n < rows_.size();++n) {
            const auto &row = rows_[n]; const auto &rect = rectangles_[n];
            const bool active = row.id == active_;
            dc.SetPen(*wxTRANSPARENT_PEN);
            const bool dark = palette.dark;
            const int background = !active && row.colour >= 0 ?
                TabColours::resolve(row.colour,settings_,false,row.id == hovered_) :
                active ? dark ? 0x303034 : 0xffffff :
                TabColours::widget(settings_,"Inactive tabs",true,dark ? 0x1e1e20 : 0xf5f5f7);
            dc.SetBrush(wxBrush(tabWxColour(background)));
            auto shape = rect; shape.Deflate(FromDIP(2));
            dc.DrawRoundedRectangle(shape,FromDIP(6));
            dc.SetFont(active ? GetFont().Bold() : GetFont());
            dc.SetTextForeground(tabWxColour(TabColours::widget(settings_,active ? "Active tab text" : "Inactive tabs",
                false,dark ? 0xf5f5f7 : active ? 0x1d1d1f : 0x515154)));
            if (active) {
                const int indicator = row.colour >= 0 ? TabColours::resolve(row.colour,settings_,focused_) :
                    TabColours::widget(settings_,focused_ ? "Active tab focused indicator" :
                        "Active tab unfocused indicator",false,focused_ ?
                        (palette.accent.Red()<<16)|(palette.accent.Green()<<8)|palette.accent.Blue() :
                        dark ? 0x727278 : 0x8e8e93);
                dc.SetPen(*wxTRANSPARENT_PEN);
                dc.SetBrush(wxBrush(tabWxColour(indicator)));
                dc.DrawRoundedRectangle(rect.x+FromDIP(2),rect.y+FromDIP(8),FromDIP(2),
                    std::max(0,rect.height-FromDIP(16)),1);
            }
            const int available = std::max(0,rect.height-FromDIP(14+buttonSlots(row)*20));
            wxString label = row.label;
            if (dc.GetTextExtent(label).x > available) {
                while (!label.empty() && dc.GetTextExtent(label+"…").x > available) label.RemoveLast();
                label += "…";
            }
            dc.SetClippingRegion(rect);
            dc.DrawRotatedText(label,rect.x+(rect.width-dc.GetCharHeight())/2,rect.GetBottom()-FromDIP(6),90);
            for (bool pin : {true,false}) if (pin ? pinButton(row) : closeButton(row)) {
                const auto area = buttonRect(n,pin);
                const wxString text = pin ? row.pinned ? "●" : "○" : "×";
                dc.DrawText(text,area.x+(area.width-dc.GetTextExtent(text).x)/2,area.y+(area.height-dc.GetCharHeight())/2);
            }
            dc.DestroyClippingRegion();
        }
    }
public:
    VerticalTabs(wxWindow *parent,std::function<void(int)> select,std::function<void(int)> close,
        std::function<void(int)> pin,std::function<void(int)> context,std::function<void(int,int)> move,
        std::function<wxString(int,const wxString &)> tooltip = {},std::function<void(int)> preview = {})
        : wxScrolledWindow(parent,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxBORDER_NONE|wxVSCROLL),
          select_(std::move(select)),close_(std::move(close)),pin_(std::move(pin)),context_(std::move(context)),
          move_(std::move(move)),tooltip_(std::move(tooltip)),preview_(std::move(preview)) {
        SetName("vertical_document_tabs"); SetMinSize(FromDIP(wxSize(34,60)));
        SetBackgroundStyle(wxBG_STYLE_PAINT); SetScrollRate(0,1);
        Bind(wxEVT_PAINT,&VerticalTabs::paint,this);
        Bind(wxEVT_SIZE,[this](wxSizeEvent &e) { layoutTabs(); e.Skip(); });
        Bind(wxEVT_LEFT_DOWN,[this](wxMouseEvent &e) {
            if (preview_) preview_(0);
            const auto n = hitTest(e.GetPosition()); if (n == wxNOT_FOUND) return;
            const int id = rows_[n].id;
            const auto point = CalcUnscrolledPosition(e.GetPosition());
            pressedButton_ = pinButton(rows_[n]) && buttonRect(n,true).Contains(point) ? 1 :
                closeButton(rows_[n]) && buttonRect(n,false).Contains(point) ? 2 : 0;
            if (!pressedButton_) { select_(id); SetFocus(); }
            pressed_ = id; pressedPoint_ = e.GetPosition(); CaptureMouse();
        });
        Bind(wxEVT_LEFT_UP,[this](wxMouseEvent &e) {
            const int id = pressed_,button = pressedButton_; pressed_ = pressedButton_ = 0;
            if (HasCapture()) ReleaseMouse();
            const auto n = hitTest(e.GetPosition());
            if (button) {
                if (n != wxNOT_FOUND && rows_[n].id == id &&
                    buttonRect(n,button == 1).Contains(CalcUnscrolledPosition(e.GetPosition())))
                    (button == 1 ? pin_ : close_)(id);
                return;
            }
            if (id && settings_.tabDrag && n != wxNOT_FOUND &&
                (std::abs(e.GetPosition().y-pressedPoint_.y) > FromDIP(4) ||
                 std::abs(e.GetPosition().x-pressedPoint_.x) > FromDIP(4))) move_(id,rows_[n].id);
        });
        Bind(wxEVT_MOUSE_CAPTURE_LOST,[this](wxMouseCaptureLostEvent &) { pressed_ = pressedButton_ = 0; clearHover(); });
        Bind(wxEVT_MOTION,[this](wxMouseEvent &e) {
            const auto n = hitTest(e.GetPosition()); const int hover = n == wxNOT_FOUND ? 0 : rows_[n].id;
            if (hover != hovered_) { hovered_ = hover; UnsetToolTip(); Refresh(); }
            if (preview_ && settings_.docPeekOnMap) {
                const bool body = hover && !pressed_ && e.Moving() &&
                    !actionRect(n,true).Contains(e.GetPosition()) && !actionRect(n,false).Contains(e.GetPosition());
                preview_(body ? hover : 0);
            }
            if (n != wxNOT_FOUND && e.Moving() && !GetToolTip()) {
                const auto &row = rows_[n];
                SetToolTip(tooltip_ ? tooltip_(row.id,row.title) : row.title);
            }
            if (pressed_ && !pressedButton_ && settings_.tabDrag) {
                if (e.GetPosition().y < 0) Scroll(0,std::max(0,GetViewStart().y-FromDIP(20)));
                else if (e.GetPosition().y > GetClientSize().y) Scroll(0,GetViewStart().y+FromDIP(20));
            }
        });
        Bind(wxEVT_LEAVE_WINDOW,[this](wxMouseEvent &) { clearHover(); });
        Bind(wxEVT_RIGHT_DOWN,[this](wxMouseEvent &e) {
            if (preview_) preview_(0);
            const auto n = hitTest(e.GetPosition());
            if (n != wxNOT_FOUND) context_(rows_[n].id);
        });
        Bind(wxEVT_MIDDLE_UP,[this](wxMouseEvent &e) {
            if (preview_) preview_(0);
            const auto n = hitTest(e.GetPosition());
            if (n != wxNOT_FOUND) close_(rows_[n].id);
        });
        Bind(wxEVT_LEFT_DCLICK,[this](wxMouseEvent &e) {
            const auto n = hitTest(e.GetPosition());
            if (settings_.tabDoubleClickClose && n != wxNOT_FOUND) close_(rows_[n].id);
        });
        Bind(wxEVT_KEY_DOWN,[this](wxKeyEvent &e) {
            if (e.GetKeyCode() == WXK_DELETE) { if (active_) close_(active_); return; }
            const auto it = std::find_if(rows_.begin(),rows_.end(),[this](const auto &r) { return r.id == active_; });
            if (it == rows_.end()) { e.Skip(); return; }
            int index = int(it-rows_.begin());
            if (e.GetKeyCode() == WXK_UP) --index; else if (e.GetKeyCode() == WXK_DOWN) ++index;
            else if (e.GetKeyCode() == WXK_HOME) index = 0; else if (e.GetKeyCode() == WXK_END) index = int(rows_.size())-1;
            else { e.Skip(); return; }
            select_(rows_[std::clamp(index,0,int(rows_.size())-1)].id);
        });
    }
    void update(std::vector<VerticalTabRow> rows,int active,const EditorSettings &settings,bool focused = true) {
        if (hovered_ && (active != active_ || settings.docPeekOnTab != settings_.docPeekOnTab ||
            settings.docPeekOnMap != settings_.docPeekOnMap || !settings.tabVertical ||
            std::none_of(rows.begin(),rows.end(),[this](const auto &row) { return row.id == hovered_; }))) clearHover();
        rows_ = std::move(rows); active_ = active; settings_ = settings; focused_ = focused;
        auto font = wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
        font.SetPointSize(settings.tabReduced ? std::max(11,font.GetPointSize()-1) : std::max(13,font.GetPointSize()));
        SetFont(font); layoutTabs();
        for (size_t i = 0;i < rows_.size();++i) if (rows_[i].id == active_) {
            const auto rect = rowRect(i);
            if (rect.y < 0 || rect.GetBottom() >= GetClientSize().y) ScrollToRow(i);
            break;
        }
    }
    void ScrollToRow(size_t row) { if (row < rectangles_.size()) Scroll(0,rectangles_[row].y); }
    wxRect rowRect(size_t row) const {
        if (row >= rectangles_.size()) return {};
        return wxRect(CalcScrolledPosition(rectangles_[row].GetPosition()),rectangles_[row].GetSize());
    }
    wxRect actionRect(size_t row,bool pin) const {
        if (row >= rectangles_.size() || !(pin ? pinButton(rows_[row]) : closeButton(rows_[row]))) return {};
        const auto rect = buttonRect(row,pin);
        return wxRect(CalcScrolledPosition(rect.GetPosition()),rect.GetSize());
    }
    int columnCount() const { return columns_; }
    const std::vector<VerticalTabRow> &rows() const { return rows_; }
};
