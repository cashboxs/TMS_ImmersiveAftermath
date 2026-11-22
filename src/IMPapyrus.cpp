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
    void BeginPostEndReStrip(
        RE::StaticFunctionTag*,
        RE::Actor* a_actor,
        float a_durationSeconds,
        RE::TESObjectREFR* a_moveTarget)
    {
        ReStripManager::Begin(a_actor, a_durationSeconds, a_moveTarget);
    }

    void CancelPostEndReStrip(RE::StaticFunctionTag*)
    {
        ReStripManager::Cancel();
    }

    bool IsPostEndReStripActive(RE::StaticFunctionTag*)
    {
        return ReStripManager::IsActive();
    }

    bool GetEnableIM(RE::StaticFunctionTag*)
    {
        return Settings::gEnableIM.load();
    }

    int GetBathAnimationMode(RE::StaticFunctionTag*)
    {
        return Settings::gBathAnimationMode.load();
    }

    bool GetEnableSleepBranch(RE::StaticFunctionTag*)
    {
        return Settings::gEnableSleepBranch.load();
    }

    bool GetUseAISleepBed(RE::StaticFunctionTag*)
    {
        return Settings::gUseAISleepBed.load();
    }

    bool GetEnableAnimatedRedress(RE::StaticFunctionTag*)
    {
        return Settings::gEnableAnimatedRedress.load();
    }

    bool GetEnableBathBranch(RE::StaticFunctionTag*)
    {
        return Settings::gEnableBathBranch.load();
    }

    bool GetDebugLogging(RE::StaticFunctionTag*)
    {
        return Settings::gDebugLogging.load();
    }

    float GetBathPendingWindowSeconds(RE::StaticFunctionTag*)
    {
        return Settings::gBathPendingWindowSeconds.load();
    }

    bool PlayBathDialogue(RE::StaticFunctionTag*, RE::Actor* a_actor)
    {
        return BathDialogue::Play(a_actor);
    }

    void StopBathDialogue(RE::StaticFunctionTag*)
    {
        BathDialogue::Stop();
    }

    bool ReloadBathDialogue(RE::StaticFunctionTag*)
    {
        return BathDialogue::Load();
    }


bool RegisterPapyrus(RE::BSScript::IVirtualMachine* a_vm)
    {
        if (!a_vm) {
            spdlog::error("RegisterPapyrus failed: VM is null");
            return false;
        }

        constexpr auto cls = "TMS_IANativeUtils";
        a_vm->RegisterFunction("BeginPostEndReStrip", cls, BeginPostEndReStrip);
        a_vm->RegisterFunction("CancelPostEndReStrip", cls, CancelPostEndReStrip);
        a_vm->RegisterFunction("IsPostEndReStripActive", cls, IsPostEndReStripActive);
        a_vm->RegisterFunction("GetEnableIM", cls, GetEnableIM);
        a_vm->RegisterFunction("GetBathAnimationMode", cls, GetBathAnimationMode);
        a_vm->RegisterFunction("GetEnableSleepBranch", cls, GetEnableSleepBranch);
        a_vm->RegisterFunction("GetUseAISleepBed", cls, GetUseAISleepBed);
        a_vm->RegisterFunction("GetEnableAnimatedRedress", cls, GetEnableAnimatedRedress);
        a_vm->RegisterFunction("GetEnableBathBranch", cls, GetEnableBathBranch);
        a_vm->RegisterFunction("GetDebugLogging", cls, GetDebugLogging);
        a_vm->RegisterFunction("GetBathPendingWindowSeconds", cls, GetBathPendingWindowSeconds);
        a_vm->RegisterFunction("PlayBathDialogue", cls, PlayBathDialogue);
        a_vm->RegisterFunction("StopBathDialogue", cls, StopBathDialogue);
        a_vm->RegisterFunction("ReloadBathDialogue", cls, ReloadBathDialogue);

        spdlog::info("Papyrus functions registered");
        return true;
    }
}
