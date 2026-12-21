#include "SkySync.h"

namespace STRWeatherSync {

    SkySyncManager& SkySyncManager::GetSingleton() {
        static SkySyncManager instance;
        return instance;
    }

    void SkySyncManager::Initialize(const Config& config) {
        Shutdown();
        _config = config;

        if (_config.mode == SyncMode::Disabled) {
            return;
        }

        if (!_transport.Start(_config)) {
            logger::error("Failed to start UDP transport. SkySyncManager will stay inactive.");
            return;
        }

        const auto effectiveMode = _transport.GetEffectiveMode();
        if (effectiveMode == SyncMode::Client && _config.reapplyOnCellLoad) {
            if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
                events->AddEventSink<RE::TESCellFullyLoadedEvent>(this);
            }
        }

        _running.store(true);
        _schedulerThread = std::thread(&SkySyncManager::SchedulerLoop, this);
        logger::info("SkySyncManager initialized in {} mode.",
            effectiveMode == SyncMode::Host ? "HOST" : "CLIENT");
    }

    void SkySyncManager::Shutdown() {
        _running.store(false);
        if (_schedulerThread.joinable()) {
            _schedulerThread.join();
        }
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
            events->RemoveEventSink<RE::TESCellFullyLoadedEvent>(this);
        }
        _transport.Stop();
        _resolver.ClearCache();
    }

    void SkySyncManager::OnGameLoaded() {
        _resolver.ClearCache();
        if (_transport.GetEffectiveMode() == SyncMode::Client) {
            _pendingReapply.store(true);
        }
    }

    RE::BSEventNotifyControl SkySyncManager::ProcessEvent(
        const RE::TESCellFullyLoadedEvent* a_event,
        RE::BSTEventSource<RE::TESCellFullyLoadedEvent>*) {
        if (a_event && a_event->cell && !a_event->cell->IsInteriorCell()) {
            _pendingReapply.store(true);
        }
        return RE::BSEventNotifyControl::kContinue;
    }

    void SkySyncManager::SchedulerLoop() {
        while (_running.load()) {
            const auto sleepMs = (_transport.GetEffectiveMode() == SyncMode::Host)
                ? std::min<std::uint32_t>(_config.syncIntervalMs, 250)
                : 150u;

            std::this_thread::sleep_for(std::chrono::milliseconds(sleepMs));

            if (!_running.load() || _taskInFlight.exchange(true)) {
                continue;
            }

            if (auto* taskInterface = SKSE::GetTaskInterface()) {
                taskInterface->AddTask([this]() {
                    TickOnGameThread();
                    _taskInFlight.store(false);
                });
            } else {
                _taskInFlight.store(false);
            }
        }
    }

    void SkySyncManager::TickOnGameThread() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui || ui->IsMenuOpen(RE::MainMenu::MENU_NAME) || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)) {
            return;
        }

        const auto effectiveMode = _transport.GetEffectiveMode();
        if (effectiveMode == SyncMode::Host) {
            RunHostTick();
        } else if (effectiveMode == SyncMode::Client) {
            const bool forceReapply = _pendingReapply.exchange(false);
            RunClientTick(forceReapply);
        }
    }

    void SkySyncManager::RunHostTick() {
        if (_transport.GetConnectedPeerCount() == 0) {
            return;
        }

        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* sky = RE::Sky::GetSingleton();
        auto* calendar = RE::Calendar::GetSingleton();
        if (!player || !sky || !calendar) {
            return;
        }

        // Only broadcast sky state when Host is in an exterior worldspace
        auto* worldspace = player->GetWorldspace();
        if (!worldspace) {
            return;
        }

        const auto now = std::chrono::steady_clock::now();
        const RE::FormID currentWeatherId = sky->currentWeather ? sky->currentWeather->GetFormID() : 0;
        const bool weatherChanged = (currentWeatherId != 0 && currentWeatherId != _lastBroadcastWeatherId);
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - _lastBroadcastTime).count();

        if (!weatherChanged && elapsedMs < static_cast<long long>(_config.syncIntervalMs)) {
            return;
        }

        Protocol::WeatherTimeSnapshotPacket pkt{};
        pkt.sequence = ++_sequenceCounter;
        pkt.flags = Protocol::FlagNone;

        if (FormResolver::SerializeForm(worldspace, pkt.worldspace)) {
            pkt.flags |= Protocol::FlagHasWorldspace;
        }

        if (sky->currentWeather && FormResolver::SerializeForm(sky->currentWeather, pkt.currentWeather)) {
            pkt.flags |= Protocol::FlagHasCurrentWeather;
        }

        if (sky->lastWeather && FormResolver::SerializeForm(sky->lastWeather, pkt.lastWeather)) {
            pkt.flags |= Protocol::FlagHasLastWeather;
        }

        if (weatherChanged) {
            pkt.flags |= Protocol::FlagImmediateWeatherChange;
        }

        pkt.currentWeatherPct = std::clamp(sky->currentWeatherPct, 0.0f, 1.0f);
        pkt.skyMode = static_cast<std::int32_t>(sky->mode.get());

        if (calendar->gameHour) pkt.gameHour = calendar->gameHour->value;
        if (calendar->timeScale) pkt.timeScale = calendar->timeScale->value;
        if (calendar->gameDaysPassed) pkt.gameDaysPassed = calendar->gameDaysPassed->value;
        if (calendar->gameYear) pkt.gameYear = static_cast<std::uint32_t>(calendar->gameYear->value);
        if (calendar->gameMonth) pkt.gameMonth = static_cast<std::uint32_t>(calendar->gameMonth->value);
        if (calendar->gameDay) pkt.gameDay = static_cast<std::uint32_t>(calendar->gameDay->value);

        pkt.windSpeed = sky->windSpeed;
        pkt.windAngle = sky->windAngle;
        pkt.flags |= Protocol::FlagHasWind;

        _transport.BroadcastSnapshot(pkt);
        _lastBroadcastWeatherId = currentWeatherId;
        _lastBroadcastTime = now;

        if (_config.debugLogging) {
            logger::debug("Host broadcast seq={} ws={}:0x{:X} weather={}:0x{:X} pct={:.2f} hour={:.3f}",
                pkt.sequence,
                pkt.worldspace.PluginView(), pkt.worldspace.localFormId,
                pkt.currentWeather.PluginView(), pkt.currentWeather.localFormId,
                pkt.currentWeatherPct, pkt.gameHour);
        }
    }

    void SkySyncManager::RunClientTick(bool forceReapply) {
        auto snap = _transport.ConsumeLatestSnapshot();
        if (!snap.has_value()) {
            if (!forceReapply) {
                return;
            }
            snap = _transport.PeekLatestSnapshot();
            if (!snap.has_value()) {
                return;
            }
        }

        ApplySnapshot(*snap, forceReapply);
    }

    void SkySyncManager::ApplySnapshot(const Protocol::WeatherTimeSnapshotPacket& snap, bool isReapply) {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* sky = RE::Sky::GetSingleton();
        auto* calendar = RE::Calendar::GetSingleton();
        if (!player || !sky || !calendar) {
            return;
        }

        // Always keep calendar & time synced (even across worldspaces/interiors)
        if (_config.syncCalendar) {
            ApplyCalendar(snap, calendar);
        }
        if (_config.syncTime) {
            ApplyTime(snap, calendar);
        }

        // Only apply sky/weather when player is outdoors
        auto* localWorldspace = player->GetWorldspace();
        if (!localWorldspace) {
            return;
        }

        if (_config.requireSameWorldspace && (snap.flags & Protocol::FlagHasWorldspace)) {
            auto* hostWorldspace = _resolver.ResolveForm<RE::TESWorldSpace>(snap.worldspace);
            if (hostWorldspace && hostWorldspace != localWorldspace) {
                return;
            }
        }

        if (_config.syncWeather) {
            ApplyWeather(snap, sky, isReapply);
        }

        if (_config.syncWind && (snap.flags & Protocol::FlagHasWind)) {
            sky->windSpeed = snap.windSpeed;
            sky->windAngle = snap.windAngle;
        }
    }

    void SkySyncManager::ApplyCalendar(const Protocol::WeatherTimeSnapshotPacket& snap, RE::Calendar* calendar) {
        if (calendar->gameYear && static_cast<std::uint32_t>(calendar->gameYear->value) != snap.gameYear) {
            calendar->gameYear->value = static_cast<float>(snap.gameYear);
        }
        if (calendar->gameMonth && static_cast<std::uint32_t>(calendar->gameMonth->value) != snap.gameMonth) {
            calendar->gameMonth->value = static_cast<float>(snap.gameMonth);
        }
        if (calendar->gameDay && static_cast<std::uint32_t>(calendar->gameDay->value) != snap.gameDay) {
            calendar->gameDay->value = static_cast<float>(snap.gameDay);
        }
        if (calendar->gameDaysPassed && std::fabs(calendar->gameDaysPassed->value - snap.gameDaysPassed) > 0.05f) {
            calendar->gameDaysPassed->value = snap.gameDaysPassed;
        }
    }

    void SkySyncManager::ApplyTime(const Protocol::WeatherTimeSnapshotPacket& snap, RE::Calendar* calendar) {
        if (!calendar->gameHour || !calendar->timeScale) {
            return;
        }

        const float localHour = calendar->gameHour->value;
        const float targetHour = snap.gameHour;
        const float hostScale = std::clamp(snap.timeScale, 0.0f, 1000.0f);

        // Wrapped signed difference in hours (-12.0 to +12.0)
        float diffHours = targetHour - localHour;
        if (diffHours > 12.0f) diffHours -= 24.0f;
        if (diffHours < -12.0f) diffHours += 24.0f;

        const float diffMinutes = diffHours * 60.0f;
        const float absMinutes = std::fabs(diffMinutes);

        if (absMinutes <= _config.ignoreDriftMinutes) {
            calendar->timeScale->value = hostScale;
            return;
        }

        if (absMinutes <= _config.softSyncThresholdMinutes && hostScale > 0.0f) {
            // Smooth timescale adjustment so EVLaS shadows and ENB ToD don't jump
            const float ratio = std::clamp(diffMinutes / _config.softSyncThresholdMinutes, -1.0f, 1.0f);
            const float multiplier = (ratio >= 0.0f)
                ? (1.0f + ratio * (_config.maxSoftTimeScaleMultiplier - 1.0f))
                : std::max(0.25f, 1.0f + ratio * 0.75f);
            calendar->timeScale->value = hostScale * multiplier;
        } else {
            // Hard snap for larger drifts (loading screens, waiting, fast travel)
            calendar->gameHour->value = targetHour;
            calendar->timeScale->value = hostScale;
            if (_config.debugLogging) {
                logger::debug("Hard-synced GameHour {:.3f} -> {:.3f} (drift {:.1f} min).",
                    localHour, targetHour, diffMinutes);
            }
        }
    }

    void SkySyncManager::ApplyWeather(const Protocol::WeatherTimeSnapshotPacket& snap, RE::Sky* sky, bool isReapply) {
        if (!(snap.flags & Protocol::FlagHasCurrentWeather)) {
            return;
        }

        auto* targetCurrent = _resolver.ResolveForm<RE::TESWeather>(snap.currentWeather);
        if (!targetCurrent) {
            return;
        }

        RE::TESWeather* targetLast = nullptr;
        if (_config.syncWeatherTransition && (snap.flags & Protocol::FlagHasLastWeather)) {
            targetLast = _resolver.ResolveForm<RE::TESWeather>(snap.lastWeather);
        }

        const bool weatherMismatch = (sky->currentWeather != targetCurrent) || (sky->overrideWeather != targetCurrent);
        if (weatherMismatch || isReapply) {
            // override=true locks weather against local TESRegion and STR's native Party Leader sync
            sky->ForceWeather(targetCurrent, true);
            if (_config.debugLogging) {
                logger::debug("Locked weather {}:0x{:X} (pct={:.2f}, reapply={}).",
                    snap.currentWeather.PluginView(), snap.currentWeather.localFormId,
                    snap.currentWeatherPct, isReapply);
            }
        }

        // Sync exact transition state so ENB Helper SE/Plus blends identical weather .inis
        if (_config.syncWeatherTransition) {
            if (targetLast && targetLast != targetCurrent && snap.currentWeatherPct < 0.995f) {
                sky->lastWeather = targetLast;
                sky->currentWeatherPct = std::clamp(snap.currentWeatherPct, 0.0f, 1.0f);
            } else {
                // Explicitly clear lastWeather so dark/previous weather cloud layers do not bleed through
                sky->lastWeather = nullptr;
                sky->currentWeatherPct = 1.0f;
            }
        }
    }

}
