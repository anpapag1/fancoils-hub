// Over-the-air firmware update (ArduinoOTA): `pio run -e cyd_ota -t upload` from the same network.
#pragma once
void ota_tick();  // call every loop: starts the listener once Wi-Fi is up, then serves updates
