#pragma once

#include <lvgl.h>

#include <cstdio>
#include <string>

LV_FONT_DECLARE(font_robi_temp);

struct RobiAcState {
    bool loaded = false;
    bool on = false;
    std::string mode;  // cool, heat, fan, dry, auto; empty = unknown (it is off)
    int target = 24;
    int room_tenths = 0;  // 0 = unknown
    std::string error;
};

// Full-screen air conditioner page. LVGL must be locked by the caller.
class RobiAcPage {
public:
    void Create(lv_obj_t* screen, const lv_font_t* font) {
        page_ = lv_obj_create(screen);
        lv_obj_remove_style_all(page_);
        lv_obj_set_size(page_, 240, 240);
        lv_obj_center(page_);
        lv_obj_set_style_bg_color(page_, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(page_, LV_OPA_COVER, 0);
        lv_obj_remove_flag(page_, LV_OBJ_FLAG_SCROLLABLE);

        arc_ = lv_arc_create(page_);
        lv_obj_set_size(arc_, 228, 228);
        lv_obj_center(arc_);
        lv_arc_set_rotation(arc_, 135);
        lv_arc_set_bg_angles(arc_, 0, 270);
        lv_arc_set_range(arc_, 16, 30);
        lv_obj_remove_style(arc_, nullptr, LV_PART_KNOB);
        lv_obj_remove_flag(arc_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_arc_width(arc_, 9, LV_PART_MAIN);
        lv_obj_set_style_arc_width(arc_, 9, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(arc_, lv_color_hex(0x1C2A33), LV_PART_MAIN);

        room_ = Label(font, 0x9FC4D6);
        target_ = Label(&font_robi_temp, 0xFFFFFF);
        mode_ = Label(font, 0xFFFFFF);
        hint_ = Label(font, 0x6F8996);
        lv_obj_add_flag(page_, LV_OBJ_FLAG_HIDDEN);
    }

    void SetFont(const lv_font_t* font) {
        for (lv_obj_t* label : {room_, mode_, hint_}) {
            lv_obj_set_style_text_font(label, font, 0);
        }
    }

    bool visible() const { return page_ != nullptr && !lv_obj_has_flag(page_, LV_OBJ_FLAG_HIDDEN); }

    void Show(bool show) {
        if (page_ != nullptr) {
            lv_obj_set_flag(page_, LV_OBJ_FLAG_HIDDEN, !show);
            if (show) {
                lv_obj_move_foreground(page_);
            }
        }
    }

    void Update(const RobiAcState& s) {
        if (page_ == nullptr) {
            return;
        }
        char text[64];
        if (!s.loaded || !s.error.empty()) {
            lv_label_set_text(room_, "מזגן");
            lv_label_set_text(target_, "--");
            lv_label_set_text(mode_, s.error.empty() ? "טוען..." : s.error.c_str());
            lv_label_set_text(hint_, "");
            lv_obj_set_style_text_color(target_, lv_color_hex(0x5A6B75), 0);
            lv_obj_set_style_text_color(mode_, lv_color_hex(s.error.empty() ? 0x9FC4D6 : 0xFF8A7A), 0);
            lv_arc_set_value(arc_, 16);
        } else {
            const uint32_t color = !s.on ? 0x5A6B75 : s.mode == "heat" ? 0xFF8A3D : s.mode == "cool" ? 0x46CDFF : 0x7BE0A5;
            const char* mode = s.mode == "heat" ? "חימום" : s.mode == "cool" ? "קירור" : s.mode == "dry" ? "ייבוש"
                               : s.mode == "fan" ? "מאוורר" : s.mode == "auto" ? "אוטומטי" : "";
            const bool has_target = s.mode != "auto" && s.mode != "fan";
            if (s.room_tenths != 0) {
                snprintf(text, sizeof(text), "בבית %d.%d", s.room_tenths / 10, s.room_tenths % 10);
            } else {
                snprintf(text, sizeof(text), "מזגן");
            }
            lv_label_set_text(room_, text);
            if (has_target) {
                snprintf(text, sizeof(text), "%d°", s.target);
            } else {
                snprintf(text, sizeof(text), "--");
            }
            lv_label_set_text(target_, text);
            if (s.on) {
                snprintf(text, sizeof(text), "%s", mode[0] != '\0' ? mode : "דולק");
            } else if (mode[0] == '\0') {
                snprintf(text, sizeof(text), "כבוי");
            } else {
                snprintf(text, sizeof(text), "כבוי (%s)", mode);
            }
            lv_label_set_text(mode_, text);
            lv_label_set_text(hint_, s.on ? "נגיעה לכיבוי" : "נגיעה להדלקה");
            lv_obj_set_style_text_color(target_, lv_color_hex(s.on ? 0xFFFFFF : 0x8A9AA3), 0);
            lv_obj_set_style_text_color(mode_, lv_color_hex(color), 0);
            lv_obj_set_style_arc_color(arc_, lv_color_hex(color), LV_PART_INDICATOR);
            lv_arc_set_value(arc_, has_target ? s.target : 16);
        }
        lv_obj_align(room_, LV_ALIGN_TOP_MID, 0, 42);
        // The degree sign hangs to the right, so nudge the digits to look centered.
        lv_obj_align(target_, LV_ALIGN_CENTER, s.loaded && s.error.empty() ? 6 : 0, -8);
        lv_obj_align(mode_, LV_ALIGN_CENTER, 0, 46);
        lv_obj_align(hint_, LV_ALIGN_BOTTOM_MID, 0, -22);
    }

private:
    lv_obj_t* page_ = nullptr;
    lv_obj_t* arc_ = nullptr;
    lv_obj_t* room_ = nullptr;
    lv_obj_t* target_ = nullptr;
    lv_obj_t* mode_ = nullptr;
    lv_obj_t* hint_ = nullptr;

    lv_obj_t* Label(const lv_font_t* font, uint32_t color) {
        lv_obj_t* label = lv_label_create(page_);
        lv_obj_set_style_text_font(label, font, 0);
        lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
        lv_label_set_text(label, "");
        return label;
    }
};
