#pragma once

// Only the presence of fresh readings crosses from collection to the display.
struct ImuReport {
    bool enabled;
    bool accel;
    bool gyro;
};
