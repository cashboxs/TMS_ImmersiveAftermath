#include "IMShared.h"
#include "IMRedressCapture.h"

namespace TMS::IM {
    void CancelPostEndReStrip(RE::StaticFunctionTag*)
    {
        AftercareManager::Cancel();
    }

    bool IsP2Claimed(RE::StaticFunctionTag*, int token) { return RedressCapture::IsClaimed(token); }

    int ArmP3aRedress(RE::StaticFunctionTag*, std::vector<RE::TESForm*> originalForms,
        RE::TESObjectARMO* body, RE::TESObjectARMO* hands, RE::TESObjectARMO* feet, RE::TESObjectARMO* head) {
        return RedressCapture::Arm(originalForms, body, hands, feet, head);
    }
    std::vector<RE::TESObjectARMO*> ClaimP2Redress(RE::StaticFunctionTag*, int token) { return RedressCapture::Claim(token); }
    void FinishP2Redress(RE::StaticFunctionTag*, int token) { RedressCapture::Finish(token); }

    bool IsP3SceneActive(RE::StaticFunctionTag*) { return RedressCapture::SceneActive(); }
    bool PrepareP3a(RE::StaticFunctionTag*, RE::Actor* actor, int token, RE::TESObjectREFR* target,
        RE::TESIdleForm* idle, float maxDistance) {
        return AftercareManager::PrepareOnce(actor, token, target, idle, maxDistance);
    }
    int GetP3PrepareStatus(RE::StaticFunctionTag*) { return AftercareManager::PrepareStatus(); }
    int GetP3aBedStatus(RE::StaticFunctionTag*, int token) { return AftercareManager::PreparedBedStatus(token); }
    bool BeginP3Move(RE::StaticFunctionTag*, RE::Actor* actor, RE::TESObjectREFR* target) { return AftercareManager::BeginMove(actor, target); }
    int GetP3MoveStatus(RE::StaticFunctionTag*) { return AftercareManager::MoveStatus(); }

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

    void StopBathDialogue(RE::StaticFunctionTag*, bool a_stopMusic)
    {
        BathDialogue::Stop(a_stopMusic);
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
        a_vm->RegisterFunction("CancelPostEndReStrip", cls, CancelPostEndReStrip);
        a_vm->RegisterFunction("IsP2Claimed", cls, IsP2Claimed);
        a_vm->RegisterFunction("ArmP3aRedress", cls, ArmP3aRedress);
        a_vm->RegisterFunction("ClaimP2Redress", cls, ClaimP2Redress);
        a_vm->RegisterFunction("FinishP2Redress", cls, FinishP2Redress);
        a_vm->RegisterFunction("IsP3SceneActive", cls, IsP3SceneActive);
        a_vm->RegisterFunction("PrepareP3a", cls, PrepareP3a);
        a_vm->RegisterFunction("GetP3PrepareStatus", cls, GetP3PrepareStatus);
        a_vm->RegisterFunction("GetP3aBedStatus", cls, GetP3aBedStatus);
        a_vm->RegisterFunction("BeginP3Move", cls, BeginP3Move);
        a_vm->RegisterFunction("GetP3MoveStatus", cls, GetP3MoveStatus);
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
