#include "NativeEditor.h"
#include <wx/graphics.h>
#include <wx/osx/core/private.h>
#include <wx/osx/cocoa/private.h>
#include <wx/file.h>
#include <stdexcept>
#include <cstring>
#include <cmath>
#include "ScintillaView.h"

@interface NSSharpContent : SCIContentView
@property(nonatomic, assign) NativeEditor *bridge;
- (void)defaultKeyDown:(NSEvent *)event;
@end
@implementation NSSharpContent
- (void)defaultKeyDown:(NSEvent *)event { [super keyDown:event]; }
- (void)keyDown:(NSEvent *)event { if (!_bridge || !_bridge->nativeKey((__bridge void *)event,true)) [super keyDown:event]; }
- (void)keyUp:(NSEvent *)event { if (!_bridge || !_bridge->nativeKey((__bridge void *)event,false)) [super keyUp:event]; }
- (void)flagsChanged:(NSEvent *)event {
    NSEventModifierFlags flag = 0;
    switch (event.keyCode) {
    case 54: case 55: flag = NSEventModifierFlagCommand; break;
    case 56: case 60: flag = NSEventModifierFlagShift; break;
    case 58: case 61: flag = NSEventModifierFlagOption; break;
    case 59: case 62: flag = NSEventModifierFlagControl; break;
    }
    if (!_bridge || !_bridge->nativeKey((__bridge void *)event,(event.modifierFlags&flag) != 0))
        [super flagsChanged:event];
}
- (void)insertText:(id)input replacementRange:(NSRange)range {
    if (!_bridge || [self hasMarkedText] || range.location != NSNotFound) {
        [super insertText:input replacementRange:range]; return;
    }
    NSString *text = [input isKindOfClass:[NSAttributedString class]] ? [input string] : input;
    for (NSUInteger at = 0;at < text.length;) {
        uint32_t cp = [text characterAtIndex:at]; NSUInteger count = 1;
        if (CFStringIsSurrogateHighCharacter(cp) && at+1 < text.length &&
            CFStringIsSurrogateLowCharacter([text characterAtIndex:at+1])) {
            cp = CFStringGetLongCharacterForSurrogatePair(cp,[text characterAtIndex:at+1]); count = 2;
        }
        if (!_bridge->nativeCharacter(cp))
            [super insertText:[text substringWithRange:NSMakeRange(at,count)] replacementRange:NSMakeRange(NSNotFound,0)];
        at += count;
    }
}
- (void)scrollWheel:(NSEvent *)event {
    if (!_bridge || !_bridge->nativeWheel((__bridge void *)event)) [super scrollWheel:event];
}
- (void)mouseDown:(NSEvent *)event {
    if (!_bridge || !_bridge->nativeMouse((__bridge void *)event)) [super mouseDown:event];
}
- (void)mouseUp:(NSEvent *)event {
    if (!_bridge || !_bridge->nativeMouse((__bridge void *)event)) [super mouseUp:event];
}
- (void)mouseDragged:(NSEvent *)event {
    if (!_bridge || !_bridge->nativeMouse((__bridge void *)event)) [super mouseDragged:event];
}
- (void)otherMouseDown:(NSEvent *)event {
    if (!_bridge || !_bridge->nativeMouse((__bridge void *)event)) [super otherMouseDown:event];
}
- (void)otherMouseUp:(NSEvent *)event {
    if (!_bridge || !_bridge->nativeMouse((__bridge void *)event)) [super otherMouseUp:event];
}
- (void)otherMouseDragged:(NSEvent *)event {
    if (!_bridge || !_bridge->nativeMouse((__bridge void *)event)) [super otherMouseDragged:event];
}
- (void)rightMouseDown:(NSEvent *)event {
    if (_bridge) {
        wxContextMenuEvent e(wxEVT_CONTEXT_MENU,_bridge->GetId());
        e.SetEventObject(_bridge); e.SetPosition(wxGetMousePosition());
        if (_bridge->GetEventHandler()->ProcessEvent(e) && !e.GetSkipped()) return;
    }
    [super rightMouseDown:event];
}
- (BOOL)becomeFirstResponder { const auto ok = [super becomeFirstResponder]; if (ok && _bridge) _bridge->nativeFocus(true); return ok; }
- (BOOL)resignFirstResponder { const auto ok = [super resignFirstResponder]; if (ok && _bridge) _bridge->nativeFocus(false); return ok; }
@end
@interface NSSharpView : ScintillaView <ScintillaNotificationProtocol>
@property(nonatomic, assign) NativeEditor *bridge;
@end
@implementation NSSharpView
+ (Class)contentViewClass { return [NSSharpContent class]; }
- (void)notification:(SCNotification *)n {
    if (_bridge) _bridge->notification(*n);
}
@end

