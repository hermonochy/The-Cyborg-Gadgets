#pragma once

#include <lvgl.h>

LV_FONT_DECLARE(cyborg_text_13)
LV_FONT_DECLARE(cyborg_text_20)
LV_FONT_DECLARE(cyborg_text_26)
LV_FONT_DECLARE(cyborg_text_32)
LV_FONT_DECLARE(cyborg_display_30)
LV_FONT_DECLARE(cyborg_display_44)
LV_FONT_DECLARE(cyborg_display_64)
LV_FONT_DECLARE(cyborg_clock_118)
LV_FONT_DECLARE(cyborg_mono_18)
LV_FONT_DECLARE(cyborg_mono_23)
LV_FONT_DECLARE(cyborg_mono_29)
LV_FONT_DECLARE(cyborg_icons_24)
LV_FONT_DECLARE(cyborg_icons_32)
LV_FONT_DECLARE(cyborg_icons_40)
LV_FONT_DECLARE(cyborg_icons_48)

// The panel has about 315 pixels per inch, so 20 px is the smallest size that reads comfortably on a wrist.
namespace cyborg::fonts {

inline const lv_font_t* const tiny = &cyborg_text_13;  // Only for games that draw at half the resolution.
inline const lv_font_t* const caption = &cyborg_text_20;
inline const lv_font_t* const body = &cyborg_text_26;
inline const lv_font_t* const title = &cyborg_text_32;
inline const lv_font_t* const numberSmall = &cyborg_display_30;  // ASCII, ° and − only.
inline const lv_font_t* const number = &cyborg_display_44;
inline const lv_font_t* const numberLarge = &cyborg_display_64;
inline const lv_font_t* const clock = &cyborg_clock_118;  // Digits and colon only.
inline const lv_font_t* const monoSmall = &cyborg_mono_18;
inline const lv_font_t* const mono = &cyborg_mono_23;
inline const lv_font_t* const monoLarge = &cyborg_mono_29;
inline const lv_font_t* const iconSmall = &cyborg_icons_24;
inline const lv_font_t* const icon = &cyborg_icons_32;
inline const lv_font_t* const iconMedium = &cyborg_icons_40;  // Navigation and playback symbols only.
inline const lv_font_t* const iconLarge = &cyborg_icons_48;

}  // namespace cyborg::fonts
