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
namespace Settings
    {

        std::atomic_bool gEnableIM{ true };
        std::atomic_bool gEnableSleepBranch{ true };
        std::atomic_bool gUseAISleepBed{ false };
        std::atomic_bool gEnableAnimatedRedress{ true };
        std::atomic_bool gEnableBathBranch{ true };
        std::atomic_bool gDebugLogging{ false };

        std::atomic_int gBathAnimationMode{ 1 };  
        std::atomic<float> gBathPendingWindowSeconds{ 30.0f };

        std::atomic_bool gSubtitleEnabled{ true };
        std::atomic_bool gShowSpeakerName{ false };
        std::atomic_int gSubtitleFontSize{ 42 };
        std::atomic_int gSubtitleOffsetY{ 0 };

        std::atomic_bool gVoiceEnabled{ true };
        std::atomic_bool gUseBathWav{ false };

        std::filesystem::path IniPath()
        {
            return GameRelativePath(kIniRelativePath);
        }

        bool ReadBool(const wchar_t* a_section, const wchar_t* a_key, bool a_default)
        {
            const auto path = IniPath().wstring();
            return GetPrivateProfileIntW(a_section, a_key, a_default ? 1 : 0, path.c_str()) != 0;
        }

        int ReadInt(const wchar_t* a_section, const wchar_t* a_key, int a_default)
        {
            const auto path = IniPath().wstring();
            return static_cast<int>(GetPrivateProfileIntW(a_section, a_key, a_default, path.c_str()));
        }

        float ReadFloat(const wchar_t* a_section, const wchar_t* a_key, float a_default)
        {
            wchar_t buffer[64]{};
            const auto fallback = std::to_wstring(a_default);
            const auto path = IniPath().wstring();
            GetPrivateProfileStringW(a_section, a_key, fallback.c_str(), buffer, 64, path.c_str());
            try {
                return std::stof(buffer);
            } catch (...) {
                return a_default;
            }
        }

        void WriteBool(const wchar_t* a_section, const wchar_t* a_key, bool a_value)
        {
            const auto path = IniPath().wstring();
            WritePrivateProfileStringW(a_section, a_key, a_value ? L"1" : L"0", path.c_str());
        }

        void WriteInt(const wchar_t* a_section, const wchar_t* a_key, int a_value)
        {
            const auto path = IniPath().wstring();
            const auto text = std::to_wstring(a_value);
            WritePrivateProfileStringW(a_section, a_key, text.c_str(), path.c_str());
        }

        void WriteFloat(const wchar_t* a_section, const wchar_t* a_key, float a_value)
        {
            const auto path = IniPath().wstring();
            wchar_t buffer[64]{};
            swprintf_s(buffer, L"%.2f", a_value);
            WritePrivateProfileStringW(a_section, a_key, buffer, path.c_str());
        }

        void Load()
        {
            gEnableIM.store(ReadBool(kGeneral, L"EnableIM", true));
            gEnableSleepBranch.store(ReadBool(kGeneral, L"EnableSleepBranch", true));
            gUseAISleepBed.store(ReadBool(kGeneral, L"UseAISleepBed", false));
            gEnableAnimatedRedress.store(ReadBool(kGeneral, L"EnableAnimatedRedress", true));
            gEnableBathBranch.store(ReadBool(kGeneral, L"EnableBathBranch", true));
            gDebugLogging.store(ReadBool(kGeneral, L"EnableDebugLogging", false));

            
            
            const int savedBathMode = ReadInt(kBath, L"AnimationMode", 1);
            const int activeBathMode = std::clamp(savedBathMode, 1, 4);
            gBathAnimationMode.store(activeBathMode);
            if (savedBathMode == 0) {
                spdlog::info("Legacy bath animation selection (0) migrated in memory to Malignis Short (1)");
            }
            gBathPendingWindowSeconds.store(std::clamp(ReadFloat(kBath, L"PendingWindowSeconds", 30.0f), 5.0f, 60.0f));

            gSubtitleEnabled.store(ReadBool(kSubtitle, L"Enabled", true));
            gShowSpeakerName.store(ReadBool(kSubtitle, L"ShowSpeakerName", false));
            gSubtitleFontSize.store(std::clamp(ReadInt(kSubtitle, L"FontSize", 42), 12, 64));
            gSubtitleOffsetY.store(std::clamp(ReadInt(kSubtitle, L"OffsetY", 0), -500, 500));

            gVoiceEnabled.store(ReadBool(kVoice, L"Enabled", true));
            gUseBathWav.store(ReadBool(kVoice, L"UseBathWav", false));
            ApplyLogLevel(gDebugLogging.load());

            spdlog::info(
                "Settings loaded: sleep={} aiBed={} redress={} bath={} bathMode={} pending={:.0f}s subtitle={} voice={} wav={} debug={}",
                gEnableSleepBranch.load(), gUseAISleepBed.load(), gEnableAnimatedRedress.load(),
                gEnableBathBranch.load(), gBathAnimationMode.load(), gBathPendingWindowSeconds.load(),
                gSubtitleEnabled.load(), gVoiceEnabled.load(), gUseBathWav.load(), gDebugLogging.load());
        }
    }
}
