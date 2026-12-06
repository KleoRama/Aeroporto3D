#pragma once

#include <cstddef>
#include <string>
#include <glm/glm.hpp>

class Scene;
class TextureLibrary;
class CollisionSystem;
class Camera;

// ID delle geometrie condivise nella Scene (nessuna duplicazione di mesh).
struct AirportGeometries {
    std::size_t cube = 0;
    std::size_t plane = 0;
    std::size_t pyramid = 0;
    std::size_t sphere = 0;
    std::size_t torus = 0;
    std::size_t cylinder = 0;
    std::size_t cone = 0;
};

// Costruisce la scena completa dell'Aeroporto Regionale (Terminal, Piazzale,
// Hangar aperto, Torre di controllo, Pista, Oggetti composti e Slot OBJ).
class AirportBuilder {
public:
    // Costruisce tutti gli elementi dell'aeroporto e configura il perimetro di collisione.
    static void build(Scene& scene,
                      TextureLibrary& textures,
                      CollisionSystem& collisions,
                      const AirportGeometries& g);

    // Applica un punto di vista sicuro in prima persona (0=Terminal, 1=Piazzale,
    // 2=Hangar/Vetrina Shading, 3=Torre di controllo).
    static void applyViewpointPreset(Camera& camera, int presetIndex, float eyeHeight = 1.75f);

    // Helper robusto per caricare un modello OBJ in uno slot: se il file esiste
    // viene caricato con materiali MTL e collisione AABB automatica; altrimenti
    // restituisce false senza terminare l'applicazione.
    static bool loadObjSlot(Scene& scene,
                            TextureLibrary& textures,
                            const std::string& path,
                            const glm::vec3& position,
                            const glm::vec3& rotationDeg,
                            const glm::vec3& scale,
                            const std::string& displayName = "");
};
