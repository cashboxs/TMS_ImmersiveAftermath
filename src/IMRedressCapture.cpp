#include "IMRedressCapture.h"
#include "IMEquipmentPolicy.h"
#include <algorithm>
#include <thread>

namespace TMS::IM::RedressCapture {
    namespace {
        struct Item { RE::FormID id; std::uint32_t mask; bool residual; };
        struct State {
            int token = 0;
            bool armed = false;
            bool claimed = false;
            bool recoveryRequested = false;
            bool recoveryQueued = false;
            std::uint64_t recoveryEpoch = 0;
            std::vector<Item> items;
            std::vector<RE::FormID> originalArmor;
        } g_state;
        std::mutex g_lock;
        bool g_verified = false;
        bool g_scene = false;
        int g_serial = 0;
        constexpr std::size_t kMaxItems = 128;

        bool SettingsAllow() {
            return Settings::gEnableIM.load() && (Settings::gEnableAnimatedRedress.load() ||
                Settings::gEnableSleepBranch.load() || Settings::gEnableBathBranch.load());
        }

        bool ResidualLocked(int token) {
            return token > 0 && g_state.token == token && !g_scene && !g_state.claimed &&
                !g_state.recoveryRequested;
        }

        bool EligibleLocked() {
            return g_verified && g_scene && g_state.armed && !g_state.claimed &&
                !g_state.recoveryRequested && SettingsAllow();
        }

        void QueueRecovery(int token);
        enum class RecoveryPhase { Quick, Fallback, Final };
        void VerifyOnMain(int token, std::uint64_t epoch, RecoveryPhase phase);

        void RecoverySchedulingFailed(int token, std::uint64_t epoch) {
            std::scoped_lock lock(g_lock);
            if (g_state.token != token || g_state.recoveryEpoch != epoch) return;
            g_state.recoveryQueued = false;
            spdlog::warn("[Equipment] RECOVERY task failed token={}; records retained", token);
        }

        void SubmitVerification(int token, std::uint64_t epoch, RecoveryPhase phase) {
            try {
                if (auto* task = SKSE::GetTaskInterface()) {
                    task->AddTask([token, epoch, phase] {
                        try { VerifyOnMain(token, epoch, phase); }
                        catch (...) { RecoverySchedulingFailed(token, epoch); }
                    });
                } else {
                    RecoverySchedulingFailed(token, epoch);
                }
            } catch (...) { RecoverySchedulingFailed(token, epoch); }
        }

        void ScheduleVerification(int token, std::uint64_t epoch, RecoveryPhase phase) {
            try {
                std::thread([token, epoch, phase] {
                    try {
                        std::this_thread::sleep_for(std::chrono::milliseconds(
                            phase == RecoveryPhase::Fallback ? 3000 : 750));
                        {
                            std::scoped_lock lock(g_lock);
                            if (g_state.token != token || g_state.recoveryEpoch != epoch ||
                                !g_state.recoveryRequested || !g_state.recoveryQueued || g_scene) return;
                        }
                        SubmitVerification(token, epoch, phase);
                    } catch (...) { RecoverySchedulingFailed(token, epoch); }
                }).detach();
            } catch (...) { RecoverySchedulingFailed(token, epoch); }
        }

