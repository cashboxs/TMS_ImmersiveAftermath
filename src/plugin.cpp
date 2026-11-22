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


using namespace TMS::IM;

SKSEPluginLoad(const SKSE::LoadInterface* skse)
{
    SKSE::Init(skse);
    InitLogger();
    spdlog::info("Plugin load begin");

    auto* papyrus = SKSE::GetPapyrusInterface();
    if (!papyrus) {
        spdlog::critical("Failed to get Papyrus interface");
        return false;
    }
    papyrus->Register(RegisterPapyrus);

    auto* messaging = SKSE::GetMessagingInterface();
    if (!messaging) {
        spdlog::critical("Failed to get messaging interface");
        return false;
    }

    const bool registered = messaging->RegisterListener([](SKSE::MessagingInterface::Message* message) {
        if (!message) {
            return;
        }

        switch (message->type) {
        case SKSE::MessagingInterface::kDataLoaded:
            Settings::Load();
            BathDialogue::Load();
            SubtitleUI::Register();
            Menu::Register();
            spdlog::info("Runtime initialized");
            break;

        case SKSE::MessagingInterface::kNewGame:
        case SKSE::MessagingInterface::kPreLoadGame:
        case SKSE::MessagingInterface::kPostLoadGame:
            ReStripManager::Cancel();
            BathDialogue::Stop();
            SubtitleUI::Hide("GameTransition");
            break;

        default:
            break;
        }
    });

    if (!registered) {
        spdlog::critical("Failed to register messaging listener");
        return false;
    }

    spdlog::info("Plugin load success");
    return true;
}
