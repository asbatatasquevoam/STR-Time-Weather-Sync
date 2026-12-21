#pragma once

#include "Version.h"
#include <array>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace STRWeatherSync::Protocol {

    inline constexpr std::array<char, 4> kMagic{ 'S', 'T', 'R', 'W' };
    inline constexpr std::size_t kMaxModNameLen = 64;

    enum class PacketType : std::uint8_t {
        ClientHello = 1,
        WeatherTimeSnapshot = 2,
        DiscoverHost = 3,
        HostAnnounce = 4
    };

    enum SnapshotFlags : std::uint32_t {
        FlagNone = 0,
        FlagHasCurrentWeather = 1u << 0,
        FlagHasLastWeather = 1u << 1,
        FlagHasWorldspace = 1u << 2,
        FlagHasWind = 1u << 3,
        FlagImmediateWeatherChange = 1u << 4
    };

#pragma pack(push, 1)
    struct PacketHeader {
        std::array<char, 4> magic{ kMagic };
        std::uint16_t protocolVersion{ Version::kProtocolVersion };
        std::uint8_t packetType{ 0 };
        std::uint8_t reserved{ 0 };
        std::uint16_t modMajor{ Version::kMajor };
        std::uint16_t modMinor{ Version::kMinor };
        std::uint16_t modPatch{ Version::kPatch };
        std::uint16_t padding{ 0 };
    };

    struct FormRef {
        char pluginName[kMaxModNameLen]{};
        std::uint32_t localFormId{ 0 };

        void Set(std::string_view name, std::uint32_t localId) {
            std::memset(pluginName, 0, sizeof(pluginName));
            const auto copyLen = std::min(name.size(), kMaxModNameLen - 1);
            std::memcpy(pluginName, name.data(), copyLen);
            localFormId = localId;
        }

        [[nodiscard]] std::string_view PluginView() const {
            return std::string_view{ pluginName, strnlen(pluginName, kMaxModNameLen) };
        }

        [[nodiscard]] bool IsValid() const {
            return localFormId != 0 && pluginName[0] != '\0';
        }
    };

    struct ClientHelloPacket {
        PacketHeader header{};
        std::uint32_t clientNonce{ 0 };

        ClientHelloPacket() {
            header.packetType = static_cast<std::uint8_t>(PacketType::ClientHello);
        }
    };

    struct DiscoverHostPacket {
        PacketHeader header{};
        std::uint32_t clientNonce{ 0 };

        DiscoverHostPacket() {
            header.packetType = static_cast<std::uint8_t>(PacketType::DiscoverHost);
        }
    };

    struct HostAnnouncePacket {
        PacketHeader header{};
        std::uint16_t hostPort{ 10579 };
        std::uint16_t reserved{ 0 };

        HostAnnouncePacket() {
            header.packetType = static_cast<std::uint8_t>(PacketType::HostAnnounce);
        }
    };

    struct WeatherTimeSnapshotPacket {
        PacketHeader header{};
        std::uint32_t sequence{ 0 };
        std::uint32_t flags{ FlagNone };

        // Worldspace & Weather (Load-Order Independent)
        FormRef worldspace{};
        FormRef currentWeather{};
        FormRef lastWeather{};
        float currentWeatherPct{ 1.0f };
        std::int32_t skyMode{ 0 };

        // Time & Calendar
        float gameHour{ 12.0f };
        float timeScale{ 20.0f };
        float gameDaysPassed{ 1.0f };
        std::uint32_t gameYear{ 201 };
        std::uint32_t gameMonth{ 7 };
        std::uint32_t gameDay{ 17 };

        // Wind
        float windSpeed{ 0.0f };
        float windAngle{ 0.0f };

        WeatherTimeSnapshotPacket() {
            header.packetType = static_cast<std::uint8_t>(PacketType::WeatherTimeSnapshot);
        }
    };
#pragma pack(pop)

    static_assert(sizeof(PacketHeader) == 16, "PacketHeader must be 16 bytes");
    static_assert(sizeof(WeatherTimeSnapshotPacket) < 512, "Snapshot packet should stay well under Ethernet/ZeroTier MTU");

    inline bool IsHeaderValid(const PacketHeader& hdr) {
        return hdr.magic == kMagic && hdr.protocolVersion == Version::kProtocolVersion;
    }

}
