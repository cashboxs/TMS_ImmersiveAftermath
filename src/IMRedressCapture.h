#pragma once
#include "IMShared.h"
#include <vector>

namespace TMS::IM::RedressCapture {
    void SetVerified(bool verified);
    void PlayerStart();
    void PlayerEnd();
    void Reset();
    int Arm(const std::vector<RE::TESForm*>& originalForms, RE::TESObjectARMO* body,
        RE::TESObjectARMO* hands, RE::TESObjectARMO* feet, RE::TESObjectARMO* head);
    bool Eligible();
    bool SceneActive();
    bool Record(RE::FormID id, std::uint32_t mask);
    bool CanRecordResidual(int token);
    enum class ResidualAction { Keep, StripAndRestore, StripOnly };
    ResidualAction RecordResidual(int token, RE::FormID id, std::uint32_t mask);
    bool IsClaimed(int token);
    std::vector<RE::TESObjectARMO*> Claim(int token);
    void Finish(int token);
}
