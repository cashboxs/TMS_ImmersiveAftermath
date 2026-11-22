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
namespace SubtitleUI
    {
        constexpr float kReferenceHeight = 1080.0f;
        constexpr float kDefaultY1080 = 904.8f;

        using Clock = std::chrono::steady_clock;

        struct Data
        {
            std::string text;
            Clock::time_point expiresAt{};
            std::uint64_t generation{ 0 };
        };

        std::mutex gMutex;
        std::shared_ptr<const Data> gCurrent;
        std::atomic_bool gActive{ false };
        std::uint64_t gGeneration{ 0 };
        SKSEMenuFramework::Model::HudElement* gHudElement{ nullptr };

        void Hide(std::string_view a_reason)
        {
            std::shared_ptr<const Data> previous;
            {
                std::scoped_lock lock(gMutex);
                previous = std::move(gCurrent);
            }
            gActive.store(false, std::memory_order_release);
            if (previous && Settings::gDebugLogging.load()) {
                spdlog::debug("Bath subtitle hidden generation={} reason='{}'", previous->generation, a_reason);
            }
        }

        bool Show(RE::Actor* a_speaker, std::string a_text, float a_duration)
        {
            if (!Settings::gSubtitleEnabled.load() || a_text.empty() || !gHudElement) {
                return false;
            }

            if (Settings::gShowSpeakerName.load() && a_speaker) {
                const char* name = a_speaker->GetName();
                if (name && name[0] != '\0') {
                    a_text = std::string(name) + ": " + a_text;
                }
            }

            auto next = std::make_shared<Data>();
            next->text = std::move(a_text);
            next->expiresAt = Clock::now() + std::chrono::duration_cast<Clock::duration>(
                std::chrono::duration<float>(std::clamp(a_duration, 0.5f, 30.0f)));

            {
                std::scoped_lock lock(gMutex);
                next->generation = ++gGeneration;
                gCurrent = next;
            }
            gActive.store(true, std::memory_order_release);

            if (Settings::gDebugLogging.load()) {
                spdlog::debug("Bath subtitle shown generation={} duration={:.2f} text='{}'", next->generation, a_duration, next->text);
            }
            return true;
        }

        std::shared_ptr<const Data> GetActive()
        {
            if (!gActive.load(std::memory_order_acquire)) {
                return {};
            }

            std::scoped_lock lock(gMutex);
            if (!gCurrent) {
                gActive.store(false, std::memory_order_release);
                return {};
            }
            if (Clock::now() >= gCurrent->expiresAt) {
                gCurrent.reset();
                gActive.store(false, std::memory_order_release);
                return {};
            }
            return gCurrent;
        }

        void __stdcall RenderHud()
        {
            const auto active = GetActive();
            if (!active || active->text.empty()) {
                return;
            }

            auto* io = ImGuiMCP::GetIO();
            auto* drawList = ImGuiMCP::GetForegroundDrawList();
            auto* font = ImGuiMCP::GetFont();
            if (!io || !drawList || !font || io->DisplaySize.x <= 0.0f || io->DisplaySize.y <= 0.0f) {
                return;
            }

            const float scale = std::max(io->DisplaySize.y / kReferenceHeight, 0.25f);
            const float fontSize = static_cast<float>(std::clamp(Settings::gSubtitleFontSize.load(), 12, 64)) * scale;
            const float measurementScale = fontSize / std::max(ImGuiMCP::GetFontSize(), 1.0f);
            const float wrapWidth = io->DisplaySize.x * 0.82f;
            const float measureWrap = wrapWidth / std::max(measurementScale, 0.01f);
            auto measured = ImGuiMCP::CalcTextSize(active->text.c_str(), nullptr, false, measureWrap);
            measured.x *= measurementScale;
            measured.y *= measurementScale;

            const float x = std::max(10.0f, (io->DisplaySize.x - std::min(measured.x, wrapWidth)) * 0.5f);
            const float y = (kDefaultY1080 + static_cast<float>(Settings::gSubtitleOffsetY.load())) * scale;
            const float shadow = std::max(1.0f, scale);
            const auto shadowColor = IM_COL32(16, 16, 16, 255);
            const auto textColor = IM_COL32(240, 240, 240, 255);

            ImGuiMCP::ImDrawListManager::AddText(
                drawList, font, fontSize, { x + shadow, y + shadow }, shadowColor,
                active->text.c_str(), nullptr, wrapWidth);
            ImGuiMCP::ImDrawListManager::AddText(
                drawList, font, fontSize, { x, y }, textColor,
                active->text.c_str(), nullptr, wrapWidth);
        }

        void Register()
        {
            if (!SKSEMenuFramework::IsInstalled()) {
                spdlog::warn("SKSE Menu Framework not installed; IM subtitle renderer unavailable");
                return;
            }
            if (!gHudElement) {
                gHudElement = SKSEMenuFramework::AddHudElement(RenderHud);
            }
            spdlog::info("Subtitle HUD registered={}", gHudElement != nullptr);
        }
    }
}
