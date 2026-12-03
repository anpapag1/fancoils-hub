# Third-party material

This repository's own code and documents are under the MIT license (see `LICENSE`). It uses the following, which keep their own
licenses. Check the license of the exact version you install.

| Component | Used for | License |
|---|---|---|
| [LVGL](https://github.com/lvgl/lvgl) 9.2.2 | UI toolkit (hub) | MIT |
| [TFT_eSPI](https://github.com/Bodmer/TFT_eSPI) | Display driver | BSD-style (see the library) |
| [XPT2046_Touchscreen](https://github.com/PaulStoffregen/XPT2046_Touchscreen) | Touch controller | MIT |
| [PubSubClient](https://github.com/knolleary/pubsubclient) | MQTT client | MIT |
| [Arduino core for ESP32](https://github.com/espressif/arduino-esp32) 2.0.x | Framework | LGPL-2.1 |
| [Roboto](https://fonts.google.com/specimen/Roboto) (via `@fontsource/roboto`) | Text in the baked fonts, `src/fonts/` | Apache-2.0 |
| [Material Icons Round](https://fonts.google.com/icons) | Icons in the baked fonts and `tools/icons.*` | Apache-2.0 |
| [lv_font_conv](https://github.com/lvgl/lv_font_conv) | Tool that made `src/fonts/*.c` | MIT |

The libraries are downloaded by PlatformIO at build time and are not part of this repository. The generated font files in
`src/fonts/` contain glyph data from Roboto and Material Icons Round.

The boot logo (`tools/logo_light.png` and the arrays in `src/splash_logo.h`) was made with an AI image generator. Treat it as a
placeholder that you can replace; see `docs/development.md`.