        void VerifyOnMain(int token, std::uint64_t epoch, RecoveryPhase phase) {
            std::vector<Item> records;
            {
                std::scoped_lock lock(g_lock);
                if (g_state.token != token || g_state.recoveryEpoch != epoch ||
                    !g_state.recoveryRequested || !g_state.recoveryQueued) return;
                if (g_scene) { g_state.recoveryQueued = false; return; }
                records = g_state.items;
            }
            auto* actor = RE::PlayerCharacter::GetSingleton();
            auto* manager = RE::ActorEquipManager::GetSingleton();
            if (!actor || (phase == RecoveryPhase::Fallback && !manager)) {
                if (phase == RecoveryPhase::Quick) {
                    ScheduleVerification(token, epoch, RecoveryPhase::Fallback);
                    return;
                }
                RecoverySchedulingFailed(token, epoch);
                return;
            }
            const auto inventory = actor->GetInventory();
            std::vector<Item> unresolved;
            if (phase != RecoveryPhase::Quick) unresolved.reserve(records.size());
            std::size_t already = 0, missing = 0, attempted = 0;
            for (const auto& item : records) {
                auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(item.id);
                const auto it = armor ? inventory.find(armor) : inventory.end();
                if (it == inventory.end() || it->second.first <= 0 || !it->second.second) {
                    ++missing; continue;
                }
                if (it->second.second->IsWorn()) { ++already; continue; }
                if (phase == RecoveryPhase::Quick) continue;
                unresolved.push_back(item);
                if (phase == RecoveryPhase::Fallback) {
                    {
                        std::scoped_lock lock(g_lock);
                        if (g_state.token != token || g_state.recoveryEpoch != epoch ||
                            !g_state.recoveryRequested || g_scene) return;
                    }
                    spdlog::warn("[Aftercare] RECOVERY fallback equip token={} item={:08X}", token, item.id);
                    manager->EquipObject(actor, armor, nullptr, 1, nullptr, false, false, false, false);
                    ++attempted;
                }
            }
            {
                std::scoped_lock lock(g_lock);
                if (g_state.token != token || g_state.recoveryEpoch != epoch || g_scene) return;
                if (phase == RecoveryPhase::Quick) {
                    if (already == records.size()) {
                        spdlog::info("[Aftercare] RECOVERY quick token={} already={} unresolved=0", token, already);
                        g_state = {};
                        return;
                    }
                    spdlog::debug("[Aftercare] RECOVERY deferred token={} already={} missing={} pending={}",
                        token, already, missing, records.size() - already);
                } else {
                    spdlog::info("[Aftercare] RECOVERY {} token={} already={} missing={} attempted={} unresolved={}",
                        phase == RecoveryPhase::Fallback ? "check" : "final", token, already, missing, attempted, unresolved.size());
                    if (unresolved.empty()) { g_state = {}; return; }
                    g_state.items = std::move(unresolved);
                    if (phase == RecoveryPhase::Final) { g_state.recoveryQueued = false; return; }
                }
            }
            ScheduleVerification(token, epoch, phase == RecoveryPhase::Quick ? RecoveryPhase::Fallback : RecoveryPhase::Final);
        }

        void QueueRecovery(int token) {
            std::uint64_t epoch = 0;
            {
                std::scoped_lock lock(g_lock);
                if (g_state.token != token || !g_state.recoveryRequested || g_state.recoveryQueued || g_scene) return;
                g_state.recoveryQueued = true;
                epoch = ++g_state.recoveryEpoch;
            }
            SubmitVerification(token, epoch, RecoveryPhase::Quick);
        }

        void RequestRecovery(int token, const char* reason) {
            bool ready = false;
            {
                std::scoped_lock lock(g_lock);
                if (!g_state.token || (token && g_state.token != token)) return;
                token = g_state.token;
                g_state.armed = false;
                if (g_state.items.empty()) { g_state = {}; return; }
                if (g_state.recoveryRequested && g_state.recoveryQueued) return;
                g_state.recoveryRequested = true;
                ready = !g_scene;
                spdlog::info("[Redress] RECOVERY requested token={} reason={} count={} deferred={}",
                    token, reason, g_state.items.size(), !ready);
            }
            if (ready) QueueRecovery(token);
        }
    }

    void SetVerified(bool verified) { std::scoped_lock lock(g_lock); g_verified = verified; }

    void PlayerStart() {
        std::scoped_lock lock(g_lock);
        g_scene = true;
        if (g_state.token) {
            g_state.armed = false;
            if (g_state.items.empty()) g_state = {};
            else {
                g_state.recoveryRequested = true;
                g_state.recoveryQueued = false;
                ++g_state.recoveryEpoch;
                spdlog::warn("[Redress] previous capture pending at new start; no new interception");
            }
        }
    }

