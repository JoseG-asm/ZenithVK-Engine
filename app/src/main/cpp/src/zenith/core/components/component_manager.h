#pragma once

#include "core/engine.h"

namespace ZenithVK::Graphics {
    template<typename T>
    class ComponentManager {
    public:
        ComponentManager() {

        };

        ~ComponentManager() {
            data.clear();
        };

        void add(EntityID e, std::unique_ptr<T> c) {
            data[e] = std::move(c);
        }

        void remove(EntityID e) {
            data.erase(e);
        }

        /// Detaches the component so the caller decides when its destructor runs, e.g. deferred
        /// until the GPU submissions that reference it have retired.
        std::unique_ptr<T> take(EntityID e) {
            auto it_component = data.find(e);

            if(it_component == data.end()) return nullptr;

            std::unique_ptr<T> component = std::move(it_component->second);
            data.erase(it_component);
            return component;
        }

        bool has(EntityID e) const {
            return data.find(e) != data.end();
        }

        T* Get(EntityID e) {
            auto it_component = data.find(e);

            if(it_component == data.end()) return nullptr;

            return it_component->second.get();
        }

    private:
        std::unordered_map<EntityID, std::unique_ptr<T>> data;
    };
}
