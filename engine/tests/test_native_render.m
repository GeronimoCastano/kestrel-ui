#import <Cocoa/Cocoa.h>
#include <stdio.h>
#include <stdlib.h>

@interface RenderSource : NSObject <NSTableViewDataSource>
@property(nonatomic, strong) NSArray<NSString *> *items;
@end
@implementation RenderSource
- (NSInteger)numberOfRowsInTableView:(NSTableView *)tableView {
    (void)tableView;
    return (NSInteger)self.items.count;
}
- (id)tableView:(NSTableView *)tableView objectValueForTableColumn:(NSTableColumn *)column
            row:(NSInteger)row {
    (void)tableView; (void)column;
    return row >= 0 && row < (NSInteger)self.items.count ? self.items[row] : @"";
}
@end

int main(int argc, char **argv) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 560, 360)
            styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
        NSView *content = window.contentView;
        content.wantsLayer = YES;
        content.layer.backgroundColor = [NSColor colorWithWhite:0.11 alpha:1.0].CGColor;

        NSTextField *title = [NSTextField labelWithString:@"Native controls"];
        title.font = [NSFont systemFontOfSize:22 weight:NSFontWeightSemibold];
        title.textColor = [NSColor whiteColor];
        title.frame = NSMakeRect(24, 300, 300, 30);
        [content addSubview:title];

        NSPopUpButton *picker = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(24, 248, 240, 28)
                                                          pullsDown:NO];
        [picker addItemsWithTitles:@[@"Automatic", @"Light", @"Dark"]];
        [picker selectItemAtIndex:0];
        [content addSubview:picker];

        NSSegmentedControl *tabs = [NSSegmentedControl segmentedControlWithLabels:@[@"General", @"Advanced", @"Privacy"]
            trackingMode:NSSegmentSwitchTrackingSelectOne target:nil action:nil];
        tabs.frame = NSMakeRect(288, 248, 248, 28);
        tabs.selectedSegment = 0;
        [content addSubview:tabs];

        NSButton *toggle = [NSButton checkboxWithTitle:@"Enable notifications" target:nil action:nil];
        [toggle setButtonType:NSButtonTypeSwitch];
        toggle.state = NSControlStateValueOn;
        toggle.frame = NSMakeRect(24, 208, 260, 24);
        [content addSubview:toggle];

        NSTableView *table = [[NSTableView alloc] initWithFrame:NSMakeRect(0, 0, 512, 140)];
        NSTableColumn *column = [[NSTableColumn alloc] initWithIdentifier:@"value"];
        column.width = 490;
        [table addTableColumn:column];
        table.headerView = nil;
        table.rowHeight = 26;
        RenderSource *source = [RenderSource new];
        source.items = @[@"General", @"Appearance", @"Notifications", @"Privacy"];
        table.dataSource = source;
        [table selectRowIndexes:[NSIndexSet indexSetWithIndex:1] byExtendingSelection:NO];
        NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(24, 40, 512, 140)];
        scroll.documentView = table;
        scroll.hasVerticalScroller = NO;
        scroll.wantsLayer = YES;
        scroll.layer.cornerRadius = 8;
        [content addSubview:scroll];

        [window layoutIfNeeded];
        [content displayIfNeeded];
        NSBitmapImageRep *rep = [content bitmapImageRepForCachingDisplayInRect:content.bounds];
        [content cacheDisplayInRect:content.bounds toBitmapImageRep:rep];
        NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        const char *path = argc > 1 ? argv[1] : "native-controls.png";
        BOOL written = [png writeToFile:[NSString stringWithUTF8String:path] atomically:YES];
        printf("native controls render %dx%d -> %s (%s)\n", (int)rep.pixelsWide,
               (int)rep.pixelsHigh, path, written ? "ok" : "failed");
        return written ? 0 : 1;
    }
}
