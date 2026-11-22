#include "IMShared.h"
#include "SKSEMenuFramework.h"
#include "RE/I/ID.h"
#include "SKSE/API.h"
#include "SKSE/Events.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cctype>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_set>
#include <vector>

#include <spdlog/spdlog.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <nlohmann/json.hpp>

using namespace std::literals;


namespace TMS::IM {
bool SendRestoreControlEvent()
    {
        auto* source = SKSE::GetModCallbackEventSource();
        if (!source) {
            spdlog::warn("Restore Player Control failed: ModCallbackEvent source unavailable");
            return false;
        }

        SKSE::ModCallbackEvent event{
            RE::BSFixedString("TMS_IM_RestoreControl"),
            RE::BSFixedString(""),
            0.0f,
            nullptr
        };
        source->SendEvent(&event);
        spdlog::info("Restore Player Control event sent");
        return true;
    }
namespace Menu
    {
        std::atomic_bool gRegistered{ false };

        void __stdcall RenderGeneral()
        {
            ImGuiMCP::Text("Post-Scene Aftercare for OStim");
            ImGuiMCP::TextWrapped("Post-OStim aftermath branches. Settings are saved to TMS_ImmersiveAftermath.ini.");
            ImGuiMCP::Spacing();

            bool master = Settings::gEnableIM.load();
            if (ImGuiMCP::Checkbox("Enable Immersive Aftermath", &master)) {
                Settings::gEnableIM.store(master);
                Settings::WriteBool(Settings::kGeneral, L"EnableIM", master);
            }
            ImGuiMCP::TextDisabled("Applies to the next player OStim scene; current aftercare continues.");
            ImGuiMCP::Spacing();

            bool sleep = Settings::gEnableSleepBranch.load();
            if (ImGuiMCP::Checkbox("Enable Sleep Branch", &sleep)) {
                Settings::gEnableSleepBranch.store(sleep);
                Settings::WriteBool(Settings::kGeneral, L"EnableSleepBranch", sleep);
            }

            bool aiBed = Settings::gUseAISleepBed.load();
            if (ImGuiMCP::Checkbox("Use AI Bed Sleep", &aiBed)) {
                Settings::gUseAISleepBed.store(aiBed);
                Settings::WriteBool(Settings::kGeneral, L"UseAISleepBed", aiBed);
            }

            bool redress = Settings::gEnableAnimatedRedress.load();
            if (ImGuiMCP::Checkbox("Player Animated Redress", &redress)) {
                Settings::gEnableAnimatedRedress.store(redress);
                Settings::WriteBool(Settings::kGeneral, L"EnableAnimatedRedress", redress);
            }

            bool debug = Settings::gDebugLogging.load();
            if (ImGuiMCP::Checkbox("Debug Logging", &debug)) {
                Settings::gDebugLogging.store(debug);
                Settings::WriteBool(Settings::kGeneral, L"EnableDebugLogging", debug);
                ApplyLogLevel(debug);
                spdlog::info("Debug logging {}", debug ? "enabled" : "disabled");
            }

            ImGuiMCP::Spacing();
            if (ImGuiMCP::Button("Restore Player Control")) {
                const bool sent = SendRestoreControlEvent();
                RE::DebugNotification(sent ? "IM: restore-control request sent" : "IM: restore-control request failed");
            }
        }

        void __stdcall RenderBath()
        {
            bool enabled = Settings::gEnableBathBranch.load();
            if (ImGuiMCP::Checkbox("Enable Bath Branch", &enabled)) {
                Settings::gEnableBathBranch.store(enabled);
                Settings::WriteBool(Settings::kGeneral, L"EnableBathBranch", enabled);
            }

            
            int animationIndex = std::clamp(Settings::gBathAnimationMode.load(), 1, 4) - 1;
            const char* animationItems[] = { "Malignis Short (10.70s)", "Malignis Mid (25.00s)", "Malignis Long (39.40s)", "Malignis Whole (64.20s)" };
            if (ImGuiMCP::Combo("Bath Animation", &animationIndex, animationItems, 4)) {
                const int animationMode = animationIndex + 1;
                Settings::gBathAnimationMode.store(animationMode);
                Settings::WriteInt(Settings::kBath, L"AnimationMode", animationMode);
            }
            ImGuiMCP::TextWrapped("Requires Malignis animation behavior generated with FNIS/Pandora. Animation duration is fixed by the selected clip.");

            float pending = Settings::gBathPendingWindowSeconds.load();
            if (ImGuiMCP::SliderFloat("Bath Pending Window (sec)", &pending, 5.0f, 60.0f, "%.0f")) {
                Settings::gBathPendingWindowSeconds.store(pending);
                Settings::WriteFloat(Settings::kBath, L"PendingWindowSeconds", pending);
            }

            ImGuiMCP::Spacing();
            ImGuiMCP::SeparatorText("Bath Dialogue");
            const auto lineCount = BathDialogue::Count();
            const auto voiceCount = BathDialogue::VoiceReadyCount();
            const auto durationCount = BathDialogue::DurationReadyCount();
            const auto sceneDuration = BathDialogue::SceneDurationSeconds();
            ImGuiMCP::Text("Loaded dialogue lines: %llu", static_cast<unsigned long long>(lineCount));
            ImGuiMCP::Text(
                "Loaded voice files: %llu / %llu",
                static_cast<unsigned long long>(voiceCount),
                static_cast<unsigned long long>(lineCount));
            ImGuiMCP::Text(
                "Voice durations read: %llu / %llu",
                static_cast<unsigned long long>(durationCount),
                static_cast<unsigned long long>(lineCount));
            ImGuiMCP::Text("Dialogue scene length: %.1f sec", sceneDuration);
            const int activeBathMode = std::clamp(Settings::gBathAnimationMode.load(), 1, 4);
            const float effectiveBathDuration = activeBathMode == 1 ? 10.70f : activeBathMode == 2 ? 25.0f : activeBathMode == 3 ? 39.40f : 64.20f;
            if (lineCount > 0 && effectiveBathDuration + 0.01f < sceneDuration) {
                ImGuiMCP::TextWrapped("Note: Selected Malignis animation is shorter than the dialogue scene, so later lines may be cut off.");
            }
            if (ImGuiMCP::Button("Reload Bath Dialogue")) {
                const bool ok = BathDialogue::Load();
                const auto reloadedLines = BathDialogue::Count();
                const auto reloadedVoices = BathDialogue::VoiceReadyCount();
                const auto reloadedDurations = BathDialogue::DurationReadyCount();
                const auto message = fmt::format(
                    "IM bath dialogue: {} lines, {} voices, {} durations",
                    reloadedLines, reloadedVoices, reloadedDurations);
                RE::DebugNotification(ok ? message.c_str() : "IM bath dialogue: no valid lines");
            }
            ImGuiMCP::TextDisabled("Data: Data/SKSE/Plugins/TMS_ImmersiveAftermath/BathDialogue.json");
        }

