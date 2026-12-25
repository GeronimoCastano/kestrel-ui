#include "power.h"
#include <TargetConditionals.h>

#if TARGET_OS_IPHONE
@import UIKit;

int power_level(void) {
    UIDevice *device = UIDevice.currentDevice;
    device.batteryMonitoringEnabled = YES;
    return device.batteryLevel < 0 ? -1 : (int)(device.batteryLevel * 100 + 0.5f);
}

#else
@import Foundation;
@import IOKit.ps;

int power_level(void) {
    id all = CFBridgingRelease(IOPSCopyPowerSourcesInfo());
    NSArray *sources = CFBridgingRelease(IOPSCopyPowerSourcesList((__bridge CFTypeRef)all));
    for (id source in sources) {
        NSDictionary *facts = (__bridge NSDictionary *)IOPSGetPowerSourceDescription((__bridge CFTypeRef)all, (__bridge CFTypeRef)source);
        if ([facts[@kIOPSTypeKey] isEqual:@kIOPSInternalBatteryType]) return [facts[@kIOPSCurrentCapacityKey] intValue];
    }
    return -1;
}
#endif
