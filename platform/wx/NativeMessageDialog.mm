#include "NativeMessageDialog.h"
#include <wx/modalhook.h>
#include <wx/evtloop.h>
#include <wx/osx/private.h>
#include <wx/thread.h>
#import <Cocoa/Cocoa.h>

namespace {
void applyDirection(NSView *view,bool rtl) {
    view.userInterfaceLayoutDirection = rtl ? NSUserInterfaceLayoutDirectionRightToLeft :
        NSUserInterfaceLayoutDirectionLeftToRight;
    if ([view isKindOfClass:[NSTextField class]]) {
        NSTextField *field = static_cast<NSTextField *>(view);
        field.alignment = rtl ? NSTextAlignmentRight : NSTextAlignmentLeft;
        field.cell.baseWritingDirection = rtl ? NSWritingDirectionRightToLeft : NSWritingDirectionLeftToRight;
    }
    for (NSView *child in view.subviews) applyDirection(child,rtl);
}
}

void *NativeMessageDialog::createNativeAlert() {
    NSAlert *alert = static_cast<NSAlert *>(ConstructNSAlert());
    const bool rtl = GetLayoutDirection() == wxLayout_RightToLeft;
    applyDirection(alert.window.contentView,rtl);
    [alert layout];
    applyDirection(alert.window.contentView,rtl);
    return alert;
}

int NativeMessageDialog::ShowModal() {
    if (!wxIsMainThread()) return wxMessageDialog::ShowModal();
    WX_HOOK_MODAL_DIALOG();
    wxCFEventLoopPauseIdleEvents pause;
    NSAlert *alert = static_cast<NSAlert *>(createNativeAlert());
    OSXBeginModalDialog();
    const auto response = [alert runModal];
    OSXEndModalDialog();
    ModalFinishedCallback(alert,static_cast<int>(response));
    [alert release];
    return GetReturnCode();
}