        void __stdcall RenderSubtitleVoice()
        {
            bool subtitle = Settings::gSubtitleEnabled.load();
            if (ImGuiMCP::Checkbox("Enable Bath Subtitles", &subtitle)) {
                Settings::gSubtitleEnabled.store(subtitle);
                Settings::WriteBool(Settings::kSubtitle, L"Enabled", subtitle);
                if (!subtitle) {
                    SubtitleUI::Hide("SubtitleDisabled");
                }
            }

            bool showName = Settings::gShowSpeakerName.load();
            if (ImGuiMCP::Checkbox("Show Speaker Name", &showName)) {
                Settings::gShowSpeakerName.store(showName);
                Settings::WriteBool(Settings::kSubtitle, L"ShowSpeakerName", showName);
            }

            int fontSize = Settings::gSubtitleFontSize.load();
            if (ImGuiMCP::SliderInt("Font Size at 1080p", &fontSize, 12, 64, "%d px")) {
                Settings::gSubtitleFontSize.store(fontSize);
                Settings::WriteInt(Settings::kSubtitle, L"FontSize", fontSize);
            }

            int offsetY = Settings::gSubtitleOffsetY.load();
            if (ImGuiMCP::SliderInt("Subtitle Y Offset", &offsetY, -500, 500, "%d px")) {
                Settings::gSubtitleOffsetY.store(offsetY);
                Settings::WriteInt(Settings::kSubtitle, L"OffsetY", offsetY);
            }

            ImGuiMCP::Spacing();
            bool voice = Settings::gVoiceEnabled.load();
            if (ImGuiMCP::Checkbox("Enable Bath Voice", &voice)) {
                Settings::gVoiceEnabled.store(voice);
                Settings::WriteBool(Settings::kVoice, L"Enabled", voice);
            }

            bool useWav = Settings::gUseBathWav.load();
            if (ImGuiMCP::Checkbox("Use Bath WAV Instead of Dialogue", &useWav)) {
                Settings::gUseBathWav.store(useWav);
                Settings::WriteBool(Settings::kVoice, L"UseBathWav", useWav);
                BathDialogue::Stop();
            }
            ImGuiMCP::TextDisabled("WAV: Data/Sound/TMS_ImmersiveAftermath/BathMusic.wav");
            ImGuiMCP::TextWrapped("WAV mode: no subtitles or lip sync. Playback stops when bathing ends; uses Windows audio output, not Skyrim voice volume.");
            if (useWav && !BathDialogue::WavFileAvailable()) {
                ImGuiMCP::TextWrapped("BathMusic.wav not found. Place an uncompressed PCM WAV file at the path above.");
            }
            ImGuiMCP::TextDisabled("FUZ mode: Data/Sound/TMS_ImmersiveAftermath/Bath/<id>.fuz");
        }

        void Register()
        {
            if (gRegistered.exchange(true)) {
                return;
            }
            if (!SKSEMenuFramework::IsInstalled()) {
                gRegistered.store(false);
                spdlog::warn("SKSE Menu Framework not installed; IM menu unavailable");
                return;
            }

            SKSEMenuFramework::SetSection("Post-Scene Aftercare for OStim");
            SKSEMenuFramework::AddSectionItem("General", RenderGeneral);
            SKSEMenuFramework::AddSectionItem("Bath", RenderBath);
            SKSEMenuFramework::AddSectionItem("Subtitle & Voice", RenderSubtitleVoice);
            spdlog::info("SKSEMF menu registered");
        }
    }
}
