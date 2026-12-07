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

// Costruisce la scena completa dell'Aeroporto Regionale ampliato
// (Grande Terminal con 3 Gate, Piazzale esteso con 4 piazzole aerei + eliporto,
// Hangar aperto, Torre di controllo ATC, Pista, Oggetti composti e Slot OBJ).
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

    // Carica un modello OBJ (o formati Assimp) in uno slot appoggiandolo
    // automaticamente al suolo (groundY) tramite calcolo del bounding box.
    // Restituisce l'ID dell'Object creato, oppure static_cast<std::size_t>(-1) se assente.
    static std::size_t loadObjSlotOnGround(Scene& scene,
                                           TextureLibrary& textures,
                                           const std::string& path,
                                           const glm::vec3& groundPosition,
                                           const glm::vec3& rotationDeg,
                                           float targetMaxSpan,
                                           const std::string& displayName = "");

    // Posiziona (e appoggia esattamente a groundPosition.y) un Object gia' caricato/duplicato.
    static void placeObjectOnGround(Scene& scene,
                                    std::size_t objectId,
                                    const glm::vec3& groundPosition,
                                    const glm::vec3& rotationDeg,
                                    float uniformScale);

    // Wrapper di compatibilita' booleano.
    static bool loadObjSlot(Scene& scene,
                            TextureLibrary& textures,
                            const std::string& path,
                            const glm::vec3& position,
                            const glm::vec3& rotationDeg,
                            const glm::vec3& scale,
                            const std::string& displayName = "");
};