    void PlayerEnd() {
        int recover = 0, unclaimed = 0;
        {
            std::scoped_lock lock(g_lock);
            if (!g_scene) return;
            g_scene = false;
            g_state.armed = false;
            if (g_state.recoveryRequested) recover = g_state.token;
            else if (g_state.token && !g_state.claimed) unclaimed = g_state.token;
        }
        if (recover) QueueRecovery(recover);
        if (unclaimed) {
            try {
                std::thread([unclaimed] {
                    std::this_thread::sleep_for(std::chrono::seconds(15));
                    {
                        std::scoped_lock lock(g_lock);
                        if (g_state.token != unclaimed || g_state.claimed || g_state.recoveryRequested || g_scene) return;
                        if (g_state.items.empty()) { g_state = {}; return; }
                        g_state.armed = false;
                        g_state.recoveryRequested = true;
                    }
                    spdlog::warn("[Aftercare] unclaimed End timeout token={}", unclaimed);
                    QueueRecovery(unclaimed);
                }).detach();
            } catch (...) { spdlog::warn("[Aftercare] unclaimed guard scheduling failed token={}", unclaimed); }
        }
    }

    void Reset() {
        std::scoped_lock lock(g_lock);
        if (!g_state.items.empty()) spdlog::warn("[Redress] game transition discards {} pending records (no co-save)", g_state.items.size());
        g_state = {};
        g_scene = false;
    }

    int Arm(const std::vector<RE::TESForm*>& originalForms, RE::TESObjectARMO* body,
        RE::TESObjectARMO* hands, RE::TESObjectARMO* feet, RE::TESObjectARMO* head) {
        std::scoped_lock lock(g_lock);
        if (!g_verified || !g_scene || !SettingsAllow() || g_state.token || !SKSE::GetTaskInterface()) {
            spdlog::info("[Redress] ARM denied verified={} scene={} enabled={} redress={} sleep={} bath={} pendingToken={} task={}",
                g_verified, g_scene, Settings::gEnableIM.load(), Settings::gEnableAnimatedRedress.load(),
                Settings::gEnableSleepBranch.load(), Settings::gEnableBathBranch.load(), g_state.token,
                SKSE::GetTaskInterface() != nullptr);
            return 0;
        }
        try {
            g_state.items.reserve(kMaxItems);
            g_state.originalArmor.reserve(originalForms.size() + 4);
            auto remember = [](RE::TESForm* form) {
                auto* armor = form ? form->As<RE::TESObjectARMO>() : nullptr;
                if (!armor) return;
                const auto id = armor->GetFormID();
                if (std::find(g_state.originalArmor.begin(), g_state.originalArmor.end(), id) == g_state.originalArmor.end())
                    g_state.originalArmor.push_back(id);
            };
            for (auto* form : originalForms) remember(form);
            remember(body); remember(hands); remember(feet); remember(head);
        } catch (...) {
            g_state = {};
            spdlog::warn("[Redress] ARM denied: record allocation failed"); return 0;
        }
        if (g_serial == 0x7FFFFFFF) g_serial = 0;
        g_state.token = ++g_serial;
        g_state.armed = true;
        spdlog::info("[Redress] ARM token={} startArmor={}", g_state.token, g_state.originalArmor.size());
        return g_state.token;
    }

    bool SceneActive() { std::scoped_lock lock(g_lock); return g_scene; }

    bool Eligible() { std::scoped_lock lock(g_lock); return EligibleLocked(); }

