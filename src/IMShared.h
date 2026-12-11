#pragma once
#include "PCH.h"
#include <atomic>
#include <filesystem>
#include <string>
#include <string_view>

namespace TMS::IM {
    inline constexpr auto kPluginName = "TMS Immersive Aftermath";
    inline constexpr auto kIniRelativePath = "Data/SKSE/Plugins/TMS_ImmersiveAftermath.ini";
    inline constexpr auto kBathDialogueRelativePath = "Data/SKSE/Plugins/TMS_ImmersiveAftermath/BathDialogue.json";
    inline constexpr auto kBathVoiceRelativeFolder = "TMS_ImmersiveAftermath\\Bath";
    inline constexpr auto kBathWavRelativePath = "Data/Sound/TMS_ImmersiveAftermath/BathMusic.wav";
    std::filesystem::path GameRelativePath(std::string_view relative);
    void InitLogger();
    void ApplyLogLevel(bool debug);
    bool SendRestoreControlEvent();

    namespace Settings {
        inline constexpr auto kGeneral = L"General";
        inline constexpr auto kBath = L"Bath";
        inline constexpr auto kSubtitle = L"Subtitle";
        inline constexpr auto kVoice = L"Voice";
        extern std::atomic_bool gEnableIM, gEnableSleepBranch, gUseAISleepBed;
        extern std::atomic_bool gEnableAnimatedRedress, gEnableBathBranch, gDebugLogging;
        extern std::atomic_int gBathAnimationMode;
        extern std::atomic<float> gBathPendingWindowSeconds;
        extern std::atomic_bool gSubtitleEnabled, gShowSpeakerName, gVoiceEnabled, gUseBathWav;
        extern std::atomic_int gSubtitleFontSize, gSubtitleOffsetY;
        void Load();
        void WriteBool(const wchar_t*, const wchar_t*, bool);
        void WriteInt(const wchar_t*, const wchar_t*, int);
        void WriteFloat(const wchar_t*, const wchar_t*, float);
    }
    namespace SubtitleUI {
        void Hide(std::string_view reason);
        bool Show(RE::Actor* speaker, std::string text, float duration);
        void Register();
    }
    namespace BathDialogue {
        bool Load();
        bool Play(RE::Actor* speaker);
        void Stop(bool stopMusic = true);
        std::size_t Count();
        std::size_t VoiceReadyCount();
        std::size_t DurationReadyCount();
        float SceneDurationSeconds();
        bool WavFileAvailable();
    }
    namespace Menu { void Register(); }
    namespace AftercareManager {
        void Cancel();
        bool PrepareOnce(RE::Actor*, int, RE::TESObjectREFR*, RE::TESIdleForm*, float);
        int PrepareStatus();
        int PreparedBedStatus(int token);
        bool BeginMove(RE::Actor*, RE::TESObjectREFR*);
        int MoveStatus();
    }
    bool RegisterPapyrus(RE::BSScript::IVirtualMachine*);
}
