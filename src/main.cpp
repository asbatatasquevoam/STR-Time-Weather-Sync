#include "Config.h"
#include "SkySync.h"
#include "Version.h"

namespace {

    void SetupLogging(bool debugEnabled) {
        auto logDir = SKSE::log::log_directory();
        if (!logDir) {
            return;
        }

        *logDir /= std::format("{}.log", STRWeatherSync::Version::kPluginName);
        auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(logDir->string(), true);
        auto log = std::make_shared<spdlog::logger>("global log", std::move(sink));

        const auto level = debugEnabled ? spdlog::level::debug : spdlog::level::info;
        log->set_level(level);
        log->flush_on(level);

        spdlog::set_default_logger(std::move(log));
        spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] %v");
    }

    void OnSKSEMessage(SKSE::MessagingInterface::Message* message) {
        if (!message) {
            return;
        }

        switch (message->type) {
            case SKSE::MessagingInterface::kDataLoaded: {
                const auto iniPath = STRWeatherSync::Config::GetDefaultIniPath();
                const auto cfg = STRWeatherSync::Config::LoadFromFile(iniPath);
                if (cfg.debugLogging) {
                    spdlog::set_level(spdlog::level::debug);
                    spdlog::flush_on(spdlog::level::debug);
                }
                STRWeatherSync::SkySyncManager::GetSingleton().Initialize(cfg);
                break;
            }
            case SKSE::MessagingInterface::kPostLoadGame:
            case SKSE::MessagingInterface::kNewGame: {
                STRWeatherSync::SkySyncManager::GetSingleton().OnGameLoaded();
                break;
            }
            default:
                break;
        }
    }

}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse) {
    SKSE::Init(a_skse);
    SetupLogging(false);

    logger::info("{} v{} (Protocol v{}) loading...",
        STRWeatherSync::Version::kPluginName,
        STRWeatherSync::Version::kFullString,
        STRWeatherSync::Version::kProtocolVersion);

    if (auto* messaging = SKSE::GetMessagingInterface()) {
        messaging->RegisterListener(OnSKSEMessage);
    } else {
        logger::error("Failed to acquire SKSE MessagingInterface.");
        return false;
    }

    return true;
}
