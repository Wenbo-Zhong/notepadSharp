#include "../platform/wx/NativeEditor.h"
#include "../third_party/scintilla/cocoa/ScintillaView.h"
#include <wx/image.h>
#include <stdexcept>
#include <filesystem>
#include <cstdlib>
#include "../platform/wx/WorkflowDialog.h"

@interface NSParityDragInfo : NSObject
@property(nonatomic,strong) NSPasteboard *pasteboard;
@property(nonatomic,assign) NSPoint location;
@end
@implementation NSParityDragInfo
- (NSPasteboard *)draggingPasteboard { return _pasteboard; }
- (NSPoint)draggingLocation { return _location; }
- (NSDragOperation)draggingSourceOperationMask { return NSDragOperationCopy; }
@end

bool nativeEditorIsFirstResponder(NativeEditor *editor) {
    ScintillaView *view = static_cast<ScintillaView *>(editor->GetHandle());
    return view.window && view.window.firstResponder == [view content];
}

bool nativeEditorDropFiles(NativeEditor *editor,const std::vector<std::string> &paths) {
    ScintillaView *view = static_cast<ScintillaView *>(editor->GetHandle());
    NSParityDragInfo *info = [NSParityDragInfo new];
    info.pasteboard = [NSPasteboard pasteboardWithUniqueName];
    NSMutableArray *urls = [NSMutableArray array];
    for (const auto &path : paths) {
        NSString *text = [[NSString alloc] initWithBytes:path.data() length:path.size() encoding:NSUTF8StringEncoding];
        [urls addObject:[NSURL fileURLWithPath:text]];
    }
    if (![info.pasteboard writeObjects:urls]) return false;
    SCIContentView *content = [view content];
    info.location = [content convertPoint:NSMakePoint(30,20) toView:nil];
    [content draggingEntered:(id<NSDraggingInfo>)info];
    const bool accepted = [content performDragOperation:(id<NSDraggingInfo>)info];
    [content concludeDragOperation:(id<NSDraggingInfo>)info];
    [info.pasteboard releaseGlobally];
    return accepted;
}
void nativeEditorMiddle(NativeEditor *editor,bool down) {
    ScintillaView *view = static_cast<ScintillaView *>(editor->GetHandle());
    const NSPoint location = [view convertPoint:NSMakePoint(30,20) toView:nil];
    CGEventRef mouse = CGEventCreateMouseEvent(nullptr,down ? kCGEventOtherMouseDown : kCGEventOtherMouseUp,
        CGPointMake(location.x,location.y),kCGMouseButtonCenter);
    NSEvent *event = [NSEvent eventWithCGEvent:mouse]; CFRelease(mouse);
    if (down) [[view content] otherMouseDown:event]; else [[view content] otherMouseUp:event];
}

void nativeEditorSelectionButton(NativeEditor *editor,int x,int y,bool control,int clicks,bool down) {
    ScintillaView *view = static_cast<ScintillaView *>(editor->GetHandle());
    const NSPoint local = NSMakePoint(x,view.isFlipped ? y : view.bounds.size.height-y);
    const NSPoint location = [view convertPoint:local toView:nil];
    const auto type = down ? NSEventTypeLeftMouseDown : NSEventTypeLeftMouseUp;
        NSEvent *event = [NSEvent mouseEventWithType:type location:location
            modifierFlags:control ? NSEventModifierFlagCommand : 0
            timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:view.window.windowNumber
            context:nil eventNumber:0 clickCount:clicks pressure:type == NSEventTypeLeftMouseDown ? 1 : 0];
        if (type == NSEventTypeLeftMouseDown) [[view content] mouseDown:event];
        else [[view content] mouseUp:event];
}
void nativeEditorSelectionClick(NativeEditor *editor,int x,int y,bool control,int clicks) {
    nativeEditorSelectionButton(editor,x,y,control,clicks,true);
    nativeEditorSelectionButton(editor,x,y,control,clicks,false);
}

