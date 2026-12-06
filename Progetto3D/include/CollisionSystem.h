#pragma once

#include <glm/glm.hpp>
#include <string>
#include <vector>

class Scene;

// Volume di collisione Axis-Aligned Bounding Box (AABB) espresso in coordinate mondo.
struct AABB {
    glm::vec3 min{0.0f};
    glm::vec3 max{0.0f};
    std::string label;
};

// Volume di ingombro della telecamera in prima persona (cilindro verticale).
struct CameraCollider {
    float radius = 0.55f;        // Distanza minima da pareti e ostacoli
    float eyeHeight = 1.75f;     // Altezza degli occhi rispetto al suolo (piedi)
    float headClearance = 0.20f; // Margine sopra gli occhi
};

// Gestisce il rilevamento e la risoluzione delle collisioni tra la telecamera
// (cilindro verticale) e gli ostacoli collidibili della scena (AABB).
class CollisionSystem {
public:
    // Ricostruisce gli AABB world-space a partire dagli Object collidibili della Scene.
    void rebuildFromScene(const Scene& scene);

    // Aggiunge un AABB manuale aggiuntivo (es. barriere invisibili di sicurezza).
    void addStaticBox(const glm::vec3& minBounds, const glm::vec3& maxBounds,
                      const std::string& label = "Ostacolo");
    void clearStaticBoxes() { staticBoxes_.clear(); }

    // Imposta il perimetro percorribile esterno sul piano XZ.
    void setWorldBounds(float minX, float maxX, float minZ, float maxZ) {
        hasWorldBounds_ = true;
        worldMinX_ = minX; worldMaxX_ = maxX;
        worldMinZ_ = minZ; worldMaxZ_ = maxZ;
    }

    // Verifica se il cilindro centrato nella posizione della telecamera interseca un ostacolo.
    bool intersectsAny(const glm::vec3& cameraPos, const CameraCollider& collider,
                       std::string* hitLabel = nullptr) const;

    // Calcola la nuova posizione valida partendo da currentPos verso desiredPos,
    // gestendo scorrimento lungo pareti, collisioni da piu' direzioni e angoli.
    glm::vec3 resolveMovement(const glm::vec3& currentPos,
                              const glm::vec3& desiredPos,
                              const CameraCollider& collider,
                              bool* collidedOut = nullptr,
                              std::string* hitLabelOut = nullptr) const;

    const std::vector<AABB>& boxes() const { return allBoxes_; }

private:
    static bool intersectsCylinderAABB(const glm::vec3& cameraPos,
                                       const CameraCollider& collider,
                                       const AABB& box);
    static bool pushOutCylinderAABB(glm::vec3& cameraPos,
                                    const CameraCollider& collider,
                                    const AABB& box);
    void clampToWorldBounds(glm::vec3& pos, float radius,
                            bool& collided, std::string& hitLabel) const;

    std::vector<AABB> staticBoxes_;
    std::vector<AABB> allBoxes_;
    bool hasWorldBounds_ = false;
    float worldMinX_ = -50.0f, worldMaxX_ = 50.0f;
    float worldMinZ_ = -50.0f, worldMaxZ_ = 50.0f;
};
