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
    std::filesystem::path GameRelativePath(std::string_view a_relative)
    {
        return (std::filesystem::current_path() / std::filesystem::path(a_relative)).lexically_normal();
    }

    void InitLogger()
    {
        try {
            auto logDir = SKSE::log::log_directory();
            if (!logDir) {
                return;
            }

            *logDir /= "TMS_ImmersiveAftermath.log";
            auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(logDir->string(), true);
            auto logger = std::make_shared<spdlog::logger>("global", std::move(sink));

            spdlog::set_default_logger(std::move(logger));
            spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] %v");
            spdlog::set_level(spdlog::level::info);
            spdlog::flush_on(spdlog::level::info);
            const auto version = REL::Module::get().version();
            spdlog::info("============================================================");
            spdlog::info("{} | Skyrim {} | Logging initial=info", kPluginName, version.string());
            spdlog::info("Logger path='{}'", logDir->string());
            spdlog::info("============================================================");
        } catch (const std::exception&) {
            RE::DebugNotification("TMS Immersive Aftermath: logger init failed");
        }
    }

    void ApplyLogLevel(bool a_debug)
    {
        spdlog::set_level(a_debug ? spdlog::level::debug : spdlog::level::info);
        spdlog::flush_on(spdlog::level::info);
    }


}