wxRect nativeEditorInk(NativeEditor *editor,const std::string &path) {
    wxInitAllImageHandlers();
    ScintillaView *view = static_cast<ScintillaView *>(editor->GetHandle());
    const NSRect visible = view.scrollView.contentView.bounds;
    SCIContentView *content = [view content];
    [content displayIfNeeded];
    NSBitmapImageRep *rep = [content bitmapImageRepForCachingDisplayInRect:visible];
    if (!rep) throw std::runtime_error("Native editor image unavailable");
    [content cacheDisplayInRect:visible toBitmapImageRep:rep];
    wxImage image(rep.pixelsWide,rep.pixelsHigh);
    int left = image.GetWidth(),right = -1,top = image.GetHeight(),bottom = -1;
    const auto factor = rep.pixelsWide/visible.size.width;
    for (int y = 0;y < image.GetHeight();++y) for (int x = 0;x < image.GetWidth();++x) {
        NSColor *color = [[rep colorAtX:x y:y] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
        const auto alpha = color.alphaComponent;
        const auto r = int((color.redComponent*alpha+1-alpha)*255),
            g = int((color.greenComponent*alpha+1-alpha)*255),b = int((color.blueComponent*alpha+1-alpha)*255);
        image.SetRGB(x,y,r,g,b);
        if (y < 35*factor && r < 150 && g < 150 && b < 150) {
            left = std::min(left,x); right = std::max(right,x); top = std::min(top,y); bottom = std::max(bottom,y);
        }
    }
    if (!path.empty()) image.SaveFile(wxString::FromUTF8(path),wxBITMAP_TYPE_PNG);
    if (const auto *capture = std::getenv("NS_PARITY_CAPTURE_DIR");capture && !path.empty())
        image.SaveFile(wxString::FromUTF8((std::filesystem::u8path(capture)/std::filesystem::u8path(path).filename()).u8string()),
            wxBITMAP_TYPE_PNG);
    const auto controlOrigin = [view convertPoint:visible.origin fromView:content];
    const auto controlTop = view.isFlipped ? controlOrigin.y : view.bounds.size.height-controlOrigin.y;
    return right < left ? wxRect{} : wxRect(left/factor+controlOrigin.x,top/factor+controlTop,
        (right-left+1)/factor,(bottom-top+1)/factor);
}
void nativeEditorArrow(NativeEditor *editor,bool right,int modifiers) {
    ScintillaView *view = static_cast<ScintillaView *>(editor->GetHandle());
    unichar ch = right ? NSRightArrowFunctionKey : NSLeftArrowFunctionKey;
    NSString *text = [NSString stringWithCharacters:&ch length:1];
    NSEventModifierFlags flags = 0;
    if (modifiers&SCMOD_CTRL) flags |= NSEventModifierFlagCommand;
    if (modifiers&SCMOD_SHIFT) flags |= NSEventModifierFlagShift;
    if (modifiers&SCMOD_ALT) flags |= NSEventModifierFlagOption;
    NSEvent *key = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:flags
        timestamp:0 windowNumber:view.window.windowNumber context:nil characters:text charactersIgnoringModifiers:text
        isARepeat:NO keyCode:right ? 124 : 123];
    [[view content] keyDown:key];
}
void nativeEditorInsert(NativeEditor *editor,const std::string &bytes) {
    ScintillaView *view = static_cast<ScintillaView *>(editor->GetHandle());
    NSString *text = [[NSString alloc] initWithBytes:bytes.data() length:bytes.size() encoding:NSUTF8StringEncoding];
    [[view content] insertText:text replacementRange:NSMakeRange(NSNotFound,0)];
}
void runNativeWorkflowDialogTests(const std::filesystem::path &root) {
    const auto start = root/"native-dialog-start",browsed = root/"native-dialog-browsed";
    std::filesystem::create_directories(start); std::filesystem::create_directories(browsed);
    for (bool save : {false,true}) {
        __block bool changed = false;
        __block int ticks = 0,changedAt = 0;
        NSString *destination = [NSString stringWithUTF8String:browsed.u8string().c_str()];
        NSTimer *timer = [NSTimer timerWithTimeInterval:0.1 repeats:YES block:^(NSTimer *active) {
            ++ticks;
            for (NSWindow *window in NSApp.windows) if ([window isKindOfClass:[NSSavePanel class]] && window.visible) {
                NSSavePanel *panel = (NSSavePanel *)window;
                if (!changed) { panel.directoryURL = [NSURL fileURLWithPath:destination]; changed = true; changedAt = ticks; }
                else if (ticks > changedAt+4) { [active invalidate]; [panel cancel:nil]; }
            }
            if (ticks > 150) { [active invalidate]; [NSApp abortModal]; }
        }];
        [[NSRunLoop mainRunLoop] addTimer:timer forMode:NSRunLoopCommonModes];
        const auto result = showWorkflowDialog(nullptr,{"Native canceled directory test",start.u8string(),"fixture.txt",
            "所有文件|*",save});
        [timer invalidate];
        if (!changed || result.accepted || result.directory != browsed.u8string())
            throw std::runtime_error("native Open/Save cancellation must retain the actual browsed directory");
    }
}
