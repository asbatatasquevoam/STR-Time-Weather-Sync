#pragma once

#include "Protocol.h"

namespace STRWeatherSync {

    class FormResolver {
    public:
        static bool SerializeForm(const RE::TESForm* form, Protocol::FormRef& outRef);

        template <typename T>
        T* ResolveForm(const Protocol::FormRef& ref) {
            if (!ref.IsValid()) {
                return nullptr;
            }
            RE::TESForm* base = ResolveBaseForm(ref);
            return base ? base->As<T>() : nullptr;
        }

        void ClearCache();

    private:
        RE::TESForm* ResolveBaseForm(const Protocol::FormRef& ref);

        std::unordered_map<std::string, RE::TESForm*> _cache;
        std::unordered_map<std::string, bool> _missingLogged;
    };

}
