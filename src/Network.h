#pragma once

#include "Config.h"
#include "Protocol.h"
#include <memory>
#include <optional>

namespace STRWeatherSync {

    class UdpTransport {
    public:
        UdpTransport();
        ~UdpTransport();

        UdpTransport(const UdpTransport&) = delete;
        UdpTransport& operator=(const UdpTransport&) = delete;

        bool Start(const Config& config);
        void Stop();

        void BroadcastSnapshot(const Protocol::WeatherTimeSnapshotPacket& packet);

        [[nodiscard]] std::optional<Protocol::WeatherTimeSnapshotPacket> ConsumeLatestSnapshot();
        [[nodiscard]] std::optional<Protocol::WeatherTimeSnapshotPacket> PeekLatestSnapshot() const;

        [[nodiscard]] std::size_t GetConnectedPeerCount() const;
        [[nodiscard]] bool IsRunning() const;
        [[nodiscard]] SyncMode GetEffectiveMode() const;
        [[nodiscard]] bool IsHostConnected() const;

        static bool IsLocalSTRServerRunning();

    private:
        struct Impl;
        std::unique_ptr<Impl> _impl;
    };

}
