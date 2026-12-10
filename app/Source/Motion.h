#pragma once
// The device's accelerometer (phones and tablets), for shaking the angklung.
// iOS: Core Motion (MotionIOS.mm). Android: the SensorManager through JNI.
// Desktop: none (start() returns false).

namespace motion {

bool start();  // false when the device has no accelerometer
void stop();
// The latest reading in g (gravity included). False before the first one.
bool read(float& x, float& y, float& z);

} // namespace motion
