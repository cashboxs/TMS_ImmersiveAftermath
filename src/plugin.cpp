#include "IMShared.h"
#include "IMRedressHook.h"
#include "SKSE/API.h"
#include "IMBuildInfo.h"

using namespace TMS::IM;

SKSE_PLUGIN_LOAD(const SKSE::LoadInterface* skse)
{
    if (!skse || skse->IsEditor()) {
        return false;
    }
    SKSE::Init(skse, { .log = false });
    InitLogger();
    spdlog::info("{} v{} build={} loading runtime={} skseRuntime={} kind={} SKSE={} NG=12.1.0",
        TMS::PluginInfo::kName, TMS::PluginInfo::kVersion.string(), TMS::PluginInfo::kBuildVersion,
        REL::Module::get().version().string(), skse->RuntimeVersion().string(),
        REL::Module::IsVR() ? "VR" : (REL::Module::IsAE() ? "AE" : "SE"), REL::Version::unpack(skse->SKSEVersion()).string());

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
            RedressHook::Install();
            spdlog::info("Runtime initialized");
            break;

        case SKSE::MessagingInterface::kNewGame:
        case SKSE::MessagingInterface::kPreLoadGame:
        case SKSE::MessagingInterface::kPostLoadGame:
            RedressHook::MarkTransition(message->type == SKSE::MessagingInterface::kNewGame ? "NewGame" :
                message->type == SKSE::MessagingInterface::kPreLoadGame ? "PreLoadGame" : "PostLoadGame");
            AftercareManager::Cancel();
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
