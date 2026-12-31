
    virtual void SetStatus(const char* status) override {
        // The clock is shown below the face, so the top bar only shows other states.
        const bool is_clock = status != nullptr && strlen(status) == 5 && status[2] == ':';
        SpiLcdDisplay::SetStatus(is_clock ? "" : status);
    }

    virtual void UpdateStatusBar(bool update_all = false) override {
        SpiLcdDisplay::UpdateStatusBar(update_all);
        int level = 0;
        bool charging = false;
        bool discharging = false;
        bool has_battery = kShowBattery && Board::GetInstance().GetBatteryLevel(level, charging, discharging);
        has_battery = has_battery && (level > 0 || charging);
        const time_t now = time(nullptr);
        struct tm local = {};
        localtime_r(&now, &local);
        DisplayLockGuard lock(this);
        info_.Update(local, has_battery, level, charging);
    }

    void ShowAc(bool show) {
        DisplayLockGuard lock(this);
        auto* theme = static_cast<LvglTheme*>(current_theme_);
        if (show && theme != nullptr && theme->text_font() != nullptr) {
            ac_page_.SetFont(theme->text_font()->font());
        }
        ac_page_.Show(show);
    }

    void UpdateAc(const RobiAcState& state) {
        DisplayLockGuard lock(this);
        ac_page_.Update(state);
    }

private:
    static constexpr bool kShowBattery = true;
    RobiInfo info_;
    RobiAcPage ac_page_;
