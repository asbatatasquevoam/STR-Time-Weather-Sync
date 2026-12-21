#pragma once

#include "Config.h"
#include "Protocol.h"

namespace STRWeatherSync {

    class UdpTransport {
    public:
        UdpTransport() = default;
        ~UdpTransport();

        UdpTransport(const UdpTransport&) = delete;
        UdpTransport& operator=(const UdpTransport&) = delete;

        bool Start(const Config& config);
        void Stop();

        // Host API: broadcast snapshot to all active ZeroTier/LAN clients
        void BroadcastSnapshot(const Protocol::WeatherTimeSnapshotPacket& packet);

        // Client API: retrieve the most recently received snapshot
        [[nodiscard]] std::optional<Protocol::WeatherTimeSnapshotPacket> ConsumeLatestSnapshot();
        [[nodiscard]] std::optional<Protocol::WeatherTimeSnapshotPacket> PeekLatestSnapshot() const;

        [[nodiscard]] std::size_t GetConnectedPeerCount() const;
        [[nodiscard]] bool IsRunning() const { return _running.load(); }

    private:
        struct PeerInfo {
            sockaddr_in addr{};
            std::chrono::steady_clock::time_point lastSeen{};
        };

        void WorkerLoop();
        void PollIncoming();
        void PruneExpiredPeers();
        void SendClientHello();

        static std::uint64_t MakePeerKey(const sockaddr_in& addr);
        static std::string FormatAddr(const sockaddr_in& addr);

        Config _config{};
        SOCKET _socket{ INVALID_SOCKET };
        bool _wsaInitialized{ false };
        sockaddr_in _hostAddr{};

        std::atomic<bool> _running{ false };
        std::thread _worker;

        mutable std::mutex _peerMutex;
        std::unordered_map<std::uint64_t, PeerInfo> _peers;

        mutable std::mutex _snapshotMutex;
        std::optional<Protocol::WeatherTimeSnapshotPacket> _latestSnapshot;
        bool _hasUnconsumedSnapshot{ false };
        std::uint32_t _lastReceivedSequence{ 0 };
        std::uint32_t _clientNonce{ 0 };
    };

}