    namespace {
        bool StoreLocked(RE::FormID id, std::uint32_t mask) {
            if (!id || !mask || (mask & kProtectedArmorSlots)) return false;
            const auto same = std::find_if(g_state.items.begin(), g_state.items.end(),
                [id](const Item& item) { return item.id == id; });
            if (same != g_state.items.end() && same->mask != mask) return false;
            if (g_state.items.size() >= kMaxItems && same == g_state.items.end()) return false;
            for (const auto& item : g_state.items) {
                if (item.id != id && (item.mask & mask)) {
                    spdlog::info("[Redress] SUPERSEDE token={} old={:08X} new={:08X} oldResidual={} newResidual=false overlap=0x{:08X}",
                        g_state.token, item.id, id, item.residual, item.mask & mask);
                }
            }
            g_state.items.erase(std::remove_if(g_state.items.begin(), g_state.items.end(),
                [id, mask](const Item& item) { return item.id == id || (item.mask & mask); }), g_state.items.end());
            g_state.items.push_back({id, mask, false});
            return true;
        }
    }

    bool Record(RE::FormID id, std::uint32_t mask) {
        std::scoped_lock lock(g_lock);
        return EligibleLocked() && StoreLocked(id, mask);
    }

    bool CanRecordResidual(int token) {
        std::scoped_lock lock(g_lock);
        return ResidualLocked(token);
    }

    ResidualAction RecordResidual(int token, RE::FormID id, std::uint32_t mask) {
        std::scoped_lock lock(g_lock);
        if (!ResidualLocked(token) || !id || !mask || (mask & kProtectedArmorSlots)) return ResidualAction::Keep;
        const auto same = std::find_if(g_state.items.begin(), g_state.items.end(),
            [id](const Item& item) { return item.id == id; });
        if (same != g_state.items.end()) {
            if (same->mask != mask) return ResidualAction::Keep;
            same->residual = true;
        } else {
            if (std::find(g_state.originalArmor.begin(), g_state.originalArmor.end(), id) == g_state.originalArmor.end()) {
                spdlog::info("[Equipment] RESIDUAL_STRIP_ONLY token={} item={:08X} reason=not-start-or-captured", token, id);
                return ResidualAction::StripOnly;
            }
            if (std::any_of(g_state.items.begin(), g_state.items.end(),
                    [mask](const Item& item) { return (item.mask & mask) != 0; })) {
                spdlog::info("[Equipment] RESIDUAL_KEEP token={} item={:08X} reason=original-slot-conflict", token, id);
                return ResidualAction::Keep;
            }
            if (g_state.items.size() >= kMaxItems || g_state.items.size() >= g_state.items.capacity()) {
                spdlog::warn("[Equipment] RESIDUAL_KEEP token={} item={:08X} reason=record-capacity", token, id);
                return ResidualAction::Keep;
            }
            g_state.items.push_back({id, mask, true});
        }
        spdlog::info("[Redress] RESIDUAL token={} item={:08X} mask=0x{:08X}", token, id, mask);
        return ResidualAction::StripAndRestore;
    }

    bool IsClaimed(int token) {
        std::scoped_lock lock(g_lock);
        return token > 0 && g_state.token == token && g_state.claimed && !g_scene && !g_state.recoveryRequested;
    }

    std::vector<RE::TESObjectARMO*> Claim(int token) {
        std::vector<RE::TESObjectARMO*> out;
        std::scoped_lock lock(g_lock);
        if (!ResidualLocked(token)) {
            spdlog::warn("[Redress] CLAIM denied token={} current={} scene={} recovery={}", token, g_state.token, g_scene, g_state.recoveryRequested);
            return out;
        }
        g_state.armed = false;
        try {
            out.reserve(g_state.items.size());
            for (const auto& item : g_state.items) {
                if (auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(item.id)) out.push_back(armor);
            }
        } catch (...) {
            spdlog::warn("[Equipment] CLAIM allocation failed token={}; records retained", token);
            return {};
        }
        g_state.claimed = true;
        const auto residual = std::count_if(g_state.items.begin(), g_state.items.end(), [](const Item& item) { return item.residual; });
        spdlog::info("[Redress] CLAIM token={} records={} resolved={} residual={}", token, g_state.items.size(), out.size(), residual);
        return out;
    }

    void Finish(int token) { RequestRecovery(token, token ? "script-finish-or-abort" : "manual"); }
}
