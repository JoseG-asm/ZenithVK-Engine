#pragma once

#include "core/engine.h"

namespace ZenithVK::Graphics {
    class Entity {
    public:
        EntityID createEntity();

    private:
        EntityID next = 0;
    };
}