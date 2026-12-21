#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace STRWeatherSync {

    enum class SyncMode : std::uint8_t {
        Disabled = 0,
        Host = 1,
        Client = 2,
        Auto = 3
    };

    struct Config {
        // [Network]
        SyncMode mode{ SyncMode::Auto };
        std::string bindAddress{ "0.0.0.0" };
        std::string hostIP{ "" };
        bool autoDiscoverHost{ true };
        std::uint16_t port{ 10579 };
        std::uint32_t syncIntervalMs{ 500 };
        std::uint32_t clientHeartbeatMs{ 2000 };
        std::uint32_t discoveryIntervalMs{ 2000 };
        std::uint32_t peerTimeoutMs{ 15000 };

        // [Sync]
        bool syncWeather{ true };
        bool syncWeatherTransition{ true };
        bool syncTime{ true };
        bool syncCalendar{ true };
        bool syncWind{ true };
        bool requireSameWorldspace{ true };
        bool reapplyOnCellLoad{ true };

        // [Time]
        float softSyncThresholdMinutes{ 5.0f };
        float ignoreDriftMinutes{ 0.35f };
        float maxSoftTimeScaleMultiplier{ 2.0f };

        // [Logging]
        bool debugLogging{ false };

        static Config LoadFromFile(const std::filesystem::path& path);
        static std::filesystem::path GetDefaultIniPath();
    };

}
