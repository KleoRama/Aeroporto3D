#pragma once
#include "Texture2D.h"
#include <memory>
#include <string>
#include <unordered_map>

class TextureLibrary {
public:
    std::shared_ptr<Texture2D> load(const std::string& filename);
private:
    std::unordered_map<std::string,std::weak_ptr<Texture2D>> cache_;
};
