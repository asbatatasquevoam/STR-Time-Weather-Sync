#include "Network.h"

#include <winsock2.h>
#include <ws2tcpip.h>

namespace STRWeatherSync {

    struct UdpTransport::Impl {
        struct PeerInfo {
            sockaddr_in addr{};
            std::chrono::steady_clock::time_point lastSeen{};
        };

        Config config{};
        SOCKET sock{ INVALID_SOCKET };
        bool wsaInitialized{ false };
        sockaddr_in hostAddr{};

        std::atomic<bool> running{ false };
        std::thread worker;

        mutable std::mutex peerMutex;
        std::unordered_map<std::uint64_t, PeerInfo> peers;

        mutable std::mutex snapshotMutex;
        std::optional<Protocol::WeatherTimeSnapshotPacket> latestSnapshot;
        bool hasUnconsumedSnapshot{ false };
        std::uint32_t lastReceivedSequence{ 0 };
        std::uint32_t clientNonce{ 0 };

        static std::uint64_t MakePeerKey(const sockaddr_in& addr) {
            return (static_cast<std::uint64_t>(addr.sin_addr.S_un.S_addr) << 16) |
                   static_cast<std::uint64_t>(addr.sin_port);
        }

        static std::string FormatAddr(const sockaddr_in& addr) {
            char ipBuf[INET_ADDRSTRLEN]{};
            inet_ntop(AF_INET, &addr.sin_addr, ipBuf, sizeof(ipBuf));
            return std::format("{}:{}", ipBuf, ntohs(addr.sin_port));
        }

        void PollIncoming() {
            std::array<char, 1024> buffer{};

            for (;;) {
                sockaddr_in sender{};
                int senderLen = sizeof(sender);
                const int received = recvfrom(
                    sock,
                    buffer.data(),
                    static_cast<int>(buffer.size()),
                    0,
                    reinterpret_cast<sockaddr*>(&sender),
                    &senderLen);

                if (received <= 0) {
                    break;
                }

                if (static_cast<std::size_t>(received) < sizeof(Protocol::PacketHeader)) {
                    continue;
                }

                Protocol::PacketHeader hdr{};
                std::memcpy(&hdr, buffer.data(), sizeof(hdr));
                if (hdr.magic != Protocol::kMagic) {
                    continue;
                }
                if (hdr.protocolVersion != Version::kProtocolVersion) {
                    logger::warn("Protocol version mismatch from {}: remote v{} vs local v{} (remote mod {}.{}.{}).",
                        FormatAddr(sender), hdr.protocolVersion, Version::kProtocolVersion,
                        hdr.modMajor, hdr.modMinor, hdr.modPatch);
                    continue;
                }

                const auto type = static_cast<Protocol::PacketType>(hdr.packetType);
                if (config.mode == SyncMode::Host && type == Protocol::PacketType::ClientHello) {
                    const auto key = MakePeerKey(sender);
                    std::scoped_lock lock(peerMutex);
                    const bool isNew = !peers.contains(key);
                    peers[key] = PeerInfo{ sender, std::chrono::steady_clock::now() };
                    if (isNew) {
                        logger::info("Client connected from {} (mod v{}.{}.{}). Active peers: {}",
                            FormatAddr(sender), hdr.modMajor, hdr.modMinor, hdr.modPatch, peers.size());
                    }
                } else if (config.mode == SyncMode::Client &&
                           type == Protocol::PacketType::WeatherTimeSnapshot &&
                           static_cast<std::size_t>(received) >= sizeof(Protocol::WeatherTimeSnapshotPacket)) {
                    Protocol::WeatherTimeSnapshotPacket snap{};
                    std::memcpy(&snap, buffer.data(), sizeof(snap));

                    std::scoped_lock lock(snapshotMutex);
                    if (snap.sequence >= lastReceivedSequence || (lastReceivedSequence - snap.sequence) > 10000) {
                        lastReceivedSequence = snap.sequence;
                        latestSnapshot = snap;
                        hasUnconsumedSnapshot = true;
                    }
                }
            }
        }

        void PruneExpiredPeers() {
            const auto now = std::chrono::steady_clock::now();
            std::scoped_lock lock(peerMutex);
            for (auto it = peers.begin(); it != peers.end();) {
                const auto ageMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - it->second.lastSeen).count();
                if (ageMs > static_cast<long long>(config.peerTimeoutMs)) {
                    logger::info("Client {} timed out after {} ms.", FormatAddr(it->second.addr), ageMs);
                    it = peers.erase(it);
                } else {
                    ++it;
                }
            }
        }

        void SendClientHello() {
            if (sock == INVALID_SOCKET) return;
            Protocol::ClientHelloPacket pkt{};
            pkt.clientNonce = clientNonce;
            sendto(
                sock,
                reinterpret_cast<const char*>(&pkt),
                static_cast<int>(sizeof(pkt)),
                0,
                reinterpret_cast<const sockaddr*>(&hostAddr),
                sizeof(hostAddr));
        }

