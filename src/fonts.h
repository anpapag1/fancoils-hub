// Bitmap fonts made with lv_font_conv (Roboto text, Material Icons Round). The exact command of each font is in the header
// comment of its file in src/fonts/; see docs/development.md.
#pragma once
#include <lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif
extern const lv_font_t font_t12, font_t13, font_t14, font_t15, font_t16, font_t18, font_t22;  // text
extern const lv_font_t font_n40, font_n48;                                                      // digits . - °
extern const lv_font_t font_i14, font_i16, font_i18, font_i20, font_i22, font_i28;             // icons
#ifdef __cplusplus
}
#endif

// Material Icons Round codepoints (UTF-8 via \u escapes)
#define IC_POWER ""
#define IC_PLUS ""
#define IC_MINUS ""
#define IC_BACK ""
#define IC_TUNE ""
#define IC_FAN ""
#define IC_FLAME ""
#define IC_SNOW ""
#define IC_AUTO ""
#define IC_LINK ""
#define IC_CLOCK ""
#define IC_ECO ""
#define IC_THERMO ""
#define IC_CHEV ""
#define IC_RADIO ""
#define IC_HOME ""
#define IC_BOLT ""
#define IC_LIGHT "\uE518"
#define IC_DARK "\uE51C"
#define IC_CHECK "\uE5CA"
#define IC_CLOSE "\uE5CD"
#define IC_REFRESH "\uE5D5"
#define IC_WIFI "\uE63E"
#define IC_LAN "\uEB2F"
#define IC_REORDER "\uE8FE"
#define IC_DRAG "\uE25D"
#define IC_COPY "\uF08A"    // only in font_i20
#define IC_DELETE "\uE872"  // only in font_i20
