#include "AppleDesign.h"
#include <wx/mstream.h>
#include <wx/imagpng.h>
#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>

// wxListBox uses a cell-based NSTableView. AppKit's Source List row views
// don't paint its selection, so supply only that drawing hook.
static const char settingsSelectionKey = 0;
static IMP defaultTableRow = nullptr;
static void drawSettingsRow(id object,SEL selector,NSInteger row,NSRect clip) {
    NSTableView *table = (NSTableView *)object;
    reinterpret_cast<void (*)(id,SEL,NSInteger,NSRect)>(defaultTableRow)(
        object,selector,row,clip);
    if (!objc_getAssociatedObject(table,&settingsSelectionKey) || ![table isRowSelected:row]) return;
    const bool active = table.window.isKeyWindow && table.window.firstResponder == table;
    NSColor *colour = active ? NSColor.selectedContentBackgroundColor :
        NSColor.unemphasizedSelectedContentBackgroundColor;
    [colour setFill];
    NSRect rect = NSInsetRect([table rectOfRow:row],4,1);
    if (!NSIntersectsRect(rect,clip)) return;
    [[NSBezierPath bezierPathWithRoundedRect:rect xRadius:6 yRadius:6] fill];
    for (NSInteger column = 0;column < table.numberOfColumns;++column) {
        NSTextFieldCell *cell = [[table preparedCellAtColumn:column row:row] copy];
        cell.drawsBackground = NO;
        cell.textColor = active ? NSColor.alternateSelectedControlTextColor : NSColor.labelColor;
        [cell drawWithFrame:[table frameOfCellAtColumn:column row:row] inView:table];
    }
}

void appleSettingsSidebar(wxWindow *window) {
    @autoreleasepool {
        NSView *view = window->GetHandle();
        if (![view isKindOfClass:[NSScrollView class]]) return;
        NSView *document = [(NSScrollView *)view documentView];
        if (![document isKindOfClass:[NSTableView class]]) return;
        NSTableView *table = (NSTableView *)document;
        if (!defaultTableRow) {
            const Class base = object_getClass(table);
            const Method drawing = class_getInstanceMethod(base,@selector(drawRow:clipRect:));
            defaultTableRow = method_getImplementation(drawing);
            class_addMethod(base,@selector(drawRow:clipRect:),
                reinterpret_cast<IMP>(drawSettingsRow),method_getTypeEncoding(drawing));
        }
        objc_setAssociatedObject(table,&settingsSelectionKey,@YES,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        if (@available(macOS 11.0,*)) table.style = NSTableViewStyleSourceList;
        table.selectionHighlightStyle = NSTableViewSelectionHighlightStyleRegular;
        // wx colours text cells individually; an opaque cell hides the
        // system's rounded row selection.
        for (NSTableColumn *column in table.tableColumns)
            if ([column.dataCell isKindOfClass:[NSTextFieldCell class]])
                [(NSTextFieldCell *)column.dataCell setDrawsBackground:NO];
        table.rowHeight = std::max(CGFloat(28),table.rowHeight);
        table.intercellSpacing = NSMakeSize(0,6);
    }
}

void appleWindowAppearance(wxWindow *window,bool dark) {
    @autoreleasepool {
        if (@available(macOS 10.14,*)) {
            NSView *view = window->GetHandle();
            NSAppearance *appearance = [NSAppearance appearanceNamed:
                dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
            view.appearance = appearance;
            view.window.appearance = appearance;
        }
    }
}

wxBitmap appleToolbarSymbol(int command,int pixels,double scale,bool disabled,bool dark) {
    @autoreleasepool {
        if (@available(macOS 11.0,*)) {
            NSString *name = nil;
            switch (command) {
            case 41001: name = @"doc.badge.plus"; break;
            case 41002: name = @"folder"; break;
            case 41006: name = @"square.and.arrow.down"; break;
            case 41007: name = @"square.and.arrow.down.on.square"; break;
            case 41003: name = @"xmark"; break;
            case 41004: name = @"xmark.square"; break;
            case 41010: name = @"printer"; break;
            case 42003: name = @"arrow.uturn.backward"; break;
            case 42004: name = @"arrow.uturn.forward"; break;
            case 42001: name = @"scissors"; break;
            case 42002: name = @"doc.on.doc"; break;
            case 42005: name = @"clipboard"; break;
            case 43001: name = @"magnifyingglass"; break;
            case 43003: name = @"arrow.left.arrow.right"; break;
            case 44023: name = @"plus.magnifyingglass"; break;
            case 44024: name = @"minus.magnifyingglass"; break;
            case 44035: name = @"arrow.up.arrow.down"; break;
            case 44036: name = @"arrow.left.arrow.right"; break;
            case 44022: name = @"text.justify.leading"; break;
            case 44019: name = @"paragraphsign"; break;
            case 44020: name = @"line.3.horizontal.decrease"; break;
            case 46250: name = @"curlybraces"; break;
            case 44080: name = @"map"; break;
            case 44070: name = @"doc.text"; break;
            case 44084: name = @"list.bullet.indent"; break;
            case 44085: name = @"sidebar.left"; break;
            case 44097: name = @"eye"; break;
            case 42018: name = @"record.circle"; break;
            case 42019: name = @"stop"; break;
            case 42021: name = @"play"; break;
            case 42032: name = @"repeat"; break;
            case 42025: name = @"square.and.arrow.down"; break;
            default: return {};
            }
            NSImage *symbol = [NSImage imageWithSystemSymbolName:name accessibilityDescription:nil];
            if (!symbol) return {};
            auto *configuration = [NSImageSymbolConfiguration configurationWithPointSize:16
                weight:NSFontWeightRegular scale:NSImageSymbolScaleMedium];
            symbol = [symbol imageWithSymbolConfiguration:configuration];
            NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
                pixelsWide:pixels pixelsHigh:pixels bitsPerSample:8 samplesPerPixel:4
                hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
            [NSGraphicsContext saveGraphicsState];
            [NSGraphicsContext setCurrentContext:[NSGraphicsContext graphicsContextWithBitmapImageRep:rep]];
            const CGFloat ratio = std::min(CGFloat(pixels)*0.84/symbol.size.width,
                                           CGFloat(pixels)*0.84/symbol.size.height);
            const NSSize size = NSMakeSize(symbol.size.width*ratio,symbol.size.height*ratio);
            const NSRect bounds = NSMakeRect((pixels-size.width)/2,(pixels-size.height)/2,size.width,size.height);
            [symbol drawInRect:bounds fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1];
            NSColor *ink = dark ? [NSColor colorWithWhite:0.94 alpha:disabled ? 0.35 : 1] :
                                  [NSColor colorWithWhite:0.18 alpha:disabled ? 0.35 : 1];
            [ink setFill]; NSRectFillUsingOperation(NSMakeRect(0,0,pixels,pixels),NSCompositingOperationSourceIn);
            [NSGraphicsContext restoreGraphicsState];
            NSData *data = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
            if (!wxImage::FindHandler(wxBITMAP_TYPE_PNG)) wxImage::AddHandler(new wxPNGHandler);
            wxMemoryInputStream stream(data.bytes,data.length);
            wxImage image(stream,wxBITMAP_TYPE_PNG);
            if (!image.IsOk()) return {};
            wxBitmap bitmap(image); bitmap.SetScaleFactor(scale); return bitmap;
        }
        return {};
    }
}
