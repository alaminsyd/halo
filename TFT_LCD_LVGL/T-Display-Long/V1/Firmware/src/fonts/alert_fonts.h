#pragma once

#include <lvgl.h>

// Alert overlay fonts: Latin (+ common punctuation) in three styles and
// three sizes, each with a matching monochrome emoji fallback generated
// from Noto Emoji. Generated with lv_font_conv, see src/fonts/.
#if LVGL_VERSION_MAJOR == 8
#define AF_CONST
#else
#define AF_CONST const
#endif

extern "C" {
extern AF_CONST lv_font_t alert_f_std14;
extern AF_CONST lv_font_t alert_f_std18;
extern AF_CONST lv_font_t alert_f_std28;
extern AF_CONST lv_font_t alert_f_bold14;
extern AF_CONST lv_font_t alert_f_bold18;
extern AF_CONST lv_font_t alert_f_bold28;
extern AF_CONST lv_font_t alert_f_serif14;
extern AF_CONST lv_font_t alert_f_serif18;
extern AF_CONST lv_font_t alert_f_serif28;
extern AF_CONST lv_font_t alert_f_mono14;
extern AF_CONST lv_font_t alert_f_mono18;
extern AF_CONST lv_font_t alert_f_mono28;
extern AF_CONST lv_font_t alert_f_emoji14;
extern AF_CONST lv_font_t alert_f_emoji18;
extern AF_CONST lv_font_t alert_f_emoji28;
}
