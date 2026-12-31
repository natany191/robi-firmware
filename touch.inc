    static void touchpad_timer_callback(void* arg) {
        auto* board = static_cast<Spotpear_ESP32_S3_1_28_BOX*>(arg);
        if (!board || !board->cst816d_) return;
        static bool was_touched = false;
        static int64_t touch_start_time = 0;
        static int start_x = 0, start_y = 0, last_x = 0, last_y = 0;
        constexpr int64_t kTapMs = 500;
        constexpr int kSwipePixels = 45;

        board->cst816d_->UpdateTouchPoint();
        const auto point = board->cst816d_->GetTouchPoint();
        if (point.num > 0) {
            if (!was_touched) {
                was_touched = true;
                touch_start_time = esp_timer_get_time() / 1000;
                start_x = point.x;
                start_y = point.y;
            }
            last_x = point.x;
            last_y = point.y;
            return;
        }
        if (!was_touched) {
            return;
        }
        was_touched = false;
        const int64_t duration = esp_timer_get_time() / 1000 - touch_start_time;
        const int dx = last_x - start_x;
        const int dy = last_y - start_y;
        if (std::abs(dx) >= kSwipePixels || std::abs(dy) >= kSwipePixels) {
            if (std::abs(dx) > std::abs(dy)) {
                const bool left = (dx < 0) != board->flip_horizontal_.load();
                Application::GetInstance().Schedule([board, left]() { board->OnSwipeSideways(left); });
            } else {
                const bool up = (dy < 0) != board->flip_vertical_.load();
                Application::GetInstance().Schedule([board, up]() { board->OnSwipeVertical(up); });
            }
        } else if (duration < kTapMs) {
            Application::GetInstance().Schedule([board]() { board->OnTap(); });
        }
    }

    void OnTap() {
        auto& app = Application::GetInstance();
        if (app.GetDeviceState() == kDeviceStateStarting) {
            // During startup (before connected), a touch enters Wi-Fi config mode without reboot
            EnterWifiConfigMode();
            return;
        }
        power_save_timer_->WakeUp();
        if (ac_.IsOpen()) {
            ac_.TogglePower();
        } else {
            app.ToggleChatState();
        }
    }

    void OnSwipeVertical(bool up) {
        const auto state = Application::GetInstance().GetDeviceState();
        if (state != kDeviceStateIdle && state != kDeviceStateListening && state != kDeviceStateSpeaking) {
            return;
        }
        power_save_timer_->WakeUp();
        if (ac_.IsOpen()) {
            ac_.ChangeTarget(up ? 1 : -1);
            return;
        }
        auto* codec = GetAudioCodec();
        int volume = codec->output_volume() + (up ? 10 : -10);
        volume = volume < 0 ? 0 : (volume > 100 ? 100 : volume);
        codec->SetOutputVolume(volume);
        GetDisplay()->ShowNotification(volume == 0 ? std::string("מושתק") : "עוצמה " + std::to_string(volume) + "%", 2000);
    }

    void OnSwipeSideways(bool left) {
        if (Application::GetInstance().GetDeviceState() != kDeviceStateIdle) {
            return;
        }
        power_save_timer_->WakeUp();
        if (!ac_.IsOpen()) {
            if (left) {
                ac_.Open();
            }
        } else if (left) {
            ac_.NextMode();
        } else {
            ac_.Close();
        }
    }

    void InitializeRobiTouch() {
        ac_.on_update = [this](const RobiAcState& state) { display_->UpdateAc(state); };
        ac_.on_show = [this](bool show) { display_->ShowAc(show); };
        {
            Settings settings("robi", false);
            flip_vertical_ = settings.GetBool("flip_v");
            flip_horizontal_ = settings.GetBool("flip_h");
        }
        McpServer::GetInstance().AddTool(
            "self.touch.reverse_swipe",
            "Reverse the direction of touch screen swipes, only when the user says that swiping works "
            "backwards (ההחלקה הפוכה). axis: `vertical` for up and down, `horizontal` for left and right.",
            PropertyList({Property("axis", kPropertyTypeString)}),
            [this](const PropertyList& properties) -> ReturnValue {
                const auto axis = properties["axis"].value<std::string>();
                if (axis != "vertical" && axis != "horizontal") {
                    return false;
                }
                auto& flag = axis == "vertical" ? flip_vertical_ : flip_horizontal_;
                flag = !flag.load();
                Settings settings("robi", true);
                settings.SetBool(axis == "vertical" ? "flip_v" : "flip_h", flag.load());
                return true;
            });
    }
