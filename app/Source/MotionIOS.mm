#include "Motion.h"

#import <CoreMotion/CoreMotion.h>

namespace motion {

static CMMotionManager* manager = nil;

bool start()
{
    if (manager == nil) manager = [[CMMotionManager alloc] init];
    if (!manager.accelerometerAvailable) return false;
    if (!manager.accelerometerActive) {
        manager.accelerometerUpdateInterval = 1.0 / 60.0;
        [manager startAccelerometerUpdates];
    }
    return true;
}

void stop()
{
    if (manager != nil && manager.accelerometerActive) [manager stopAccelerometerUpdates];
}

bool read(float& x, float& y, float& z)
{
    if (manager == nil) return false;
    CMAccelerometerData* d = manager.accelerometerData;
    if (d == nil) return false;
    x = static_cast<float>(d.acceleration.x);
    y = static_cast<float>(d.acceleration.y);
    z = static_cast<float>(d.acceleration.z);
    return true;
}

} // namespace motion
