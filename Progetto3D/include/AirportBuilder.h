#pragma once

#include <cstddef>
#include <string>
#include <glm/glm.hpp>

class Scene;
class TextureLibrary;
class CollisionSystem;
class Camera;

// Indici delle 7 primitive condivise in GPU (caricate una volta sola in main.cpp)
struct AirportGeometries {
    std::size_t cube = 0;
    std::size_t plane = 0;
    std::size_t pyramid = 0;
    std::size_t sphere = 0;
    std::size_t torus = 0;
    std::size_t cylinder = 0;
    std::size_t cone = 0;
};

class AirportBuilder {
public:
    static void build(Scene& scene,
                      TextureLibrary& textures,
                      CollisionSystem& collisions,
                      const AirportGeometries& g);

    // Preset camera FPS: 0 = Terminal, 1 = Piazzale, 2 = Hangar/Vetrina, 3 = Torre ATC
    static void applyViewpointPreset(Camera& camera, int presetIndex, float eyeHeight = 1.75f);

    static void updateAnimations(Scene& scene, float dt);

    // Carica un OBJ via Assimp, lo scala a targetMaxSpan (ObjLoader normalizza a 2.0) e lo appoggia a groundPosition.y.
    // Restituisce static_cast<std::size_t>(-1) se il file manca o supera il limite di sicurezza.
    static std::size_t loadObjSlotOnGround(Scene& scene,
                                           TextureLibrary& textures,
                                           const std::string& path,
                                           const glm::vec3& groundPosition,
                                           const glm::vec3& rotationDeg,
                                           float targetMaxSpan,
                                           const std::string& displayName = "");

    // Trasla l'oggetto in Y usando il minY del bounding box mondo per appoggiarlo a terra
    static void placeObjectOnGround(Scene& scene,
                                    std::size_t objectId,
                                    const glm::vec3& groundPosition,
                                    const glm::vec3& rotationDeg,
                                    float uniformScale);
};
