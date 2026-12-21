#include "Network.h"

namespace STRWeatherSync {

    UdpTransport::~UdpTransport() {
        Stop();
    }

    std::uint64_t UdpTransport::MakePeerKey(const sockaddr_in& addr) {
        return (static_cast<std::uint64_t>(addr.sin_addr.S_un.S_addr) << 16) | static_cast<std::uint64_t>(addr.sin_port);
    }

    std::string UdpTransport::FormatAddr(const sockaddr_in& addr) {
        char ipBuf[INET_ADDRSTRLEN]{};
        inet_ntop(AF_INET, &addr.sin_addr, ipBuf, sizeof(ipBuf));
        return fmt::format("{}:{}", ipBuf, ntohs(addr.sin_port));
    }

    bool UdpTransport::Start(const Config& config) {
        Stop();
        _config = config;

        if (_config.mode == SyncMode::Disabled) {
            logger::info("STRTimeWeatherSync is disabled in INI (Mode=Disabled).");
            return false;
        }

        WSADATA wsaData{};
        if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
            logger::error("WSAStartup failed with error {}", WSAGetLastError());
            return false;
        }
        _wsaInitialized = true;

        _socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (_socket == INVALID_SOCKET) {
            logger::error("Failed to create UDP socket: {}", WSAGetLastError());
            Stop();
            return false;
        }

        u_long nonBlocking = 1;
        if (ioctlsocket(_socket, FIONBIO, &nonBlocking) != 0) {
            logger::error("Failed to set non-blocking mode on UDP socket: {}", WSAGetLastError());
            Stop();
            return false;
        }

        if (_config.mode == SyncMode::Host) {
            sockaddr_in bindAddr{};
            bindAddr.sin_family = AF_INET;
            bindAddr.sin_port = htons(_config.port);
            if (_config.bindAddress.empty() || _config.bindAddress == "0.0.0.0") {
                bindAddr.sin_addr.S_un.S_addr = INADDR_ANY;
            } else if (inet_pton(AF_INET, _config.bindAddress.c_str(), &bindAddr.sin_addr) != 1) {
                logger::error("Invalid BindAddress '{}', falling back to 0.0.0.0", _config.bindAddress);
                bindAddr.sin_addr.S_un.S_addr = INADDR_ANY;
            }

            if (bind(_socket, reinterpret_cast<const sockaddr*>(&bindAddr), sizeof(bindAddr)) == SOCKET_ERROR) {
                logger::error("Failed to bind UDP Host socket on {}:{}: WSA error {}",
                    _config.bindAddress, _config.port, WSAGetLastError());
                Stop();
                return false;
            }

            logger::info("UDP Host listening on {}:{} (ready for ZeroTier/LAN clients).",
                _config.bindAddress, _config.port);
        } else if (_config.mode == SyncMode::Client) {
            _hostAddr = {};
            _hostAddr.sin_family = AF_INET;
            _hostAddr.sin_port = htons(_config.port);
            if (inet_pton(AF_INET, _config.hostIP.c_str(), &_hostAddr.sin_addr) != 1) {
                logger::error("Invalid HostIP '{}' in STRTimeWeatherSync.ini. Set the Host's ZeroTier IPv4 address.", _config.hostIP);
                Stop();
                return false;
            }

            _clientNonce = static_cast<std::uint32_t>(
                std::chrono::steady_clock::now().time_since_epoch().count() & 0xFFFFFFFFu);

            logger::info("UDP Client configured to sync with Host {}:{} (ZeroTier/LAN).",
                _config.hostIP, _config.port);
        }

