#pragma once

#include "Config.h"
#include "FormResolver.h"
#include "Network.h"

namespace STRWeatherSync {

    class SkySyncManager : public RE::BSTEventSink<RE::TESCellFullyLoadedEvent> {
    public:
        static SkySyncManager& GetSingleton();

        void Initialize(const Config& config);
        void Shutdown();

        void OnGameLoaded();
        RE::BSEventNotifyControl ProcessEvent(
            const RE::TESCellFullyLoadedEvent* a_event,
            RE::BSTEventSource<RE::TESCellFullyLoadedEvent>* a_eventSource) override;

    private:
        SkySyncManager() = default;

        void SchedulerLoop();
        void TickOnGameThread();
        void RunHostTick();
        void RunClientTick(bool forceReapply);

        void ApplySnapshot(const Protocol::WeatherTimeSnapshotPacket& snap, bool isReapply);
        void ApplyCalendar(const Protocol::WeatherTimeSnapshotPacket& snap, RE::Calendar* calendar);
        void ApplyTime(const Protocol::WeatherTimeSnapshotPacket& snap, RE::Calendar* calendar);
        void ApplyWeather(const Protocol::WeatherTimeSnapshotPacket& snap, RE::Sky* sky, bool isReapply);

        Config _config{};
        UdpTransport _transport{};
        FormResolver _resolver{};

        std::atomic<bool> _running{ false };
        std::atomic<bool> _taskInFlight{ false };
        std::atomic<bool> _pendingReapply{ false };
        std::thread _schedulerThread;

        std::uint32_t _sequenceCounter{ 0 };
        RE::FormID _lastBroadcastWeatherId{ 0 };
        std::chrono::steady_clock::time_point _lastBroadcastTime{};
    };

}