        void WorkerLoop() {
            auto lastHeartbeat = std::chrono::steady_clock::now() - std::chrono::seconds(10);
            auto lastPrune = std::chrono::steady_clock::now();

            while (running.load()) {
                PollIncoming();

                const auto now = std::chrono::steady_clock::now();
                if (config.mode == SyncMode::Client) {
                    if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastHeartbeat).count() >=
                        static_cast<long long>(config.clientHeartbeatMs)) {
                        SendClientHello();
                        lastHeartbeat = now;
                    }
                } else if (config.mode == SyncMode::Host) {
                    if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastPrune).count() >= 3000) {
                        PruneExpiredPeers();
                        lastPrune = now;
                    }
                }

                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
        }
    };

    UdpTransport::UdpTransport() : _impl(std::make_unique<Impl>()) {}

    UdpTransport::~UdpTransport() {
        Stop();
    }

    bool UdpTransport::Start(const Config& config) {
        Stop();
        _impl->config = config;

        if (_impl->config.mode == SyncMode::Disabled) {
            logger::info("STRTimeWeatherSync is disabled in INI (Mode=Disabled).");
            return false;
        }

        WSADATA wsaData{};
        if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
            logger::error("WSAStartup failed with error {}", WSAGetLastError());
            return false;
        }
        _impl->wsaInitialized = true;

        _impl->sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (_impl->sock == INVALID_SOCKET) {
            logger::error("Failed to create UDP socket: {}", WSAGetLastError());
            Stop();
            return false;
        }

        u_long nonBlocking = 1;
        if (ioctlsocket(_impl->sock, FIONBIO, &nonBlocking) != 0) {
            logger::error("Failed to set non-blocking mode on UDP socket: {}", WSAGetLastError());
            Stop();
            return false;
        }

        if (_impl->config.mode == SyncMode::Host) {
            sockaddr_in bindAddr{};
            bindAddr.sin_family = AF_INET;
            bindAddr.sin_port = htons(_impl->config.port);
            if (_impl->config.bindAddress.empty() || _impl->config.bindAddress == "0.0.0.0") {
                bindAddr.sin_addr.S_un.S_addr = INADDR_ANY;
            } else if (inet_pton(AF_INET, _impl->config.bindAddress.c_str(), &bindAddr.sin_addr) != 1) {
                logger::error("Invalid BindAddress '{}', falling back to 0.0.0.0", _impl->config.bindAddress);
                bindAddr.sin_addr.S_un.S_addr = INADDR_ANY;
            }

            if (bind(_impl->sock, reinterpret_cast<const sockaddr*>(&bindAddr), sizeof(bindAddr)) == SOCKET_ERROR) {
                logger::error("Failed to bind UDP Host socket on {}:{}: WSA error {}",
                    _impl->config.bindAddress, _impl->config.port, WSAGetLastError());
                Stop();
                return false;
            }

            logger::info("UDP Host listening on {}:{} (ready for ZeroTier/LAN clients).",
                _impl->config.bindAddress, _impl->config.port);
        } else if (_impl->config.mode == SyncMode::Client) {
            _impl->hostAddr = {};
            _impl->hostAddr.sin_family = AF_INET;
            _impl->hostAddr.sin_port = htons(_impl->config.port);
            if (inet_pton(AF_INET, _impl->config.hostIP.c_str(), &_impl->hostAddr.sin_addr) != 1) {
                logger::error("Invalid HostIP '{}' in STRTimeWeatherSync.ini. Set the Host's ZeroTier IPv4 address.",
                    _impl->config.hostIP);
                Stop();
                return false;
            }

            _impl->clientNonce = static_cast<std::uint32_t>(
                std::chrono::steady_clock::now().time_since_epoch().count() & 0xFFFFFFFFu);

            logger::info("UDP Client configured to sync with Host {}:{} (ZeroTier/LAN).",
                _impl->config.hostIP, _impl->config.port);
        }

        _impl->running.store(true);
        _impl->worker = std::thread(&Impl::WorkerLoop, _impl.get());
        return true;
    }

    void UdpTransport::Stop() {
        _impl->running.store(false);
        if (_impl->worker.joinable()) {
            _impl->worker.join();
        }
        if (_impl->sock != INVALID_SOCKET) {
            closesocket(_impl->sock);
            _impl->sock = INVALID_SOCKET;
        }
        if (_impl->wsaInitialized) {
            WSACleanup();
            _impl->wsaInitialized = false;
        }
        {
            std::scoped_lock lock(_impl->peerMutex);
            _impl->peers.clear();
        }
    }

    void UdpTransport::BroadcastSnapshot(const Protocol::WeatherTimeSnapshotPacket& packet) {
        if (_impl->sock == INVALID_SOCKET || _impl->config.mode != SyncMode::Host) return;

        std::vector<sockaddr_in> targets;
        {
            std::scoped_lock lock(_impl->peerMutex);
            targets.reserve(_impl->peers.size());
            for (const auto& [_, peer] : _impl->peers) {
                targets.push_back(peer.addr);
            }
        }

        for (const auto& addr : targets) {
            sendto(
                _impl->sock,
                reinterpret_cast<const char*>(&packet),
                static_cast<int>(sizeof(packet)),
                0,
                reinterpret_cast<const sockaddr*>(&addr),
                sizeof(addr));
        }
    }

    std::optional<Protocol::WeatherTimeSnapshotPacket> UdpTransport::ConsumeLatestSnapshot() {
        std::scoped_lock lock(_impl->snapshotMutex);
        if (!_impl->hasUnconsumedSnapshot || !_impl->latestSnapshot.has_value()) {
            return std::nullopt;
        }
        _impl->hasUnconsumedSnapshot = false;
        return _impl->latestSnapshot;
    }

    std::optional<Protocol::WeatherTimeSnapshotPacket> UdpTransport::PeekLatestSnapshot() const {
        std::scoped_lock lock(_impl->snapshotMutex);
        return _impl->latestSnapshot;
    }

    std::size_t UdpTransport::GetConnectedPeerCount() const {
        std::scoped_lock lock(_impl->peerMutex);
        return _impl->peers.size();
    }

    bool UdpTransport::IsRunning() const {
        return _impl->running.load();
    }

}
