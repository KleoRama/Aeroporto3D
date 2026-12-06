#include "TextureLibrary.h"
#include <filesystem>
std::shared_ptr<Texture2D> TextureLibrary::load(const std::string& filename) {
    namespace fs=std::filesystem;
    const std::string key=fs::absolute(fs::path(filename)).lexically_normal().string();
    auto it=cache_.find(key);
    if(it!=cache_.end()) if(auto existing=it->second.lock()) return existing;
    auto texture=std::make_shared<Texture2D>(key);
    cache_[key]=texture;
    return texture;
}
