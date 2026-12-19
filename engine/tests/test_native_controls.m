#import <Cocoa/Cocoa.h>
#include <stdio.h>

@interface KuiActionTarget : NSObject
@property(nonatomic) int fired;
- (void)fire:(id)sender;
@end
@implementation KuiActionTarget
- (void)fire:(id)sender { (void)sender; self.fired++; }
@end

static int failures = 0;
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "FAIL %d: %s\n", __LINE__, #condition); failures++; } } while (0)

int main(void) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        NSPopUpButton *picker = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 0, 200, 28)
                                                          pullsDown:NO];
        [picker addItemWithTitle:@"Alpha"];
        [picker addItemWithTitle:@"Beta"];
        CHECK(picker.numberOfItems == 2);
        KuiActionTarget *actions = [KuiActionTarget new];
        picker.target = actions;
        picker.action = @selector(fire:);
        [picker selectItemAtIndex:1];
        [picker sendAction:picker.action to:picker.target];
        CHECK(picker.indexOfSelectedItem == 1);
        CHECK(actions.fired == 1);

        NSSegmentedControl *tabs = [NSSegmentedControl segmentedControlWithLabels:@[@"One", @"Two", @"Three"]
            trackingMode:NSSegmentSwitchTrackingSelectOne target:nil action:nil];
        CHECK(tabs.segmentCount == 3);
        tabs.target = actions;
        tabs.action = @selector(fire:);
        tabs.selectedSegment = 2;
        [tabs sendAction:tabs.action to:tabs.target];
        CHECK(tabs.selectedSegment == 2);
        CHECK(actions.fired == 2);

        NSButton *toggle = [NSButton checkboxWithTitle:@"Enabled" target:nil action:nil];
        [toggle setButtonType:NSButtonTypeSwitch];
        toggle.target = actions;
        toggle.action = @selector(fire:);
        toggle.state = NSControlStateValueOn;
        [toggle sendAction:toggle.action to:toggle.target];
        CHECK(toggle.state == NSControlStateValueOn);
        CHECK(actions.fired == 3);
        CHECK(toggle.accessibilityLabel != nil);

        NSTableView *table = [[NSTableView alloc] initWithFrame:NSMakeRect(0, 0, 200, 100)];
        [table addTableColumn:[[NSTableColumn alloc] initWithIdentifier:@"value"]];
        CHECK(table.numberOfColumns == 1);

        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = @"Native controls";
        alert.accessoryView = picker;
        [alert layout];
        CHECK(alert.accessoryView == picker);
    }
    if (failures == 0) printf("native control construction passed\n");
    return failures != 0;
}
