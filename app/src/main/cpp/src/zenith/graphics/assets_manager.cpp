#include "assets_manager.h"

ZenithVK::Graphics::AssetsManager::AssetsManager() {

}

std::vector<char> ZenithVK::Graphics::AssetsManager::readAssetFile(const std::string &assetPath) {
    std::ifstream file(assetPath, std::ios::ate | std::ios::binary);

    if (!file.is_open()) {
        throw std::runtime_error("Failed to open file: " + assetPath);
    }

    size_t size = static_cast<size_t>(file.tellg());

    std::vector<char> buffer(size);
    file.seekg(0);
    file.read(buffer.data(), size);
    file.close();

    return buffer;
}
