#pragma once
#include "Scene.h"
#include "TextureLibrary.h"
#include <string>
#include <vector>

class ObjLoader {
public:
    // Importa un OBJ come un Object con piu' Instance e Geometry condivise.
    // Ritorna gli indici locali delle parti del nuovo Object.
    static std::vector<std::size_t> loadInto(Scene& scene, TextureLibrary& textures,
                                              const std::string& filename, bool normalize=true);
};
