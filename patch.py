"""Add Robi's clock, faces and wake phrase to a xiaozhi-esp32 v2.8.1 checkout."""
import json, shutil, sys
from pathlib import Path

here = Path(__file__).resolve().parent
src = Path(sys.argv[1])
board = src / "main/boards/spotpear/sp-esp32-s3-1.28-box"


def replace_once(path, old, new):
    text = path.read_text(encoding="utf-8")
    if text.count(old) != 1:
        sys.exit(f"Unexpected source in {path}")
    path.write_text(text.replace(old, new), encoding="utf-8")


for item in (here / "board").iterdir():
    shutil.copy(item, board)
shutil.copy(here / "robi_assets.bin", src / "main")
shutil.copy(here / "wake_defaults.json", board)

code = board / "sp-esp32-s3-1.28-box.cc"
replace_once(code, '#include "power_manager.h"\n',
             '#include "power_manager.h"\n#include "robi_info.h"\n#include "robi_ac_control.h"\n#include "lvgl_theme.h"\n#include "mcp_server.h"\n#include <atomic>\n#include <cstdlib>\n#include <cstring>\n#include <ctime>\n')
pad = "        lv_obj_set_style_pad_right(status_bar_, LV_HOR_RES * 0.33, 0);\n"
replace_once(code, pad + "    }\n",
             pad + "        lv_obj_add_flag(battery_label_, LV_OBJ_FLAG_HIDDEN);\n"
             "        info_.Create(lv_screen_active());\n        ac_page_.Create(lv_screen_active(), &font_noto_sans_basic_16_4);\n    }\n"
             + (here / "overrides.inc").read_text(encoding="utf-8"))

# Swipes: up and down change the robot's volume, left opens the air conditioner.
text = code.read_text(encoding="utf-8")
start = text.index("    static void touchpad_timer_callback(void* arg) {")
end = text.index("    void InitializeCst816DTouchPad() {")
code.write_text(text[:start] + (here / "touch.inc").read_text(encoding="utf-8") + "\n" + text[end:], encoding="utf-8")
replace_once(code, "        InitializePowerSaveTimer();\n        InitializePowerManager();\n    }\n",
             "        InitializePowerSaveTimer();\n        InitializePowerManager();\n        InitializeRobiTouch();\n    }\n")
replace_once(code, "    Display* display_ = nullptr;\n",
             "    CustomLcdDisplay* display_ = nullptr;\n    RobiAcControl ac_;\n"
             "    std::atomic<bool> flip_vertical_{false};\n    std::atomic<bool> flip_horizontal_{false};\n")

replace_once(src / "main/CMakeLists.txt", '    set(BOARD_DIR "spotpear/sp-esp32-s3-1.28-box")\n',
             '    set(BOARD_DIR "spotpear/sp-esp32-s3-1.28-box")\n'
             '    set(XIAOZHI_WAKE_DEFAULTS_FILE "${CMAKE_CURRENT_SOURCE_DIR}/boards/${BOARD_DIR}/wake_defaults.json")\n')

# Wake settings saved earlier on the robot would replace the phrase packed here.
replace_once(src / "main/audio/wake_words/xiaozhi_wake.cc", "    ApplyNvsWakeOverrides(out);\n", "    (void)&ApplyNvsWakeOverrides;\n")

# Collect about 0.4 s of speech before playing, so short network stalls are not heard.
header = src / "main/audio/audio_service.h"
replace_once(header, "#define MAX_DECODE_PACKETS_IN_QUEUE (1200 / OPUS_FRAME_DURATION_MS)\n",
             "#define MAX_DECODE_PACKETS_IN_QUEUE (2400 / OPUS_FRAME_DURATION_MS)\n"
             "#define PLAYOUT_BUFFER_MS 420\n")
