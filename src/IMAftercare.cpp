#include "IMShared.h"
#include "IMRedressCapture.h"
#include "IMEquipmentPolicy.h"
#include "SKSE/API.h"

#include <chrono>
#include <vector>
#include <utility>

namespace TMS::IM {
namespace AftercareManager
    {
        static std::atomic<std::uint64_t> g_prepareGeneration{0};
        static std::atomic<int> g_prepareStatus{0};
        static std::atomic<int> g_prepareToken{0};
        static std::atomic<int> g_moveStatus{0};
        static std::atomic<std::uint64_t> g_moveGeneration{0};

        static std::size_t RemoveResidualArmor(RE::Actor* a_actor, int captureToken)
        {
            if (!a_actor || !RedressCapture::CanRecordResidual(captureToken)) {
                spdlog::warn("[Aftercare] residual removal skipped: invalid actor or token");
                return 0;
            }

            std::size_t protectedCount = 0;
            std::vector<std::pair<RE::TESObjectARMO*, RE::ExtraDataList*>> wornArmorsToRemove;

            auto inventory = a_actor->GetInventory();
            for (auto& [item, invData] : inventory) {
                if (!item) {
                    continue;
                }

                auto* armor = item->As<RE::TESObjectARMO>();
                if (!armor) {
                    continue;
                }

                auto* biped = armor->As<RE::BGSBipedObjectForm>();
                if (!biped) {
                    continue;
                }

                auto* entry = invData.second.get();
                if (!entry || !entry->IsWorn()) {
                    continue;
                }

                const auto mask = biped->GetSlotMask().underlying();
                if (mask & kProtectedArmorSlots) {
                    ++protectedCount;
                    continue;
                }
                if (mask == 0) continue;

                RE::ExtraDataList* wornExtra = nullptr;
                if (entry->extraLists) {
                    for (auto& xList : *entry->extraLists) {
                        if (!xList) continue;
                        if (xList->HasType(RE::ExtraDataType::kWorn)) {
                            wornExtra = xList;
                            break;
                        }
                        if (!wornExtra && xList->HasType(RE::ExtraDataType::kWornLeft)) {
                            wornExtra = xList;
                        }
                    }
                }

                wornArmorsToRemove.emplace_back(armor, wornExtra);
            }

            if (wornArmorsToRemove.empty()) {
                return 0;
            }

            auto* equipManager = RE::ActorEquipManager::GetSingleton();
            if (!equipManager) {
                spdlog::error("[Aftercare] ActorEquipManager unavailable");
                return 0;
            }

            if (Settings::gDebugLogging.load()) {
                spdlog::debug(
                    "[Aftercare] applying actor={} removeCount={} protected41_50_52={}",
                    a_actor->GetName(),
                    wornArmorsToRemove.size(),
                    protectedCount);
            }

            std::size_t attempted = 0;
            for (auto& [armor, extra] : wornArmorsToRemove) {
                if (!armor) {
                    continue;
                }

                auto* biped = armor->As<RE::BGSBipedObjectForm>();
                if (!biped) continue;
                const auto action = RedressCapture::RecordResidual(captureToken, armor->GetFormID(),
                    biped->GetSlotMask().underlying());
                if (action == RedressCapture::ResidualAction::Keep) {
                    spdlog::debug("[Equipment] RESIDUAL not removed token={} item={:08X} reason=keep", captureToken, armor->GetFormID());
                    continue;
                }
                equipManager->UnequipObject(
                    a_actor,
                    armor,
                    extra,
                    1,
                    nullptr,
                    false,
                    false,
                    false,
                    true,
                    nullptr);
                ++attempted;
            }

            return attempted;
        }

