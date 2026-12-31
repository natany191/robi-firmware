#pragma once

#include <cJSON.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <cstdio>
#include <functional>
#include <mutex>
#include <string>

#include "application.h"
#include "board.h"
#include "robi_ac.h"
#include "settings.h"

// Drives the air conditioner page. The touch methods run in the main task; a
// short-lived worker talks to the small server on the home Raspberry Pi.
class RobiAcControl {
public:
    // Both callbacks take the display lock themselves.
    std::function<void(const RobiAcState&)> on_update;
    std::function<void(bool)> on_show;

    bool IsOpen() {
        std::lock_guard<std::mutex> lock(mutex_);
        return open_;
    }

    void Open() {
        bool start = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (key_.empty()) {
                LoadKey();
            }
            open_ = true;
            refresh_ = true;
            state_ = RobiAcState{};
            ClearWish();
            last_touch_us_ = esp_timer_get_time();
            start = !running_;
            running_ = true;
        }
        on_update(RobiAcState{});
        on_show(true);
        if (start && xTaskCreate([](void* arg) { static_cast<RobiAcControl*>(arg)->Worker(); },
                                 "robi_ac", 6144, this, 1, nullptr) != pdPASS) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                running_ = false;
            }
            Close();
        }
    }

    void Close() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            open_ = false;
        }
        on_show(false);
    }

    void ChangeTarget(int step) {
        Edit([this, step]() {
            if (state_.mode == "fan" || state_.mode == "auto") {
                return false;
            }
            state_.target = std::clamp(state_.target + step, 16, 30);
            target_changed_ = true;
            return state_.on;
        });
    }

    void NextMode() {
        Edit([this]() {
            state_.mode = state_.mode == "heat" ? "cool" : state_.mode == "cool" ? "fan" : "heat";
            mode_changed_ = true;
            return state_.on;
        });
    }

    void TogglePower() {
        Edit([this]() {
            state_.on = !state_.on;
            power_changed_ = true;
            return true;
        });
    }

private:
    static constexpr const char* kUrl = "http://10.100.102.21:8787/ac";
    static constexpr const char* kTag = "RobiAc";
    std::mutex mutex_;
    RobiAcState state_;
    std::string key_;
    bool open_ = false;
    bool running_ = false;
    bool refresh_ = false;
    bool send_ = false;
    bool power_changed_ = false;
    bool mode_changed_ = false;
    bool target_changed_ = false;
    int64_t last_touch_us_ = 0;

    // mutex_ must be held.
    void ClearWish() { send_ = power_changed_ = mode_changed_ = target_changed_ = false; }

    // mutex_ must be held.
    void LoadKey() {
        Settings settings("robi", true);
        key_ = settings.GetString("panel_key");
        if (key_.size() != 32) {
            key_.clear();
            char part[9];
            for (int i = 0; i < 4; ++i) {
                snprintf(part, sizeof(part), "%08x", static_cast<unsigned>(esp_random()));
                key_ += part;
            }
            settings.SetString("panel_key", key_);
        }
    }

    void Edit(const std::function<bool()>& change) {
        RobiAcState copy;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            last_touch_us_ = esp_timer_get_time();
            if (!open_ || !state_.loaded || !state_.error.empty()) {
                return;
            }
            // While it is off, a new temperature or mode waits until it is turned on.
            send_ = change() || send_;
            copy = state_;
        }
        on_update(copy);
    }

    void Worker() {
        int64_t last_fetch_us = 0;
        while (true) {
            std::string body;
            bool fetch = false;
            bool expired = false;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (!open_) {
                    running_ = false;
                    break;
                }
                const int64_t now = esp_timer_get_time();
                expired = now - last_touch_us_ > 25 * 1000000LL;
                if (send_ && now - last_touch_us_ > 900 * 1000LL) {
                    body = TakeWish();
                } else if (!send_ && (refresh_ || now - last_fetch_us > 10 * 1000000LL)) {
                    refresh_ = false;
                    fetch = true;
                }
            }
            if (expired || Application::GetInstance().GetDeviceState() != kDeviceStateIdle) {
                Application::GetInstance().Schedule([this]() { Close(); });
                vTaskDelay(pdMS_TO_TICKS(500));
                continue;
            }
            if (!body.empty() || fetch) {
                Exchange(body);
                last_fetch_us = esp_timer_get_time();
            }
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        vTaskDelete(nullptr);
    }

    // mutex_ must be held.
    std::string TakeWish() {
        std::string body;
        if (!state_.on) {
            body = "{\"power\":\"off\"}";
        } else {
            body = "{\"power\":\"";
            body += power_changed_ ? "on\"" : "\"";
            if (mode_changed_) {
                body += ",\"mode\":\"" + state_.mode + "\"";
            }
            if (target_changed_ && state_.mode != "fan" && state_.mode != "auto") {
                body += ",\"target\":" + std::to_string(state_.target);
            }
            body += "}";
        }
        ClearWish();
        return body;
    }

    void Exchange(const std::string& body) {
        RobiAcState fresh;
        std::string error = "אין חיבור";
        auto http = Board::GetInstance().GetNetwork()->CreateHttp(0);
        http->SetTimeout(8000);
        http->SetHeader("X-Robot-Key", key_);
        if (!body.empty()) {
            http->SetHeader("Content-Type", "application/json");
            http->SetContent(std::string(body));
        }
        if (http->Open(body.empty() ? "GET" : "POST", kUrl)) {
            const auto status = http->GetStatusCode();
            if (status && *status == 200) {
                const std::string text = http->ReadAll();
                cJSON* root = cJSON_ParseWithLength(text.data(), text.size());
                if (cJSON_IsTrue(cJSON_GetObjectItem(root, "ok"))) {
                    const cJSON* mode = cJSON_GetObjectItem(root, "mode");
                    const cJSON* target = cJSON_GetObjectItem(root, "target");
                    const cJSON* room = cJSON_GetObjectItem(root, "room");
                    fresh.loaded = true;
                    fresh.on = cJSON_IsTrue(cJSON_GetObjectItem(root, "on"));
                    fresh.mode = cJSON_IsString(mode) ? mode->valuestring : "";
                    fresh.target = cJSON_IsNumber(target) ? target->valueint : 0;
                    fresh.room_tenths = cJSON_IsNumber(room) ? room->valueint : 0;
                    error.clear();
                } else {
                    error = "המזגן לא זמין";
                }
                cJSON_Delete(root);
            } else if (status && *status == 403) {
                error = "הרובוט לא מורשה";
            }
            http->Close();
        }
        ESP_LOGI(kTag, "%s %s", body.empty() ? "status" : body.c_str(), error.empty() ? "ok" : "failed");

        RobiAcState copy;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!open_) {
                return;
            }
            if (!error.empty()) {
                state_.error = error;
                state_.loaded = false;
                ClearWish();
            } else {
                // Keep what the user changed while the request was on its way.
                if (!power_changed_) {
                    state_.on = fresh.on;
                }
                if (!mode_changed_ && !fresh.mode.empty()) {
                    state_.mode = fresh.mode;
                }
                if (!target_changed_ && fresh.target != 0) {
                    state_.target = fresh.target;
                }
                state_.room_tenths = fresh.room_tenths;
                state_.loaded = true;
                state_.error.clear();
            }
            copy = state_;
        }
        on_update(copy);
    }
};