NativeEditor::NativeEditor(wxWindow *parent,wxWindowID id) {
    DontCreatePeer();
    if (!wxControl::Create(parent,id,wxDefaultPosition,wxDefaultSize,wxBORDER_NONE|wxWANTS_CHARS))
        throw std::runtime_error("无法创建原生编辑器。");
    NSSharpView *view = [[NSSharpView alloc] initWithFrame:NSMakeRect(0,0,200,200)];
    // wx's peer consumes the caller's +1 reference (CFRetain then release).
    // Transfer a retained reference across the ARC/manual ownership boundary.
    native_ = const_cast<void *>(CFBridgingRetain(view)); view.bridge = this;
    static_cast<NSSharpContent *>([view content]).bridge = this;
    SetPeer(new wxWidgetCocoaImpl(this,view,wxWidgetImpl::Widget_UserKeyEvents|wxWidgetImpl::Widget_UserMouseEvents));
    wxWidgetImpl::Associate([view content],GetPeer());
    MacPostControlCreate(wxDefaultPosition,wxDefaultSize);
    SendMsg(SCI_SETCODEPAGE,SC_CP_UTF8);
    Bind(wxEVT_KEY_DOWN,&NativeEditor::defaultKey,this);
    Bind(wxEVT_CHAR,&NativeEditor::defaultCharacter,this);
}
NativeEditor::~NativeEditor() {
    NSSharpView *view = (__bridge NSSharpView *)native_;
    view.bridge = nullptr; static_cast<NSSharpContent *>([view content]).bridge = nullptr;
}
wxIntPtr NativeEditor::SendMsg(int message,wxUIntPtr w,wxIntPtr l) const {
    NSSharpView *view = (__bridge NSSharpView *)native_;
    const auto result = [view message:message wParam:w lParam:l];
    if (message == SCI_SETBIDIRECTIONAL) {
        const auto direction = w == SC_BIDIRECTIONAL_R2L ? NSUserInterfaceLayoutDirectionRightToLeft :
            NSUserInterfaceLayoutDirectionLeftToRight;
        view.userInterfaceLayoutDirection = direction;
        [view content].userInterfaceLayoutDirection = direction;
        applyDirectionKeys(w == SC_BIDIRECTIONAL_R2L);
    }
    return result;
}
void NativeEditor::nativeFocus(bool focus) {
    wxFocusEvent event(focus ? wxEVT_SET_FOCUS : wxEVT_KILL_FOCUS,GetId());
    event.SetEventObject(this); GetEventHandler()->ProcessEvent(event);
}
bool NativeEditor::nativeKey(void *raw,bool down) {
    NSEvent *native = (__bridge NSEvent *)raw;
    wxKeyEvent event(down ? wxEVT_KEY_DOWN : wxEVT_KEY_UP);
    static_cast<wxWidgetCocoaImpl *>(GetPeer())->SetupKeyEvent(event,native);
    event.SetId(GetId()); event.SetEventObject(this);
    nativeKeyActive_ = true;
    const bool handled = GetEventHandler()->ProcessEvent(event) && !event.GetSkipped();
    nativeKeyActive_ = false; return handled;
}
void NativeEditor::defaultKey(wxKeyEvent &event) {
    if (nativeKeyActive_) { event.Skip(); return; }
    unichar ch = event.GetUnicodeKey(); unsigned short keyCode = 0;
    switch (event.GetKeyCode()) {
    case WXK_LEFT: ch = NSLeftArrowFunctionKey; keyCode = 123; break;
    case WXK_RIGHT: ch = NSRightArrowFunctionKey; keyCode = 124; break;
    case WXK_UP: ch = NSUpArrowFunctionKey; keyCode = 126; break;
    case WXK_DOWN: ch = NSDownArrowFunctionKey; keyCode = 125; break;
    case WXK_HOME: ch = NSHomeFunctionKey; keyCode = 115; break;
    case WXK_END: ch = NSEndFunctionKey; keyCode = 119; break;
    case WXK_PAGEUP: ch = NSPageUpFunctionKey; keyCode = 116; break;
    case WXK_PAGEDOWN: ch = NSPageDownFunctionKey; keyCode = 121; break;
    case WXK_DELETE: ch = NSDeleteFunctionKey; keyCode = 117; break;
    case WXK_INSERT: ch = NSInsertFunctionKey; keyCode = 114; break;
    case WXK_BACK: ch = 127; keyCode = 51; break;
    case WXK_RETURN: ch = '\r'; keyCode = 36; break;
    case WXK_TAB: ch = '\t'; keyCode = 48; break;
    case WXK_ESCAPE: ch = 27; keyCode = 53; break;
    default: if (!ch) ch = event.GetKeyCode(); break;
    }
    if (!ch) { event.Skip(); return; }
    NSEventModifierFlags flags = 0;
    if (event.RawControlDown()) flags |= NSEventModifierFlagControl;
    if (event.ControlDown()) flags |= NSEventModifierFlagCommand;
    if (event.AltDown()) flags |= NSEventModifierFlagOption;
    if (event.ShiftDown()) flags |= NSEventModifierFlagShift;
    NSString *text = [NSString stringWithCharacters:&ch length:1];
    NSSharpView *view = (__bridge NSSharpView *)native_;
    NSEvent *key = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:flags
        timestamp:0 windowNumber:view.window.windowNumber context:nil characters:text charactersIgnoringModifiers:text
        isARepeat:NO keyCode:keyCode];
    [static_cast<NSSharpContent *>([view content]) defaultKeyDown:key];
}
bool NativeEditor::nativeMouse(void *raw) {
    NSEvent *native = (__bridge NSEvent *)raw;
    const bool middle = native.buttonNumber == 2;
    wxEventType type = wxEVT_LEFT_DOWN;
    if (middle) {
        if (native.type == NSEventTypeOtherMouseUp) type = wxEVT_MIDDLE_UP;
        else if (native.type == NSEventTypeOtherMouseDragged) type = wxEVT_MOTION;
        else type = wxEVT_MIDDLE_DOWN;
    } else {
        if (native.type == NSEventTypeLeftMouseUp) type = wxEVT_LEFT_UP;
        else if (native.type == NSEventTypeLeftMouseDragged) type = wxEVT_MOTION;
        else if (native.type != NSEventTypeLeftMouseDown) return false;
    }
    wxMouseEvent event(type);
    NSSharpView *view = (__bridge NSSharpView *)native_;
    const NSPoint point = [view convertPoint:native.locationInWindow fromView:nil];
    event.SetPosition(wxPoint(point.x,view.isFlipped ? point.y : view.bounds.size.height-point.y));
    event.SetLeftDown(!middle && native.type != NSEventTypeLeftMouseUp);
    event.SetMiddleDown(middle && native.type != NSEventTypeOtherMouseUp);
    event.SetControlDown(native.modifierFlags&NSEventModifierFlagCommand);
    event.SetRawControlDown(native.modifierFlags&NSEventModifierFlagControl);
    event.SetAltDown(native.modifierFlags&NSEventModifierFlagOption); event.SetShiftDown(native.modifierFlags&NSEventModifierFlagShift);
    event.SetEventObject(this); event.SetId(GetId());
    return GetEventHandler()->ProcessEvent(event) && !event.GetSkipped();
}
bool NativeEditor::nativeCharacter(uint32_t character) {
    wxKeyEvent event(wxEVT_CHAR); event.SetEventObject(this); event.SetId(GetId());
    event.m_uniChar = character; event.m_keyCode = character < 128 ? character : WXK_NONE;
    if (NSEvent *native = NSApp.currentEvent;native && native.type == NSEventTypeKeyDown) {
        event.SetControlDown(native.modifierFlags&NSEventModifierFlagCommand);
        event.SetRawControlDown(native.modifierFlags&NSEventModifierFlagControl);
        event.SetAltDown(native.modifierFlags&NSEventModifierFlagOption);
        event.SetShiftDown(native.modifierFlags&NSEventModifierFlagShift);
    }
    const bool previous = nativeKeyActive_; nativeKeyActive_ = true;
    const bool handled = GetEventHandler()->ProcessEvent(event) && !event.GetSkipped();
    nativeKeyActive_ = previous; return handled;
}
bool NativeEditor::nativeCharacterActive() const { return nativeKeyActive_; }
bool NativeEditor::nativeWheel(void *raw) {
    NSEvent *native = (__bridge NSEvent *)raw;
    wxMouseEvent event(wxEVT_MOUSEWHEEL); event.SetEventObject(this); event.SetId(GetId());
    event.m_wheelAxis = std::abs(native.scrollingDeltaY) >= std::abs(native.scrollingDeltaX) ?
        wxMOUSE_WHEEL_VERTICAL : wxMOUSE_WHEEL_HORIZONTAL;
    const auto delta = event.m_wheelAxis == wxMOUSE_WHEEL_VERTICAL ? native.scrollingDeltaY : native.scrollingDeltaX;
    event.m_wheelRotation = static_cast<int>(std::round(delta*120));
    event.m_wheelDelta = 120; event.m_linesPerAction = 3;
    event.SetControlDown(native.modifierFlags&NSEventModifierFlagCommand);
    event.SetRawControlDown(native.modifierFlags&NSEventModifierFlagControl);
    event.SetAltDown(native.modifierFlags&NSEventModifierFlagOption); event.SetShiftDown(native.modifierFlags&NSEventModifierFlagShift);
    return GetEventHandler()->ProcessEvent(event) && !event.GetSkipped();
}
int NativeEditor::FormatRange(bool draw,int begin,int end,wxDC *dc,wxDC *measure,wxRect render,wxRect page) {
    const auto context = [](wxDC *value) -> void * {
        return value && value->GetGraphicsContext() ? value->GetGraphicsContext()->GetNativeContext() : nullptr;
    };
    Sci_RangeToFormatFull range{context(dc),context(measure),
        {render.x,render.y,render.GetRight()+1,render.GetBottom()+1},
        {page.x,page.y,page.GetRight()+1,page.GetBottom()+1},{begin,end}};
    return SendMsg(SCI_FORMATRANGEFULL,draw,reinterpret_cast<intptr_t>(&range));
}
wxString NativeEditor::nativeFontFace(const wxFont &font) const {
    auto face = font.GetFaceName();
    if (face.empty()) {
        // A wx font created by family has no explicit face. Preserve the actual
        // family that wx/CoreText resolved instead of sending an empty name.
        CFStringRef family = CTFontCopyFamilyName(font.OSXGetCTFont());
        NSString *name = (__bridge NSString *)family;
        face = wxString::FromUTF8(name.UTF8String); CFRelease(family);
    }
    return face;
}
