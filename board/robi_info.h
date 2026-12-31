#pragma once

#include <lvgl.h>

#include <cstdio>
#include <ctime>

LV_FONT_DECLARE(font_robi_clock);
LV_FONT_DECLARE(font_robi_info);

// Clock, date and battery below the face. LVGL must be locked by the caller.
class RobiInfo {
public:
    void Create(lv_obj_t* screen) {
        clock_ = Label(screen, &font_robi_clock, 0xEAF6FF);
        date_ = Label(screen, &font_robi_info, 0x9FC4D6);
        percent_ = Label(screen, &font_robi_info, 0xEAF6FF);
        lv_obj_set_style_base_dir(date_, LV_BASE_DIR_RTL, 0);
        frame_ = Box(screen, 24, 12, 3);
        lv_obj_set_style_border_width(frame_, 2, 0);
        lv_obj_set_style_border_color(frame_, lv_color_hex(0x9FC4D6), 0);
        tip_ = Box(screen, 2, 6, 1);
        lv_obj_set_style_bg_opa(tip_, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(tip_, lv_color_hex(0x9FC4D6), 0);
        fill_ = Box(screen, 1, 6, 1);
        lv_obj_set_style_bg_opa(fill_, LV_OPA_COVER, 0);
    }

    void Update(const struct tm& now, bool has_battery, int level, bool charging) {
        if (clock_ == nullptr) {
            return;
        }
        static const char* const kDays[] = {"ראשון", "שני", "שלישי", "רביעי", "חמישי", "שישי", "שבת"};
        char text[48];
        const bool time_ready = now.tm_year >= 2025 - 1900 && now.tm_wday >= 0 && now.tm_wday < 7;
        if (time_ready) {
            snprintf(text, sizeof(text), "%02d:%02d", now.tm_hour % 100, now.tm_min % 100);
        } else {
            snprintf(text, sizeof(text), "--:--");
        }
        Set(clock_, text);
        if (time_ready) {
            snprintf(text, sizeof(text), "%s%s %d.%d", now.tm_wday == 6 ? "" : "יום ", kDays[now.tm_wday],
                     now.tm_mday % 100, (now.tm_mon + 1) % 100);
        } else {
            text[0] = '\0';
        }
        Set(date_, text);
        level = level < 0 ? 0 : (level > 100 ? 100 : level);
        snprintf(text, sizeof(text), "%d%%", level);
        Set(percent_, has_battery ? text : "");
        lv_obj_t* const parts[] = {frame_, tip_, fill_};
        for (lv_obj_t* part : parts) {
            lv_obj_set_flag(part, LV_OBJ_FLAG_HIDDEN, !has_battery);
        }
        const uint32_t color = charging ? 0x4DF08A : (level <= 20 ? 0xFF6B5E : 0x46CDFF);
        lv_obj_set_width(fill_, 1 + level * 17 / 100);
        lv_obj_set_style_bg_color(fill_, lv_color_hex(color), 0);
        const int shift = has_battery ? 23 : 0;
        lv_obj_align(clock_, LV_ALIGN_TOP_MID, -shift, 171);
        lv_obj_align(date_, LV_ALIGN_TOP_MID, 0, 205);
        lv_obj_set_pos(frame_, 146, 176);
        lv_obj_set_pos(tip_, 171, 179);
        lv_obj_set_pos(fill_, 149, 179);
        lv_obj_align(percent_, LV_ALIGN_TOP_MID, 39, 188);
    }

private:
    lv_obj_t* clock_ = nullptr;
    lv_obj_t* date_ = nullptr;
    lv_obj_t* percent_ = nullptr;
    lv_obj_t* frame_ = nullptr;
    lv_obj_t* tip_ = nullptr;
    lv_obj_t* fill_ = nullptr;

    static lv_obj_t* Label(lv_obj_t* parent, const lv_font_t* font, uint32_t color) {
        lv_obj_t* label = lv_label_create(parent);
        lv_obj_set_style_text_font(label, font, 0);
        lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
        lv_label_set_text(label, "");
        return label;
    }

    static lv_obj_t* Box(lv_obj_t* parent, int width, int height, int radius) {
        lv_obj_t* box = lv_obj_create(parent);
        lv_obj_remove_style_all(box);
        lv_obj_set_size(box, width, height);
        lv_obj_set_style_radius(box, radius, 0);
        return box;
    }

    static void Set(lv_obj_t* label, const char* text) {
        if (lv_strcmp(lv_label_get_text(label), text) != 0) {
            lv_label_set_text(label, text);
        }
    }
};