        bool PrepareOnce(RE::Actor* actor, int token, RE::TESObjectREFR* target,
            RE::TESIdleForm* idle, float maxDistance)
        {
            auto* task = SKSE::GetTaskInterface();
            if (!actor || !task || !RedressCapture::CanRecordResidual(token)) return false;
            if ((target != nullptr) != (idle != nullptr)) return false;
            const RE::ActorHandle handle = actor->GetHandle();
            const RE::ObjectRefHandle bedHandle = target ? target->GetHandle() : RE::ObjectRefHandle{};
            const auto idleID = idle ? idle->GetFormID() : RE::FormID{0};
            const auto generation = ++g_prepareGeneration;
            const auto queuedAt = std::chrono::steady_clock::now();
            ++g_moveGeneration;
            g_moveStatus.store(target ? 1 : 0);
            g_prepareStatus.store(1);
            g_prepareToken.store(token);
            spdlog::info("[Aftercare] PREPARE queued token={} fastBed={} target={:08X}", token, target != nullptr,
                target ? target->GetFormID() : 0u);
            task->AddTask([handle, bedHandle, idleID, maxDistance, token, generation, queuedAt] {
                if (g_prepareGeneration.load() != generation) return;
                auto ptr = handle.get();
                if (!ptr || !RedressCapture::CanRecordResidual(token) || !RE::ActorEquipManager::GetSingleton()) {
                    g_moveStatus.store(-1); g_prepareStatus.store(-1); return;
                }
                const auto attempted = RemoveResidualArmor(ptr.get(), token);
                spdlog::info("[Aftercare] PREPARE token={} residualAttempts={} passes=1", token, attempted);
                if (idleID) {
                    auto bed = bedHandle.get();
                    auto* bedIdle = RE::TESForm::LookupByID<RE::TESIdleForm>(idleID);
                    auto* player = ptr.get();
                    if (g_prepareGeneration.load() != generation) return;
                    if (!bed || !bedIdle || !RedressCapture::CanRecordResidual(token) || player->IsInCombat() ||
                        !player->GetParentCell() || player->GetParentCell() != bed->GetParentCell()) {
                        spdlog::warn("[Aftercare] BED skipped token={} reason=invalid-target-or-state", token);
                        g_moveStatus.store(-1);
                    } else {
                        player->StopCombat();
                        player->InterruptCast(false);
                        spdlog::info("[Aftercare] MOVE begin token={} target={:08X}", token, bed->GetFormID());
                        player->MoveTo(bed.get());
                        spdlog::info("[Aftercare] MOVE applied token={} target={:08X}", token, bed->GetFormID());
                        bool idleAccepted = false;
                        const auto a = player->GetPosition();
                        const auto b = bed->GetPosition();
                        const auto dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
                        auto* process = player->GetActorRuntimeData().currentProcess;
                        if (g_prepareGeneration.load() != generation) return;
                        if (process && maxDistance > 0.0f && dx*dx + dy*dy + dz*dz <= maxDistance*maxDistance &&
                            RedressCapture::CanRecordResidual(token) && !player->IsInCombat()) {
                            spdlog::info("[Aftercare] IDLE begin token={} idle={:08X}", token, idleID);
                            idleAccepted = process->PlayIdle(player, bedIdle, nullptr);
                        }
                        spdlog::info("[Aftercare] IDLE submitted token={} accepted={}", token, idleAccepted);
                        g_moveStatus.store(idleAccepted ? 2 : 3);
                    }
                }
                if (g_prepareGeneration.load() != generation) return;
                spdlog::info("[Aftercare] PREPARE done token={} elapsedMs={} moveStatus={}", token,
                    std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - queuedAt).count(), g_moveStatus.load());
                g_prepareStatus.store(2);
            });
            return true;
        }
        int PrepareStatus() { return g_prepareStatus.load(); }
        int PreparedBedStatus(int token) { return token > 0 && g_prepareToken.load() == token ? g_moveStatus.load() : 0; }

        bool BeginMove(RE::Actor* actor, RE::TESObjectREFR* target)
        {
            auto* task = SKSE::GetTaskInterface();
            if (!actor || !target || !task) return false;
            const RE::ActorHandle actorHandle = actor->GetHandle();
            const RE::ObjectRefHandle targetHandle = target->GetHandle();
            const auto generation = ++g_moveGeneration;
            g_moveStatus.store(1);
            task->AddTask([actorHandle, targetHandle, generation] {
                if (g_moveGeneration.load() != generation) return;
                auto actorPtr = actorHandle.get();
                auto targetPtr = targetHandle.get();
                if (!actorPtr || !targetPtr || RedressCapture::SceneActive()) { g_moveStatus.store(-1); return; }
                actorPtr->StopCombat();
                actorPtr->InterruptCast(false);
                actorPtr->MoveTo(targetPtr.get());
                spdlog::info("[Aftercare] MOVE applied target={:08X}", targetPtr->GetFormID());
                g_moveStatus.store(2);
            });
            return true;
        }
        int MoveStatus() { return g_moveStatus.load(); }

        void Cancel()
        {
            ++g_moveGeneration;
            g_moveStatus.store(0);
            g_prepareStatus.store(0);
            g_prepareToken.store(0);
            ++g_prepareGeneration;
        }
    }
}
