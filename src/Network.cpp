#include "Network.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <tlhelp32.h>

namespace STRWeatherSync {

    bool UdpTransport::IsLocalSTRServerRunning() {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE) {
            return false;
        }

        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        bool found = false;

        if (Process32FirstW(snapshot, &entry)) {
            do {
                if (_wcsicmp(entry.szExeFile, L"SkyrimTogetherServer.exe") == 0) {
                    found = true;
                    break;
                }
            } while (Process32NextW(snapshot, &entry));
        }

        CloseHandle(snapshot);
        return found;
    }

    struct UdpTransport::Impl {
        struct PeerInfo {
            sockaddr_in addr{};
            std::chrono::steady_clock::time_point lastSeen{};
        };

        Config config{};
        SyncMode effectiveMode{ SyncMode::Disabled };
        SOCKET sock{ INVALID_SOCKET };
        bool wsaInitialized{ false };

        sockaddr_in hostAddr{};
        bool hasManualHost{ false };
        std::atomic<bool> hostDiscovered{ false };
        std::chrono::steady_clock::time_point lastHostPacketTime{};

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

        static std::vector<std::uint32_t> CollectSubnetBroadcastAddrs() {
            std::vector<std::uint32_t> targets;
            targets.push_back(INADDR_BROADCAST);  // 255.255.255.255

            ULONG bufLen = 16384;
            std::vector<std::uint8_t> buffer(bufLen);
            auto* adapterInfo = reinterpret_cast<PIP_ADAPTER_INFO>(buffer.data());

            DWORD ret = GetAdaptersInfo(adapterInfo, &bufLen);
            if (ret == ERROR_BUFFER_OVERFLOW) {
                buffer.resize(bufLen);
                adapterInfo = reinterpret_cast<PIP_ADAPTER_INFO>(buffer.data());
                ret = GetAdaptersInfo(adapterInfo, &bufLen);
            }

            if (ret == NO_ERROR) {
                for (auto* adapter = adapterInfo; adapter != nullptr; adapter = adapter->Next) {
                    for (auto* ipEntry = &adapter->IpAddressList; ipEntry != nullptr; ipEntry = ipEntry->Next) {
                        in_addr ip{};
                        in_addr mask{};
                        if (inet_pton(AF_INET, ipEntry->IpAddress.String, &ip) != 1 ||
                            inet_pton(AF_INET, ipEntry->IpMask.String, &mask) != 1) {
                            continue;
                        }
                        if (ip.S_un.S_addr == 0 || mask.S_un.S_addr == 0) {
                            continue;
                        }
                        // Skip loopback 127.x.x.x
                        if ((ip.S_un.S_addr & 0xFFu) == 127u) {
                            continue;
                        }
                        const std::uint32_t bcast = ip.S_un.S_addr | (~mask.S_un.S_addr);
                        if (std::find(targets.begin(), targets.end(), bcast) == targets.end()) {
                            targets.push_back(bcast);
                        }
                    }
                }
            }

            return targets;
        }

        void SendDiscoveryBroadcast() {
            if (sock == INVALID_SOCKET) return;

            Protocol::DiscoverHostPacket pkt{};
            pkt.clientNonce = clientNonce;

            const auto targets = CollectSubnetBroadcastAddrs();
            for (const auto bcastIp : targets) {
                sockaddr_in dst{};
                dst.sin_family = AF_INET;
                dst.sin_port = htons(config.port);
                dst.sin_addr.S_un.S_addr = bcastIp;

                sendto(
                    sock,
                    reinterpret_cast<const char*>(&pkt),
                    static_cast<int>(sizeof(pkt)),
                    0,
                    reinterpret_cast<const sockaddr*>(&dst),
                    sizeof(dst));
            }
        }

        void SendHostAnnounce(const sockaddr_in& target) {
            if (sock == INVALID_SOCKET) return;
            Protocol::HostAnnouncePacket pkt{};
            pkt.hostPort = config.port;
            sendto(
                sock,
                reinterpret_cast<const char*>(&pkt),
                static_cast<int>(sizeof(pkt)),
                0,
                reinterpret_cast<const sockaddr*>(&target),
                sizeof(target));
        }

        void RegisterPeer(const sockaddr_in& sender, const Protocol::PacketHeader& hdr) {
            const auto key = MakePeerKey(sender);
            std::scoped_lock lock(peerMutex);
            const bool isNew = !peers.contains(key);
            peers[key] = PeerInfo{ sender, std::chrono::steady_clock::now() };
            if (isNew) {
                logger::info("Client connected from {} (mod v{}.{}.{}). Active peers: {}",
                    FormatAddr(sender), hdr.modMajor, hdr.modMinor, hdr.modPatch, peers.size());
            }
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
                if (effectiveMode == SyncMode::Host) {
                    if (type == Protocol::PacketType::ClientHello) {
                        RegisterPeer(sender, hdr);
                    } else if (type == Protocol::PacketType::DiscoverHost) {
                        RegisterPeer(sender, hdr);
                        SendHostAnnounce(sender);
                        if (config.debugLogging) {
                            logger::debug("Answered DiscoverHost broadcast from {}.", FormatAddr(sender));
                        }
                    }
                } else if (effectiveMode == SyncMode::Client) {
                    if (type == Protocol::PacketType::HostAnnounce) {
                        const bool wasConnected = hostDiscovered.exchange(true);
                        hostAddr = sender;
                        lastHostPacketTime = std::chrono::steady_clock::now();
                        if (!wasConnected) {
                            logger::info("Auto-discovered Host at {} (ZeroTier/LAN)!", FormatAddr(sender));
                        }
                        SendClientHello();
                    } else if (type == Protocol::PacketType::WeatherTimeSnapshot &&
                               static_cast<std::size_t>(received) >= sizeof(Protocol::WeatherTimeSnapshotPacket)) {
                        Protocol::WeatherTimeSnapshotPacket snap{};
                        std::memcpy(&snap, buffer.data(), sizeof(snap));

                        if (!hostDiscovered.exchange(true)) {
                            hostAddr = sender;
                            logger::info("Connected to Host at {}.", FormatAddr(sender));
                        }
                        lastHostPacketTime = std::chrono::steady_clock::now();

                        std::scoped_lock lock(snapshotMutex);
                        if (snap.sequence >= lastReceivedSequence || (lastReceivedSequence - snap.sequence) > 10000) {
                            lastReceivedSequence = snap.sequence;
                            latestSnapshot = snap;
                            hasUnconsumedSnapshot = true;
                        }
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
            if (!hasManualHost && !hostDiscovered.load()) return;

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
            auto lastDiscovery = std::chrono::steady_clock::now() - std::chrono::seconds(10);
            auto lastPrune = std::chrono::steady_clock::now();

            while (running.load()) {
                PollIncoming();

                const auto now = std::chrono::steady_clock::now();
                if (effectiveMode == SyncMode::Client) {
                    // If a previously discovered host stopped responding, re-enter discovery
                    if (hostDiscovered.load() && !hasManualHost) {
                        const auto silentMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastHostPacketTime).count();
                        if (silentMs > static_cast<long long>(config.peerTimeoutMs)) {
                            hostDiscovered.store(false);
                            logger::info("Host went silent for {} ms; resuming ZeroTier/LAN auto-discovery.", silentMs);
                        }
                    }

                    if (hasManualHost || hostDiscovered.load()) {
                        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastHeartbeat).count() >=
                            static_cast<long long>(config.clientHeartbeatMs)) {
                            SendClientHello();
                            lastHeartbeat = now;
                        }
                    }

                    if (config.autoDiscoverHost && !hostDiscovered.load()) {
                        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastDiscovery).count() >=
                            static_cast<long long>(config.discoveryIntervalMs)) {
                            SendDiscoveryBroadcast();
                            lastDiscovery = now;
                        }
                    }
                } else if (effectiveMode == SyncMode::Host) {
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
            _impl->effectiveMode = SyncMode::Disabled;
            logger::info("STRTimeWeatherSync is disabled in INI (Mode=Disabled).");
            return false;
        }

        if (_impl->config.mode == SyncMode::Auto) {
            if (IsLocalSTRServerRunning()) {
                _impl->effectiveMode = SyncMode::Host;
                logger::info("Mode=Auto detected local SkyrimTogetherServer.exe -> starting as HOST.");
            } else {
                _impl->effectiveMode = SyncMode::Client;
                _impl->config.autoDiscoverHost = true;
                logger::info("Mode=Auto did not detect local SkyrimTogetherServer.exe -> starting as CLIENT (ZeroTier/LAN auto-discovery enabled).");
            }
        } else {
            _impl->effectiveMode = _impl->config.mode;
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

        if (_impl->effectiveMode == SyncMode::Host) {
            BOOL reuse = TRUE;
            setsockopt(_impl->sock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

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

            logger::info("UDP Host listening on {}:{} (ready for ZeroTier/LAN clients and auto-discovery).",
                _impl->config.bindAddress, _impl->config.port);
        } else if (_impl->effectiveMode == SyncMode::Client) {
            BOOL enableBroadcast = TRUE;
            setsockopt(_impl->sock, SOL_SOCKET, SO_BROADCAST,
                reinterpret_cast<const char*>(&enableBroadcast), sizeof(enableBroadcast));

            _impl->hostAddr = {};
            _impl->hasManualHost = false;
            _impl->hostDiscovered.store(false);

            if (!_impl->config.hostIP.empty()) {
                _impl->hostAddr.sin_family = AF_INET;
                _impl->hostAddr.sin_port = htons(_impl->config.port);
                if (inet_pton(AF_INET, _impl->config.hostIP.c_str(), &_impl->hostAddr.sin_addr) == 1) {
                    _impl->hasManualHost = true;
                    logger::info("UDP Client targeting configured Host {}:{} (auto-discovery={}).",
                        _impl->config.hostIP, _impl->config.port, _impl->config.autoDiscoverHost);
                } else {
                    logger::warn("Invalid HostIP '{}'; relying on ZeroTier/LAN auto-discovery.", _impl->config.hostIP);
                    _impl->config.autoDiscoverHost = true;
                }
            } else {
                logger::info("UDP Client searching for Host on port {} via ZeroTier/LAN broadcast (Plug & Play).",
                    _impl->config.port);
            }

            _impl->clientNonce = static_cast<std::uint32_t>(
                std::chrono::steady_clock::now().time_since_epoch().count() & 0xFFFFFFFFu);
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
        _impl->hostDiscovered.store(false);
        {
            std::scoped_lock lock(_impl->peerMutex);
            _impl->peers.clear();
        }
    }

    void UdpTransport::BroadcastSnapshot(const Protocol::WeatherTimeSnapshotPacket& packet) {
        if (_impl->sock == INVALID_SOCKET || _impl->effectiveMode != SyncMode::Host) return;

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

    SyncMode UdpTransport::GetEffectiveMode() const {
        return _impl->effectiveMode;
    }

    bool UdpTransport::IsHostConnected() const {
        return _impl->hostDiscovered.load();
    }

}
