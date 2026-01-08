#pragma once

#include "core/engine.h"

namespace ZenithVK::Graphics {
    class AssetsManager {
    public:
        AssetsManager();

        std::vector<char> readAssetFile(const std::string& assetPath);
    };
}


