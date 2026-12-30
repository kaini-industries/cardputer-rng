#pragma once

namespace m5 {
struct XYZ { float x, y, z; };
struct imu_data_t { XYZ accel, gyro; };
struct IMU_Class {
    enum { sensor_mask_accel = 1, sensor_mask_gyro = 2 };
    bool enabled = true;
    int mask = 0;
    unsigned updates = 0, reads = 0;
    imu_data_t data{};

    bool isEnabled() const { return enabled; }
    int update() { ++updates; return mask; }
    imu_data_t getImuData() { ++reads; return data; }
};
} // namespace m5
