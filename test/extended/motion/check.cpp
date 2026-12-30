#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#define M5UNIFIED_IMPLEMENTATION
#define ESP_PLATFORM
#define CONFIG_IDF_TARGET_ESP32S3
#define CONFIG_IDF_TARGET "esp32s3"
#define __M5UNIFIED_HPP__
#define M5_LOGV(...)
#define M5_LOGD(...)
#define pdMS_TO_TICKS(x) (x)
void vTaskDelay(int) {}
using i2c_port_t = int;
enum { ESP_OK, NVS_READONLY, NVS_READWRITE };
int nvs_open(const char*,int,uint32_t*) {return 1;}
int nvs_close(uint32_t){return 0;}
int nvs_get_i32(uint32_t,const char*,int32_t*){return 1;}
int nvs_set_i32(uint32_t,const char*,int32_t){return 1;}
namespace m5gfx { uint32_t micros() { static uint32_t count=0; return count+=33333; } }
namespace m5 {
enum class board_t {board_unknown,board_M5CardputerADV,board_M5Stack,board_M5StackCoreS3,board_M5StackChan,board_M5AtomS3R,board_M5AtomS3RCam,board_M5AtomS3RExt,board_M5ChainCaptain,board_M5StickS3};
}
#include "imu/IMU_Base.inl"
#include "imu/MPU6886_Class.inl"
#include "imu/SH200Q_Class.inl"
#include "imu/BMI270_Class.inl"
#include "imu/BMM150_Class.inl"
#include "imu/AK8963_Class.inl"
#include "IMU_Class.inl"
#undef ESP_PLATFORM
static uint8_t sensor = 0, flags = 0;
static bool failed = false;
static int bursts = 0;
static int16_t raw[10] = {-12,34,-56,0,4096,8192,12288,-4096,-8192,-12288};
namespace m5 {
I2C_Class In_I2C, Ex_I2C;
bool I2C_Class::begin(){return true;}
bool I2C_Class::writeRegister8(uint8_t a,uint8_t,uint8_t,uint32_t) const {return a==sensor;}
bool I2C_Class::writeRegister(uint8_t a,uint8_t,const uint8_t*,size_t,uint32_t) const {return a==sensor;}
bool I2C_Class::bitOn(uint8_t,uint8_t,uint8_t,uint32_t) const {return false;}
bool I2C_Class::bitOff(uint8_t,uint8_t,uint8_t,uint32_t) const {return false;}
uint8_t I2C_Class::readRegister8(uint8_t a,uint8_t r,uint32_t) const {
 if (a!=sensor) return 0;
 if (r==0) return 0x24;
 if (r==0x7c || r==0x21) return 1;
 if (r==0x1d) return flags;
 return 0;
}
bool I2C_Class::readRegister(uint8_t a,uint8_t r,uint8_t* output,size_t n,uint32_t) const {
 if (a!=sensor || r!=0x04 || n!=sizeof(raw)) return false;
 ++bursts;
 if (failed) return false;
 memcpy(output,raw,sizeof(raw));
 return true;
}
}
struct { m5::IMU_Class Imu; } M5;
#include "key_session.h"
using State=KeySession::State;
void complete(KeySession& k, bool expected) {
 auto count=fillCount, bytes=fillBytes;
 k.start();
 assert(!k.data() && !k.usedImu() && !k.completedBlocks());
 for(int i=0;i<8;++i) {
    assert(!k.data() && k.status()==State::Generating);
    k.tick();
    assert(fillCount==count+i+1 && fillBytes==bytes+(i+1)*32);
 }
 assert(k.data() && k.status()==State::Ready && k.usedImu()==expected);
}
int main(){
 radioRunning=true;
 KeySession k;
 assert(!M5.Imu.begin(&m5::In_I2C,m5::board_t::board_M5CardputerADV));
 k.pollImu();
 complete(k,false);
 assert(bursts==0);
 sensor=0x68;
 assert(M5.Imu.begin(&m5::In_I2C,m5::board_t::board_M5CardputerADV));
 assert(M5.Imu.getType()==m5::imu_bmi270);
 assert(M5.Imu.update()==0);
 for(int f=0;f<256;++f){
    flags=f;
    auto before=bursts;
    unsigned expected=((f&128)?1:0)|((f&64)?2:0)|((f&32)?4:0);
    assert(M5.Imu.update()==expected && bursts==before+!!expected);
    auto out=M5.Imu.getImuData();
    if(expected&1) assert(out.accel.x==1 && out.accel.y==2 && out.accel.z==3);
    if(expected&2) assert(out.gyro.x==-250 && out.gyro.y==-500 && out.gyro.z==-750);
    auto report=k.pollImu();
    assert(report.enabled && report.accel==bool(expected&1) && report.gyro==bool(expected&2));
    complete(k,expected&3);
    failed=true;
    assert(!M5.Imu.update());
    report=k.pollImu();
    assert(report.enabled && !report.accel && !report.gyro);
    complete(k,false);
    failed=false;
 }
 std::array<uint8_t,256> before;
 std::copy_n(k.data(),256,before.begin());
 flags=0x80;
 k.pollImu();
 flags=0x40;
 k.pollImu();
 assert(!k.usedImu() && std::equal(before.begin(),before.end(),k.data()));
 flags=0;
 complete(k,true);
 complete(k,false);
 flags=0xc0;
 k.pollImu();
 k.clear();
 complete(k,false);
 flags=0;
 sensor=0x69;
 m5::IMU_Class second{};
 assert(second.begin(&m5::In_I2C,m5::board_t::board_M5CardputerADV));
 assert(second.getType()==m5::imu_bmi270);
 puts("Passed real M5Unified IMU and BMI270 driver on simulated bus, both addresses, all 256 status masks with and without burst read failure, disconnected, active, regenerated, cleared");
}