replace_once(header, "    bool decode_in_flight_ = false;\n", """    bool decode_in_flight_ = false;
    int64_t playout_hold_until_us_ = 0;
    // audio_queue_mutex_ must be held.
    bool PlayoutHeldLocked() const {
        return esp_timer_get_time() < playout_hold_until_us_;
    }
""")
service = src / "main/audio/audio_service.cc"
replace_once(service, """        audio_queue_cv_.wait(lock, [this]() {
            return service_stopped_.load() || !audio_encode_queue_.empty() ||
                   (!audio_decode_queue_.empty() &&
                    audio_playback_queue_.size() < MAX_PLAYBACK_TASKS_IN_QUEUE);
        });
""", """        auto has_work = [this]() {
            return service_stopped_.load() || !audio_encode_queue_.empty() ||
                   (!audio_decode_queue_.empty() && !PlayoutHeldLocked() &&
                    audio_playback_queue_.size() < MAX_PLAYBACK_TASKS_IN_QUEUE);
        };
        while (!has_work()) {
            if (!audio_decode_queue_.empty() && PlayoutHeldLocked()) {
                audio_queue_cv_.wait_for(lock, std::chrono::milliseconds(20));
            } else {
                audio_queue_cv_.wait(lock);
            }
        }
""")
replace_once(service, """        if (!audio_decode_queue_.empty() &&
            audio_playback_queue_.size() < MAX_PLAYBACK_TASKS_IN_QUEUE) {
""", """        if (!audio_decode_queue_.empty() && !PlayoutHeldLocked() &&
            audio_playback_queue_.size() < MAX_PLAYBACK_TASKS_IN_QUEUE) {
""")
replace_once(service, """    playback_drained_notified_ = false;
    audio_decode_queue_.push_back(std::move(packet));
""", """    playback_drained_notified_ = false;
    if (audio_decode_queue_.empty() && audio_playback_queue_.empty() && !decode_in_flight_) {
        playout_hold_until_us_ = esp_timer_get_time() + PLAYOUT_BUFFER_MS * 1000;
    }
    audio_decode_queue_.push_back(std::move(packet));
    if (audio_decode_queue_.size() >= PLAYOUT_BUFFER_MS / OPUS_FRAME_DURATION_MS) {
        playout_hold_until_us_ = 0;
    }
""")

# UDP audio often arrives with neighbours swapped. Wait for up to three packets
# instead of discarding the late one, which is heard as a cut in the speech.
mqtt = src / "main/protocols/mqtt_protocol.cc"
replace_once(mqtt, "    udp->OnMessage([this, generation, probe](const std::string& data) {\n",
             "    auto early = std::make_shared<std::map<uint32_t, std::unique_ptr<AudioStreamPacket>>>();\n"
             "    udp->OnMessage([this, generation, probe, early](const std::string& data) {\n")
replace_once(mqtt, """            remote_sequence_ = sequence;
        }
        last_incoming_time_ = std::chrono::steady_clock::now();
        if (on_incoming_audio_ != nullptr) {
            on_incoming_audio_(std::move(packet));
        }
""", """            early->insert_or_assign(sequence, std::move(packet));
        }
        last_incoming_time_ = std::chrono::steady_clock::now();
        // Only the UDP receive task uses this map, and each channel has its own.
        constexpr size_t kMaxEarlyPackets = 3;
        while (!early->empty()) {
            auto next = early->begin();
            {
                std::lock_guard<std::mutex> lock(channel_mutex_);
                if (generation != channel_generation_) {
                    return;
                }
                if (next->first != remote_sequence_ + 1) {
                    if (early->size() <= kMaxEarlyPackets) {
                        break;
                    }
                    ESP_LOGW(TAG, "Audio packet lost before sequence %lu", next->first);
                }
                remote_sequence_ = next->first;
            }
            auto ready = std::move(next->second);
            early->erase(next);
            if (on_incoming_audio_ != nullptr) {
                on_incoming_audio_(std::move(ready));
            }
        }
""")
replace_once(mqtt, """            if (sequence != remote_sequence_ + 1) {
                ESP_LOGW(TAG, "Received audio packet with wrong sequence: %lu, expected: %lu",
                         sequence, remote_sequence_ + 1);
            }
""", """            if (sequence != remote_sequence_ + 1) {
                ESP_LOGD(TAG, "Audio packet %lu arrived early", sequence);
            }
""")

# Let the assistant end the conversation once the user needs nothing else.
app_h = src / "main/application.h"
app = src / "main/application.cc"
replace_once(app_h, "    void AbortSpeaking(AbortReason reason);\n",
             "    void AbortSpeaking(AbortReason reason);\n    void EndConversationAfterReply();\n")
replace_once(app_h, "    bool aborted_ = false;\n", """    bool aborted_ = false;
    bool end_requested_ = false;
    bool end_reply_started_ = false;
    int64_t end_deadline_us_ = 0;
    void CheckEndConversation();
""")
replace_once(app, "void Application::AbortSpeaking(AbortReason reason) {\n", """void Application::EndConversationAfterReply() {
    Schedule([this]() {
        end_requested_ = true;
        end_reply_started_ = GetDeviceState() == kDeviceStateSpeaking;
        end_deadline_us_ = esp_timer_get_time() + 8 * 1000000LL;
    });
}

// Runs every second in the main task. Lets the goodbye finish, then hangs up.
void Application::CheckEndConversation() {
    if (!end_requested_) {
        return;
    }
    const auto state = GetDeviceState();
    if (state == kDeviceStateSpeaking) {
        end_reply_started_ = true;
    } else if (state == kDeviceStateListening) {
        if (audio_service_.IsPlaybackIdle() &&
            (end_reply_started_ || esp_timer_get_time() > end_deadline_us_)) {
            end_requested_ = false;
            ESP_LOGI(TAG, "Ending the conversation");
            protocol_->CloseAudioChannel();
        }
    } else {
        end_requested_ = false;
    }
}

void Application::AbortSpeaking(AbortReason reason) {
""")
replace_once(app, "            display->UpdateStatusBar();\n\n            // Print debug info every 10 seconds\n",
             "            display->UpdateStatusBar();\n            CheckEndConversation();\n\n            // Print debug info every 10 seconds\n")
