#pragma once

#include "core/engine.h"

namespace ZenithVK::Graphics {
    class AssetsManager {
    public:
        static std::vector<u32> readSpirv(const std::string& path);
    };
}


