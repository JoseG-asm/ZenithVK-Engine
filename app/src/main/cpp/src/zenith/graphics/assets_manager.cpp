#include "assets_manager.h"

#include <limits>

std::vector<u32> ZenithVK::Graphics::AssetsManager::readSpirv(const std::string& path) {
    std::ifstream file(path, std::ios::ate | std::ios::binary);
    if (!file) throw std::runtime_error("Failed to open shader: " + path);
    const std::streamoff bytes = file.tellg();
    constexpr u32 HEADER_WORDS = 5;
    if (bytes < static_cast<std::streamoff>(HEADER_WORDS * sizeof(u32)) ||
        static_cast<u64>(bytes) > std::numeric_limits<size_t>::max() ||
        bytes > std::numeric_limits<std::streamsize>::max() || bytes % sizeof(u32) != 0) {
        throw std::runtime_error("Invalid SPIR-V file size: " + path);
    }
    std::vector<u32> words(static_cast<size_t>(bytes) / sizeof(u32));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(words.data()), static_cast<std::streamsize>(bytes))) {
        throw std::runtime_error("Incomplete SPIR-V read: " + path);
    }
    if (words[0] != 0x07230203u || !words[3] || words[4] != 0) {
        throw std::runtime_error("Invalid SPIR-V header: " + path);
    }
    return words;
}
