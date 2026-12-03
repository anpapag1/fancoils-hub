// Configuration of the fancoil node. Everything that depends on the real hardware lives here.
#pragma once

#define NODE_FW_VERSION 0x0100   // 1.0

// 1 = the temperature comes from a simulated room (it reacts to the relays), no sensor has to be connected.
//     The CYD cannot tell: the node reports it like any real sensor.
// 0 = real unit: read the sensor in readSensor() (main.cpp) and drive the relays.
#define SIM_SENSOR 1

// Actually switch the relay pins. Leave 0 while nothing is wired: the outputs are only reported and logged.
#define DRIVE_OUTPUTS 0

// Relay outputs. Remap to the real wiring.
#if CONFIG_IDF_TARGET_ESP32C3
// ESP32-C3 GPIOs (avoid 2, 8, 9 which are strapping pins)
#define PIN_FAN_LOW 0
#define PIN_FAN_MED 1
#define PIN_FAN_HIGH 3
#define PIN_HEAT 4   // heating valve / heat-pump heating
#define PIN_COOL 5   // cooling valve / heat-pump cooling
#define PIN_BUTTON 9 // BOOT
#else
// classic ESP32 (e.g. Lolin32 Lite): 1/3 are the serial port, 6..11 the flash, 0/2/12/15 strapping
#define PIN_FAN_LOW 16
#define PIN_FAN_MED 17
#define PIN_FAN_HIGH 18
#define PIN_HEAT 19
#define PIN_COOL 23
#define PIN_BUTTON 0 // BOOT
#endif
#define RELAY_ACTIVE_LEVEL HIGH

// On-board LED: blinks with the fan speed (off = stopped, slow = low, faster = medium, fast = high)
#if CONFIG_IDF_TARGET_ESP32C3
#define PIN_LED 8    // ESP32-C3 Super Mini LED
#else
#define PIN_LED 22   // Lolin32 Lite LED
#endif
#define LED_ACTIVE_LEVEL LOW   // both boards light the LED with a low level

// Pairing / reset button (BOOT on the dev boards).
//   short press: enter pairing mode    hold 5 s: forget the CYD (factory reset of the pairing)

// Simulated room model
#define SIM_START_TEMP 20.0f   // degC
#define SIM_AMBIENT 17.0f      // the room drifts towards this when nothing runs
#define SIM_SPEED 1.0f         // 1 = realistic (about 1 degC in a minute with the fan on high), larger = faster
