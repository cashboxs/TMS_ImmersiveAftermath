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
namespace ReStripManager
    {
        struct State
        {
            RE::ActorHandle target{};
            RE::ObjectRefHandle moveTarget{};

            std::atomic<bool> active{ false };

            std::atomic<bool> moveRequested{ false };
            std::atomic<bool> moveDone{ false };

            std::atomic<std::uint32_t> generation{ 0 };
            float durationSeconds{ 1.0f };

            std::atomic<int> restripCount{ 0 };
        };

        static State g_state;
        static std::mutex g_mutex;

        std::size_t ReStripActorKeepSlot50(RE::Actor* a_actor)
        {
            if (!a_actor) {
                spdlog::warn("[ReStrip] null actor");
                return 0;
            }

            constexpr std::uint32_t kProtectedSlots = (1u << (41 - 30)) | (1u << (50 - 30)) | (1u << (52 - 30));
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

                RE::ExtraDataList* wornExtra = nullptr;
                if (entry->extraLists) {
                    for (auto& xList : *entry->extraLists) {
                        if (xList && xList->HasType(RE::ExtraDataType::kWorn)) {
                            wornExtra = xList;
                            break;
                        }
                    }
                    if (!wornExtra) {
                        for (auto& xList : *entry->extraLists) {
                            if (xList && xList->HasType(RE::ExtraDataType::kWornLeft)) {
                                wornExtra = xList;
                                break;
                            }
                        }
                    }
                }

                if ((static_cast<std::uint32_t>(biped->GetSlotMask()) & kProtectedSlots) != 0) {
                    ++protectedCount;
                    continue;
                }

                wornArmorsToRemove.emplace_back(armor, wornExtra);
            }

            if (wornArmorsToRemove.empty()) {
                return 0;
            }

            auto* equipManager = RE::ActorEquipManager::GetSingleton();
            if (!equipManager) {
                spdlog::error("[ReStrip] ActorEquipManager unavailable");
                return 0;
            }

            if (Settings::gDebugLogging.load()) {
                spdlog::debug(
                    "[ReStrip] applying actor={} removeCount={} protected41_50_52={}",
                    a_actor->GetName(),
                    wornArmorsToRemove.size(),
                    protectedCount);
            }

            for (auto& [armor, extra] : wornArmorsToRemove) {
                if (!armor) {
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
            }

            return wornArmorsToRemove.size();
        }

        void TryMoveActorToTargetOnce(RE::Actor* a_actor)
        {
            if (!a_actor) {
                return;
            }

            if (!g_state.moveRequested.load() || g_state.moveDone.load()) {
                return;
            }

            auto targetPtr = g_state.moveTarget.get();
            auto* targetRef = targetPtr.get();

            if (!targetRef) {
                spdlog::warn("[Move] target expired or unavailable");
                g_state.moveDone.store(true);
                return;
            }

            a_actor->StopCombat();
            a_actor->InterruptCast(false);

            if (Settings::gDebugLogging.load()) {
                spdlog::debug(
                    "[Move] actor={} target={:08X}",
                    a_actor->GetName(),
                    targetRef->GetFormID());
            }

            a_actor->MoveTo(targetRef);

            g_state.moveDone.store(true);

            spdlog::info("Post-end move applied: actor={} target={:08X}", a_actor->GetName(), targetRef->GetFormID());
        }

        void PollOnMainThread(std::uint32_t a_generation)
        {
            if (!g_state.active.load()) {
                return;
            }

            if (g_state.generation.load() != a_generation) {
                return;
            }

            auto actorPtr = g_state.target.get();
            auto* actor = actorPtr.get();
            if (!actor) {
                spdlog::warn("[ReStrip] actor handle expired");
                g_state.active.store(false);
                return;
            }

            const auto removedCount = ReStripActorKeepSlot50(actor);
            if (removedCount > 0) {
                const int pass = g_state.restripCount.fetch_add(1) + 1;
                spdlog::info(
                    "Post-end re-strip applied: actor={} removed={} pass={}",
                    actor->GetName(), removedCount, pass);
            }
            TryMoveActorToTargetOnce(actor);
        }

        void StartWorker(std::uint32_t a_generation, float a_duration)
        {
            std::thread([a_generation, a_duration]() {
                if (Settings::gDebugLogging.load()) {
                    spdlog::debug("[ReStrip] worker started generation={} duration={:.2f}s", a_generation, a_duration);
                }

                const auto deadline = std::chrono::steady_clock::now() +
                    std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<float>(a_duration));

                auto* task = SKSE::GetTaskInterface();
                if (!task) {
                    spdlog::error("[ReStrip] SKSE task interface unavailable");
                    if (g_state.generation.load() == a_generation) {
                        g_state.active.store(false);
                    }
                    return;
                }

                while (g_state.active.load() && g_state.generation.load() == a_generation) {
                    if (std::chrono::steady_clock::now() >= deadline) {
                        if (g_state.generation.load() == a_generation) {
                            g_state.active.store(false);
                        }
                        break;
                    }

                    task->AddTask([a_generation]() { PollOnMainThread(a_generation); });
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                }

                if (Settings::gDebugLogging.load()) {
                    spdlog::debug("[ReStrip] worker ended generation={}", a_generation);
                }
            }).detach();
        }

        void Begin(RE::Actor* a_actor, float a_duration, RE::TESObjectREFR* a_moveTarget)
        {
            if (!a_actor) {
                spdlog::warn("[ReStrip] Begin called with null actor");
                return;
            }

            std::uint32_t generation = 0;
            float durationSeconds = 1.0f;
            {
                std::scoped_lock lk(g_mutex);

                g_state.target = a_actor->GetHandle();

                float duration = a_duration;
                if (duration <= 0.0f) {
                    duration = 1.0f;
                }
                if (duration < 0.05f) {
                    duration = 0.05f;
                }
                if (duration > 2.0f) {
                    duration = 2.0f;
                }

                g_state.durationSeconds = duration;

                if (a_moveTarget) {
                    g_state.moveTarget = a_moveTarget->GetHandle();
                    g_state.moveRequested.store(true);
                    g_state.moveDone.store(false);
                } else {
                    g_state.moveTarget = {};
                    g_state.moveRequested.store(false);
                    g_state.moveDone.store(true);
                }

                g_state.active.store(true);
                g_state.restripCount.store(0);
                generation = ++g_state.generation;
                if (generation == 0) {
                    generation = ++g_state.generation;
                }
                durationSeconds = g_state.durationSeconds;
            }

            if (Settings::gDebugLogging.load()) {
                spdlog::debug(
                    "[ReStrip] window started actor={} duration={:.2f}s moveTarget={}",
                    a_actor->GetName(),
                    g_state.durationSeconds,
                    a_moveTarget ? fmt::format("{:08X}", a_moveTarget->GetFormID()) : "None");
            }

            StartWorker(generation, durationSeconds);
        }

        void Cancel()
        {
            g_state.active.store(false);
            g_state.moveRequested.store(false);
            g_state.moveDone.store(true);
            g_state.target = {};
            g_state.moveTarget = {};
            auto generation = ++g_state.generation;
            if (generation == 0) {
                ++g_state.generation;
            }
        }

        bool IsActive()
        {
            return g_state.active.load();
        }
    }
}