        _running.store(true);
        _worker = std::thread(&UdpTransport::WorkerLoop, this);
        return true;
    }

    void UdpTransport::Stop() {
        _running.store(false);
        if (_worker.joinable()) {
            _worker.join();
        }
        if (_socket != INVALID_SOCKET) {
            closesocket(_socket);
            _socket = INVALID_SOCKET;
        }
        if (_wsaInitialized) {
            WSACleanup();
            _wsaInitialized = false;
        }
        {
            std::scoped_lock lock(_peerMutex);
            _peers.clear();
        }
    }

    void UdpTransport::WorkerLoop() {
        auto lastHeartbeat = std::chrono::steady_clock::now() - std::chrono::seconds(10);
        auto lastPrune = std::chrono::steady_clock::now();

        while (_running.load()) {
            PollIncoming();

            const auto now = std::chrono::steady_clock::now();
            if (_config.mode == SyncMode::Client) {
                if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastHeartbeat).count() >=
                    static_cast<long long>(_config.clientHeartbeatMs)) {
                    SendClientHello();
                    lastHeartbeat = now;
                }
            } else if (_config.mode == SyncMode::Host) {
                if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastPrune).count() >= 3000) {
                    PruneExpiredPeers();
                    lastPrune = now;
                }
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
    }

    void UdpTransport::PollIncoming() {
        std::array<char, 1024> buffer{};

        for (;;) {
            sockaddr_in sender{};
            int senderLen = sizeof(sender);
            const int received = recvfrom(
                _socket,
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
            if (_config.mode == SyncMode::Host && type == Protocol::PacketType::ClientHello) {
                const auto key = MakePeerKey(sender);
                std::scoped_lock lock(_peerMutex);
                const bool isNew = !_peers.contains(key);
                _peers[key] = PeerInfo{ sender, std::chrono::steady_clock::now() };
                if (isNew) {
                    logger::info("Client connected from {} (mod v{}.{}.{}). Active peers: {}",
                        FormatAddr(sender), hdr.modMajor, hdr.modMinor, hdr.modPatch, _peers.size());
                }
            } else if (_config.mode == SyncMode::Client &&
                       type == Protocol::PacketType::WeatherTimeSnapshot &&
                       static_cast<std::size_t>(received) >= sizeof(Protocol::WeatherTimeSnapshotPacket)) {
                Protocol::WeatherTimeSnapshotPacket snap{};
                std::memcpy(&snap, buffer.data(), sizeof(snap));

                std::scoped_lock lock(_snapshotMutex);
                if (snap.sequence >= _lastReceivedSequence || (_lastReceivedSequence - snap.sequence) > 10000) {
                    _lastReceivedSequence = snap.sequence;
                    _latestSnapshot = snap;
                    _hasUnconsumedSnapshot = true;
                }
            }
        }
    }

    void UdpTransport::PruneExpiredPeers() {
        const auto now = std::chrono::steady_clock::now();
        std::scoped_lock lock(_peerMutex);
        for (auto it = _peers.begin(); it != _peers.end();) {
            const auto ageMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - it->second.lastSeen).count();
            if (ageMs > static_cast<long long>(_config.peerTimeoutMs)) {
                logger::info("Client {} timed out after {} ms.", FormatAddr(it->second.addr), ageMs);
                it = _peers.erase(it);
            } else {
                ++it;
            }
        }
    }

    void UdpTransport::SendClientHello() {
        if (_socket == INVALID_SOCKET) return;
        Protocol::ClientHelloPacket pkt{};
        pkt.clientNonce = _clientNonce;
        sendto(
            _socket,
            reinterpret_cast<const char*>(&pkt),
            static_cast<int>(sizeof(pkt)),
            0,
            reinterpret_cast<const sockaddr*>(&_hostAddr),
            sizeof(_hostAddr));
    }

    void UdpTransport::BroadcastSnapshot(const Protocol::WeatherTimeSnapshotPacket& packet) {
        if (_socket == INVALID_SOCKET || _config.mode != SyncMode::Host) return;

        std::vector<sockaddr_in> targets;
        {
            std::scoped_lock lock(_peerMutex);
            targets.reserve(_peers.size());
            for (const auto& [_, peer] : _peers) {
                targets.push_back(peer.addr);
            }
        }

        for (const auto& addr : targets) {
            sendto(
                _socket,
                reinterpret_cast<const char*>(&packet),
                static_cast<int>(sizeof(packet)),
                0,
                reinterpret_cast<const sockaddr*>(&addr),
                sizeof(addr));
        }
    }

    std::optional<Protocol::WeatherTimeSnapshotPacket> UdpTransport::ConsumeLatestSnapshot() {
        std::scoped_lock lock(_snapshotMutex);
        if (!_hasUnconsumedSnapshot || !_latestSnapshot.has_value()) {
            return std::nullopt;
        }
        _hasUnconsumedSnapshot = false;
        return _latestSnapshot;
    }

    std::optional<Protocol::WeatherTimeSnapshotPacket> UdpTransport::PeekLatestSnapshot() const {
        std::scoped_lock lock(_snapshotMutex);
        return _latestSnapshot;
    }

    std::size_t UdpTransport::GetConnectedPeerCount() const {
        std::scoped_lock lock(_peerMutex);
        return _peers.size();
    }

}
