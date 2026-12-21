#include "Config.h"

namespace STRWeatherSync {

    namespace {
        std::string Trim(std::string_view sv) {
            const auto start = sv.find_first_not_of(" \t\r\n");
            if (start == std::string_view::npos) {
                return {};
            }
            const auto end = sv.find_last_not_of(" \t\r\n");
            return std::string{ sv.substr(start, end - start + 1) };
        }

        std::string ToLower(std::string s) {
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            return s;
        }

        bool ParseBool(const std::string& v, bool fallback) {
            const auto low = ToLower(v);
            if (low == "true" || low == "1" || low == "yes" || low == "on") return true;
            if (low == "false" || low == "0" || low == "no" || low == "off") return false;
            return fallback;
        }

        std::uint32_t ParseUInt(const std::string& v, std::uint32_t fallback) {
            try {
                return static_cast<std::uint32_t>(std::stoul(v));
            } catch (...) {
                return fallback;
            }
        }

        float ParseFloat(const std::string& v, float fallback) {
            try {
                return std::stof(v);
            } catch (...) {
                return fallback;
            }
        }
    }

    std::filesystem::path Config::GetDefaultIniPath() {
        return std::filesystem::path{ "Data" } / "SKSE" / "Plugins" / "STRTimeWeatherSync.ini";
    }

    Config Config::LoadFromFile(const std::filesystem::path& path) {
        Config cfg{};

        // Optional FOMOD debug flag file
        const auto debugFlagPath = path.parent_path() / "STRTimeWeatherSync_Debug.flag";
        if (std::filesystem::exists(debugFlagPath)) {
            cfg.debugLogging = true;
        }

        std::ifstream file(path);
        if (!file.is_open()) {
            logger::warn("Config file not found at '{}'. Using Plug & Play defaults (Mode=Auto).", path.string());
            return cfg;
        }

        std::string section;
        std::string line;
        while (std::getline(file, line)) {
            if (const auto semi = line.find(';'); semi != std::string::npos) {
                line.erase(semi);
            }
            if (const auto hash = line.find('#'); hash != std::string::npos) {
                line.erase(hash);
            }

            line = Trim(line);
            if (line.empty()) continue;

            if (line.front() == '[' && line.back() == ']') {
                section = ToLower(Trim(line.substr(1, line.size() - 2)));
                continue;
            }

            const auto eq = line.find('=');
            if (eq == std::string::npos) continue;

            const auto key = ToLower(Trim(line.substr(0, eq)));
            const auto val = Trim(line.substr(eq + 1));

            if (section == "network") {
                if (key == "mode") {
                    const auto low = ToLower(val);
                    if (low == "host") cfg.mode = SyncMode::Host;
                    else if (low == "client") cfg.mode = SyncMode::Client;
                    else if (low == "auto") cfg.mode = SyncMode::Auto;
                    else cfg.mode = SyncMode::Disabled;
                } else if (key == "bindaddress") {
                    cfg.bindAddress = val;
                } else if (key == "hostip") {
                    const auto low = ToLower(val);
                    cfg.hostIP = (low == "auto") ? "" : val;
                } else if (key == "autodiscoverhost") {
                    cfg.autoDiscoverHost = ParseBool(val, cfg.autoDiscoverHost);
                } else if (key == "port") {
                    cfg.port = static_cast<std::uint16_t>(std::clamp<std::uint32_t>(ParseUInt(val, cfg.port), 1024, 65535));
                } else if (key == "syncintervalms") {
                    cfg.syncIntervalMs = std::clamp<std::uint32_t>(ParseUInt(val, cfg.syncIntervalMs), 100, 10000);
                } else if (key == "clientheartbeatms") {
                    cfg.clientHeartbeatMs = std::clamp<std::uint32_t>(ParseUInt(val, cfg.clientHeartbeatMs), 500, 10000);
                } else if (key == "discoveryintervalms") {
                    cfg.discoveryIntervalMs = std::clamp<std::uint32_t>(ParseUInt(val, cfg.discoveryIntervalMs), 1000, 15000);
                } else if (key == "peertimeoutms") {
                    cfg.peerTimeoutMs = std::clamp<std::uint32_t>(ParseUInt(val, cfg.peerTimeoutMs), 3000, 60000);
                }
            } else if (section == "sync") {
                if (key == "syncweather") cfg.syncWeather = ParseBool(val, cfg.syncWeather);
                else if (key == "syncweathertransition") cfg.syncWeatherTransition = ParseBool(val, cfg.syncWeatherTransition);
                else if (key == "synctime") cfg.syncTime = ParseBool(val, cfg.syncTime);
                else if (key == "synccalendar") cfg.syncCalendar = ParseBool(val, cfg.syncCalendar);
                else if (key == "syncwind") cfg.syncWind = ParseBool(val, cfg.syncWind);
                else if (key == "requiresameworldspace") cfg.requireSameWorldspace = ParseBool(val, cfg.requireSameWorldspace);
                else if (key == "reapplyoncellload") cfg.reapplyOnCellLoad = ParseBool(val, cfg.reapplyOnCellLoad);
            } else if (section == "time") {
                if (key == "softsyncthresholdminutes") cfg.softSyncThresholdMinutes = std::clamp(ParseFloat(val, cfg.softSyncThresholdMinutes), 0.5f, 120.0f);
                else if (key == "ignoredriftminutes") cfg.ignoreDriftMinutes = std::clamp(ParseFloat(val, cfg.ignoreDriftMinutes), 0.05f, 10.0f);
                else if (key == "maxsofttimescalemultiplier") cfg.maxSoftTimeScaleMultiplier = std::clamp(ParseFloat(val, cfg.maxSoftTimeScaleMultiplier), 1.05f, 5.0f);
            } else if (section == "logging") {
                if (key == "debuglogging") cfg.debugLogging = cfg.debugLogging || ParseBool(val, false);
            }
        }

        return cfg;
    }

}
