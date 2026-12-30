#include <cassert>
#include <cstdio>
#include "key_session.h"
#include "usb_export.h"
#include <tusb.h>
int main(){
  radioRunning=true;
  KeySession session;
  UsbExport port;
  for(int i=0;i<4096;++i){
    M5.Imu.enabled=i%4!=0;
    session.start();
    for(int block=0;block<8;++block){
      const int n=8*i+block;
      for(int j=0;j<=n%4;++j){
        const float a=n*4+j;
        M5.Imu.data={{a,-a,1.0f},{-1.0f,a+2,-a-3}};
        M5.Imu.mask=(n+j+i)%5;
        session.pollImu();
      }
      assert(!session.data());
      session.tick();
    }
    assert(fillCount==8u*(i+1) && fillBytes==256u*(i+1) && session.data());
    assert(session.usedImu()==M5.Imu.enabled);
    assert(port.request());
    for(int t=0;t<120;t++){
      const auto r=port.send(session.data(),256);
      if (r==UsbExport::Result::Complete) break;
      assert(r==UsbExport::Result::Sending);
      delay(33);
    }
    assert(!port && !port.blocked());
    fwrite(session.data(),1,256,stdout);
    fwrite(session.digestPrefix(),1,4,stdout);
    fwrite(Serial.sent.data(),1,Serial.sent.size(),stdout);
    Serial.sent.clear();
  }
}
