// Home Assistant over MQTT: connection, discovery, state publishing and commands.
// Everything network-related runs in its own task so a slow or missing broker never stalls the UI; commands that arrive
// from Home Assistant are queued and applied to the model from loop() (mqtt_tick).
//
// Topics (retained), base = fancoil/<hub>, hub = last 3 bytes of the CYD's MAC, uid = fc_<node MAC>:
//   <base>/status                      online / offline (last will)
//   <base>/<uid>/{mode,target,fan_mode,current,action,rssi,online,speed}   state (speed = off/low/medium/high, what the fan runs now)
//   <base>/<uid>/{mode,target,fan_mode}/set                           commands from HA
//   <base>/auto, <base>/auto/set       "Local automations" switch
//   <base>/dark, <base>/dark/set       "Dark mode" switch (ON = dark theme, OFF = light)
// Discovery: homeassistant/climate/<uid>/config, .../sensor/<uid>_rssi/config, .../switch/cyd_<hub>_auto/config, .../cyd_<hub>_dark/config
#pragma once

enum MqttState { MQTT_UNSET = 0, MQTT_NO_WIFI, MQTT_CONNECTING, MQTT_CONNECTED, MQTT_AUTH, MQTT_UNREACHABLE };

void mqtt_init();            // after model_init(); starts the task
void mqtt_tick();            // from loop(): applies queued commands
void mqtt_config_changed();  // broker / user / password / discovery were edited: reconnect and republish
int mqtt_state();
const char *mqtt_state_text();