tools = src / "main/mcp_tools.cc"
replace_once(tools, """    AddTool("self.audio_speaker.set_volume",
            "Set the volume of the audio speaker. If""", """    AddTool("self.end_conversation",
            "End the conversation and stop listening until the wake word is said again. Call it as "
            "soon as the user says that nothing else is needed or says goodbye (for example: לא, "
            "זהו, לא תודה, ביי), and say only a very short goodbye.",
            PropertyList(), [](const PropertyList& properties) -> ReturnValue {
                Application::GetInstance().EndConversationAfterReply();
                return true;
            });

    AddTool("self.audio_speaker.set_volume",
            "Set the volume of the robot's own speaker, only when the user asks the robot itself to "
            "speak louder or quieter. Never use it for the TV, music or a show. If""")

# Run the trained Jarvis model next to XiaozhiWake: either one wakes the robot.
replace_once(src / "scripts/build_default_assets.py", """    previous_models = index.pop("srmodels", None)
""", """    previous_models = None  # robi_assets.bin already holds the Jarvis model
""")
replace_once(src / "scripts/build_default_assets.py", """    files.pop("srmodels.bin", None)
    index.pop("multinet_model", None)
""", """    index.pop("multinet_model", None)
""")
afe = src / "main/audio/engines/afe_audio_engine.cc"
replace_once(afe, "    afe_config->wakenet_init = wake_detector_ == WakeDetector::kEspWakeNet;\n",
             "    const bool use_wakenet = wake_detector_ == WakeDetector::kEspWakeNet ||\n"
             "                             (wake_detector_ == WakeDetector::kXiaozhiWake && wakenet_model_name != nullptr);\n"
             "    afe_config->wakenet_init = use_wakenet;\n")
replace_once(afe, "    if (wake_detector_ == WakeDetector::kEspWakeNet && models_ != nullptr) {\n",
             "    if (use_wakenet && models_ != nullptr) {\n")
replace_once(afe, """    if (wake_detector_ == WakeDetector::kEspWakeNet) {
        afe_iface_->disable_wakenet(afe_data_);
    }
    afe_iface_->print_pipeline""", """    if (use_wakenet) {
        // A little more sensitive than the model's default of 0.63.
        const int applied = afe_iface_->set_wakenet_threshold(afe_data_, 1, 0.55f);
        ESP_LOGI(TAG, "WakeNet %s next to the main detector, threshold set: %d", wakenet_model_name, applied);
        afe_iface_->disable_wakenet(afe_data_);
    }
    afe_iface_->print_pipeline""")
replace_once(afe, """    if (wake_detector_ == WakeDetector::kEspWakeNet) {
        if (bits & kWakeWordEnabled) {""", """    if (wake_detector_ == WakeDetector::kEspWakeNet ||
        (wake_detector_ == WakeDetector::kXiaozhiWake && !wake_words_.empty())) {
        if (bits & kWakeWordEnabled) {""")
replace_once(afe, """        xiaozhi_wake_->FeedMono(result->data, result->data_size / sizeof(int16_t));
        return;
    }
""", """        xiaozhi_wake_->FeedMono(result->data, result->data_size / sizeof(int16_t));
        if (result->wakeup_state != WAKENET_DETECTED || wake_words_.empty() ||
            (xEventGroupGetBits(event_group_) & kWakeWordEnabled) == 0) {
            return;
        }
        ESP_LOGI(TAG, "Detected by WakeNet: %s", wake_words_[0].c_str());
        xiaozhi_wake_->Stop();
        last_detected_wake_word_ = wake_words_[0];
        xEventGroupClearBits(event_group_, kWakeWordEnabled);
        UpdateActiveState();
        if (wake_word_detected_callback_) {
            wake_word_detected_callback_(last_detected_wake_word_);
        }
        return;
    }
""")

path = board / "config.json"
config = json.loads(path.read_text(encoding="utf-8"))
config["builds"][0]["sdkconfig_append"] += [
    "CONFIG_LV_USE_BIDI=y",
    "CONFIG_LV_USE_ARC=y",
    "CONFIG_FLASH_CUSTOM_ASSETS=y",
    'CONFIG_CUSTOM_ASSETS_FILE="robi_assets.bin"',
]
path.write_text(json.dumps(config, indent=4) + "\n", encoding="utf-8")
print("patched")
