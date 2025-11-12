#include "assets_manager.h"

ZenithVK::Graphics::AssetsManager::AssetsManager() {

}

std::vector<char> ZenithVK::Graphics::AssetsManager::readAssetFile(const std::string &assetPath) {
    std::ifstream file(assetPath, std::ios::ate | std::ios::binary);

    if (!file.is_open()) {
        throw std::runtime_error("Failed to open file: " + assetPath);
    }

    size_t size = static_cast<size_t>(file.tellg());
    if (size < 4) {
        throw std::runtime_error("Arquivo muito pequeno para SPIR-V: " + assetPath);
    }

    std::vector<char> buffer(size);
    file.seekg(0);
    file.read(buffer.data(), size);
    file.close();

    // Validar magic number SPIR-V (0x07230203)
    if (reinterpret_cast<uint32_t*>(buffer.data())[0] != 0x07230203) {
        throw std::runtime_error("Magic number inválido SPIR-V em: " + assetPath);
    }

    return buffer;
}
