# Cardputer ADV firmware credits

The project's MIT license covers its own code. These notices identify
the libraries pinned in `platformio.ini` and selected components
of the ESP32-S3 firmware. Each upstream component retains its own license.

## Pinned libraries

| Library | Use in this build | MIT copyright notices |
| --- | --- | --- |
| [M5Cardputer](https://github.com/m5stack/M5Cardputer) 1.1.1 | Board and keyboard | Copyright (c) 2025 M5Stack Technology CO LTD |
| [M5Unified](https://github.com/m5stack/M5Unified) 0.2.29 | Board services and IMU | Copyright (c) 2021 M5Stack |
| [M5GFX](https://github.com/m5stack/M5GFX) 0.2.36 | Display | Copyright (c) 2021 M5Stack |
| [Crypto](https://github.com/rweather/arduinolibs) 0.4.0 by Rhys Weatherley | SHA-256, HMAC and buffer clearing | Copyright (C) 2015, 2016, 2018, 2022 Southern Storm Software, Pty Ltd. |
| [IRremote](https://github.com/Arduino-IRremote/Arduino-IRremote) 5.0.0 | M5Cardputer declares this dependency. The ADV application link map lists no IRremote object code. | (c) Copyright 2009 [Ken Shirriff](http://www.righto.com), (c) Copyright 2016 Rafi Khan, (c) Copyright 2020-2022 Armin Joachimsmeyer et al. |

M5Cardputer includes the [Adafruit TCA8418 driver](https://github.com/adafruit/Adafruit_TCA8418)
by Limor Fried of Adafruit Industries (BSD). M5GFX incorporates
[LovyanGFX](https://github.com/lovyan03/LovyanGFX/blob/master/license.txt)
by lovyan03 (FreeBSD) and the Adafruit GLCD font (BSD notice below).
It also uses [result](https://github.com/bitwizeshift/result/blob/master/LICENSE)
under the MIT license. Copyright (c) 2017-2021 Matthew Rodusek All rights reserved.

## Framework and SDK

[pioarduino 55.03.35](https://github.com/pioarduino/platform-espressif32/releases/tag/55.03.35)
provides the build configuration. The build uses [Arduino-ESP32 3.3.5](https://github.com/espressif/arduino-esp32/tree/3.3.5)
([LGPL-2.1 or later](https://www.gnu.org/licenses/old-licenses/lgpl-2.1.html))
and Espressif's precompiled [ESP-IDF 5.5 components](https://github.com/espressif/esp-idf/tree/9bb7aa84fe).
The release includes Arduino-ESP32's `boot_app0.bin`. Individual files and
libraries have their own terms, including [Apache-2.0](https://www.apache.org/licenses/LICENSE-2.0)
for Espressif's USB CDC and hardware RNG interfaces.

The application links the following SDK components, among others.

- [TinyUSB](https://github.com/hathach/tinyusb) device and CDC support, MIT.
  Copyright (c) 2019 Ha Thach (tinyusb.org)
- [FreeRTOS Kernel](https://github.com/FreeRTOS/FreeRTOS-Kernel) 10.5.1 with
  Espressif's SMP changes, MIT. Copyright (C) 2021 Amazon.com, Inc. or its
  affiliates. All Rights Reserved. Espressif Systems (Shanghai) CO LTD contributed in 2023.
- [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) 3.6.5 (`libmbedcrypto`).
  Copyright The Mbed TLS Contributors. Its upstream headers specify Apache-2.0
  or [GPL-2.0 or later](https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).

## MIT permission notice for the components identified above

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

## Adafruit GLCD font

Software License Agreement (BSD License)

Copyright (c) 2012 Adafruit Industries.  All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

- Redistributions of source code must retain the above copyright notice,
  this list of conditions and the following disclaimer.
- Redistributions in binary form must reproduce the above copyright notice,
  this list of conditions and the following disclaimer in the documentation
  and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.
