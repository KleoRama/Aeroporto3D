#pragma once

#include <glm/glm.hpp>
#include <string>
#include <vector>

class Scene;

// Bounding box allineato agli assi (AABB) in coordinate mondo
struct AABB {
    glm::vec3 min{0.0f};
    glm::vec3 max{0.0f};
    std::string label;
};

// Cilindro verticale che approssima il corpo del giocatore in prima persona
struct CameraCollider {
    float radius = 0.55f;        // raggio sul piano XZ
    float eyeHeight = 1.75f;     // quota occhi da terra
    float headClearance = 0.20f; // margine sopra gli occhi
};

class CollisionSystem {
public:
    void rebuildFromScene(const Scene& scene);

    // Aggiunge un AABB manuale (usato per tronchi alberi e hitbox sagomate degli aerei)
    void addStaticBox(const glm::vec3& minBounds, const glm::vec3& maxBounds,
                      const std::string& label = "Ostacolo");

    void setWorldBounds(float minX, float maxX, float minZ, float maxZ) {
        hasWorldBounds_ = true;
        worldMinX_ = minX; worldMaxX_ = maxX;
        worldMinZ_ = minZ; worldMaxZ_ = maxZ;
    }

    bool intersectsAny(const glm::vec3& cameraPos, const CameraCollider& collider,
                       std::string* hitLabel = nullptr) const;

    // Risolve lo spostamento da currentPos a desiredPos con sub-stepping e scorrimento lungo pareti/angoli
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
