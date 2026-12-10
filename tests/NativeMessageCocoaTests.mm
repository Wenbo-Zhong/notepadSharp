#include "NativeMessageDialog.h"
#import <Cocoa/Cocoa.h>
#include <stdexcept>

void activateCocoaTestWindow(wxFrame &frame) {
    if (@available(macOS 10.15, *)) {
        auto *configuration=[NSWorkspaceOpenConfiguration configuration];
        configuration.activates=YES;
        configuration.createsNewApplicationInstance=NO;
        [[NSWorkspace sharedWorkspace] openApplicationAtURL:[NSBundle mainBundle].bundleURL
            configuration:configuration completionHandler:nil];
    }
    frame.Raise();
}

struct NativeMessageCocoaTestAccess {
    static NSAlert *create(NativeMessageDialog &dialog) {
        return static_cast<NSAlert *>(dialog.createNativeAlert());
    }
};

namespace {
void check(bool success,const char *message) {
    if (!success) throw std::runtime_error(message);
}
void checkDirection(NSView *view,bool rtl,int &fields) {
    check(view.userInterfaceLayoutDirection == (rtl ? NSUserInterfaceLayoutDirectionRightToLeft :
        NSUserInterfaceLayoutDirectionLeftToRight),"native NSAlert child direction matches the imported interface");
    if ([view isKindOfClass:[NSTextField class]]) {
        NSTextField *field = (NSTextField *)view; ++fields;
        check(field.alignment == (rtl ? NSTextAlignmentRight : NSTextAlignmentLeft) &&
            field.cell.baseWritingDirection == (rtl ? NSWritingDirectionRightToLeft : NSWritingDirectionLeftToRight),
            "native NSAlert text alignment and writing direction use the selected language");
    }
    for (NSView *child in view.subviews) checkDirection(child,rtl,fields);
}
}

void runNativeMessageCocoaTests() {
    @autoreleasepool {
        for (bool rtl : {false,true}) for (long style : {long(wxYES_NO),long(wxYES_NO|wxNO_DEFAULT),long(wxOK|wxCANCEL)}) {
            NativeMessageDialog dialog(nullptr,"消息 中文😀","标题 中文😀",style);
            dialog.SetLayoutDirection(rtl ? wxLayout_RightToLeft : wxLayout_LeftToRight);
            NSAlert *alert = NativeMessageCocoaTestAccess::create(dialog);
            struct Release { NSAlert *alert; ~Release() { [alert release]; } } release{alert};
            check([alert.messageText isEqualToString:@"标题 中文😀"] &&
                [alert.informativeText isEqualToString:@"消息 中文😀"] && alert.buttons.count == 2,
                "actual NSAlert preserves Unicode message and native button count");
            int fields = 0; checkDirection(alert.window.contentView,rtl,fields);
            check(fields >= 2,"actual NSAlert contains the title and informative text fields");
            dialog.ModalFinishedCallback(alert,NSAlertFirstButtonReturn);
            check(dialog.GetReturnCode() == (style & wxYES_NO ? style & wxNO_DEFAULT ? wxID_NO : wxID_YES : wxID_OK),
                "native default button returns the original wx action");
            dialog.ModalFinishedCallback(alert,NSAlertSecondButtonReturn);
            check(dialog.GetReturnCode() == (style & wxYES_NO ? style & wxNO_DEFAULT ? wxID_YES : wxID_NO : wxID_CANCEL),
                "native alternate button returns the original wx action");
            dialog.ModalFinishedCallback(alert,NSModalResponseAbort);
            check(dialog.GetReturnCode() == wxID_CANCEL,"native abort preserves cancellation");
        }
    }
}
