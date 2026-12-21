#include "FormResolver.h"

namespace STRWeatherSync {

    bool FormResolver::SerializeForm(const RE::TESForm* form, Protocol::FormRef& outRef) {
        if (!form) {
            return false;
        }

        const auto* file = form->GetFile(0);
        if (!file || !file->fileName[0]) {
            return false;
        }

        const auto localId = form->GetLocalFormID();
        if (localId == 0) {
            return false;
        }

        outRef.Set(file->fileName, localId);
        return true;
    }

    RE::TESForm* FormResolver::ResolveBaseForm(const Protocol::FormRef& ref) {
        const auto plugin = ref.PluginView();
        const std::string key = fmt::format("{}|{:08X}", plugin, ref.localFormId);

        if (const auto it = _cache.find(key); it != _cache.end()) {
            return it->second;
        }

        auto* dataHandler = RE::TESDataHandler::GetSingleton();
        if (!dataHandler) {
            return nullptr;
        }

        RE::TESForm* resolved = dataHandler->LookupForm(ref.localFormId, plugin);
        if (resolved) {
            _cache.emplace(key, resolved);
            return resolved;
        }

        if (!_missingLogged.contains(key)) {
            _missingLogged.emplace(key, true);
            logger::warn("Could not resolve form '{}' (local FormID 0x{:08X}). Verify both players have the same weather/worldspace mod installed.",
                plugin, ref.localFormId);
        }
        return nullptr;
    }

    void FormResolver::ClearCache() {
        _cache.clear();
        _missingLogged.clear();
    }

}
