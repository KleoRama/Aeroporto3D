#include "CollisionSystem.h"
#include "Scene.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

// Espande lo/hi con gli 8 vertici del bounding box locale trasformati da M.
bool expandBoundsFromPart(const Scene& scene, std::size_t objectIndex,
                          const Instance& part, glm::vec3& lo, glm::vec3& hi) {
    if (!part.visible) return false;
    const Geometry& g = scene.geometry(part.geometryIndex);
    if (!g.hasAnchor()) return false;

    const glm::mat4 M = scene.worldMatrix(objectIndex, part);
    const glm::vec3 bMin = g.boundsMin();
    const glm::vec3 bMax = g.boundsMax();

    for (int corner = 0; corner < 8; ++corner) {
        const glm::vec3 q(
            (corner & 1) ? bMax.x : bMin.x,
            (corner & 2) ? bMax.y : bMin.y,
            (corner & 4) ? bMax.z : bMin.z);
        const glm::vec3 w = glm::vec3(M * glm::vec4(q, 1.0f));
        lo = glm::min(lo, w);
        hi = glm::max(hi, w);
    }
    return true;
}

} // namespace

void CollisionSystem::addStaticBox(const glm::vec3& minBounds,
                                   const glm::vec3& maxBounds,
                                   const std::string& label) {
    AABB box;
    box.min = glm::min(minBounds, maxBounds);
    box.max = glm::max(minBounds, maxBounds);
    box.label = label;
    staticBoxes_.push_back(box);
}

void CollisionSystem::rebuildFromScene(const Scene& scene) {
    allBoxes_ = staticBoxes_;

    for (std::size_t o = 0; o < scene.objectCount(); ++o) {
        const Object& obj = scene.object(o);
        if (!obj.visible || !obj.collidable) continue;

        if (obj.colliderPerPart) {
            for (const Instance& part : obj.instances) {
                if (!part.visible || !part.collidable) continue;
                glm::vec3 lo(std::numeric_limits<float>::max());
                glm::vec3 hi(std::numeric_limits<float>::lowest());
                if (expandBoundsFromPart(scene, o, part, lo, hi)) {
                    allBoxes_.push_back({lo, hi, obj.name + " / " + part.name});
                }
            }
        } else {
            glm::vec3 lo(std::numeric_limits<float>::max());
            glm::vec3 hi(std::numeric_limits<float>::lowest());
            bool found = false;
            for (const Instance& part : obj.instances) {
                if (!part.visible || !part.collidable) continue;
                found |= expandBoundsFromPart(scene, o, part, lo, hi);
            }
            if (found) {
                allBoxes_.push_back({lo, hi, obj.name});
            }
        }
    }
}

bool CollisionSystem::intersectsCylinderAABB(const glm::vec3& cameraPos,
                                             const CameraCollider& collider,
                                             const AABB& box) {
    // 1. Verifica sovrapposizione verticale del cilindro [piedi, testa].
    const float cylMinY = cameraPos.y - collider.eyeHeight;
    const float cylMaxY = cameraPos.y + collider.headClearance;
    if (cylMaxY <= box.min.y || cylMinY >= box.max.y) return false;

    // 2. Verifica intersezione cerchio-rettangolo sul piano orizzontale XZ.
    const float closestX = std::clamp(cameraPos.x, box.min.x, box.max.x);
    const float closestZ = std::clamp(cameraPos.z, box.min.z, box.max.z);
    const float dx = cameraPos.x - closestX;
    const float dz = cameraPos.z - closestZ;
    return (dx * dx + dz * dz) < (collider.radius * collider.radius);
}

bool CollisionSystem::pushOutCylinderAABB(glm::vec3& cameraPos,
                                          const CameraCollider& collider,
                                          const AABB& box) {
    const float cylMinY = cameraPos.y - collider.eyeHeight;
    const float cylMaxY = cameraPos.y + collider.headClearance;
    if (cylMaxY <= box.min.y || cylMinY >= box.max.y) return false;

    const float closestX = std::clamp(cameraPos.x, box.min.x, box.max.x);
    const float closestZ = std::clamp(cameraPos.z, box.min.z, box.max.z);
    const float dx = cameraPos.x - closestX;
    const float dz = cameraPos.z - closestZ;
    const float dist2 = dx * dx + dz * dz;
    const float r = collider.radius;

    if (dist2 >= r * r) return false;

    // Piccolo epsilon per evitare che il contatto numerico risulti ancora in intersezione.
    const float eps = 1e-4f;

    if (dist2 > 1e-10f) {
        // Il centro e' esterno all'AABB: spinta radiale lungo la direzione di minima penetrazione.
        // Gestisce in modo continuo sia le facce che gli spigoli (angoli).
        const float dist = std::sqrt(dist2);
        const float push = (r - dist) + eps;
        cameraPos.x += (dx / dist) * push;
        cameraPos.z += (dz / dist) * push;
    } else {
        // Caso limite: centro dentro l'AABB -> spinta verso il lato piu' vicino.
        const float penLeft   = cameraPos.x - box.min.x;
        const float penRight  = box.max.x - cameraPos.x;
        const float penBack   = cameraPos.z - box.min.z;
        const float penFront  = box.max.z - cameraPos.z;
        const float minPen = std::min({penLeft, penRight, penBack, penFront});

        if (minPen == penLeft)       cameraPos.x = box.min.x - r - eps;
        else if (minPen == penRight) cameraPos.x = box.max.x + r + eps;
        else if (minPen == penBack)  cameraPos.z = box.min.z - r - eps;
        else                         cameraPos.z = box.max.z + r + eps;
    }
    return true;
}

void CollisionSystem::clampToWorldBounds(glm::vec3& pos, float radius,
                                         bool& collided,
                                         std::string& hitLabel) const {
    if (!hasWorldBounds_) return;
    const float minX = worldMinX_ + radius;
    const float maxX = worldMaxX_ - radius;
    const float minZ = worldMinZ_ + radius;
    const float maxZ = worldMaxZ_ - radius;

    if (pos.x < minX) { pos.x = minX; collided = true; hitLabel = "Recinzione perimetrale (Ovest)"; }
    if (pos.x > maxX) { pos.x = maxX; collided = true; hitLabel = "Recinzione perimetrale (Est)"; }
    if (pos.z < minZ) { pos.z = minZ; collided = true; hitLabel = "Recinzione perimetrale (Nord)"; }
    if (pos.z > maxZ) { pos.z = maxZ; collided = true; hitLabel = "Recinzione perimetrale (Sud)"; }
}

bool CollisionSystem::intersectsAny(const glm::vec3& cameraPos,
                                    const CameraCollider& collider,
                                    std::string* hitLabel) const {
    for (const AABB& box : allBoxes_) {
        if (intersectsCylinderAABB(cameraPos, collider, box)) {
            if (hitLabel) *hitLabel = box.label;
            return true;
        }
    }
    return false;
}

glm::vec3 CollisionSystem::resolveMovement(const glm::vec3& currentPos,
                                           const glm::vec3& desiredPos,
                                           const CameraCollider& collider,
                                           bool* collidedOut,
                                           std::string* hitLabelOut) const {
    bool collided = false;
    std::string hitLabel;

    glm::vec3 totalDelta = desiredPos - currentPos;
    const float horizDist = std::hypot(totalDelta.x, totalDelta.z);
    const float maxStep = std::max(0.15f, collider.radius * 0.45f);
    const int substeps = std::max(1, static_cast<int>(std::ceil(horizDist / maxStep)));
    const glm::vec3 stepDelta = totalDelta / static_cast<float>(substeps);

    glm::vec3 pos = currentPos;

    for (int s = 0; s < substeps; ++s) {
        const glm::vec3 beforeStep = pos;

        // 1. Avanzamento separato sull'asse X + risoluzione collisioni (scorrimento fluido).
        pos.x += stepDelta.x;
        for (int iter = 0; iter < 4; ++iter) {
            bool anyPush = false;
            for (const AABB& box : allBoxes_) {
                if (pushOutCylinderAABB(pos, collider, box)) {
                    collided = true;
                    hitLabel = box.label;
                    anyPush = true;
                }
            }
            if (!anyPush) break;
        }

        // 2. Avanzamento separato sull'asse Z + risoluzione collisioni (gestione angoli).
        pos.z += stepDelta.z;
        pos.y += stepDelta.y;
        for (int iter = 0; iter < 4; ++iter) {
            bool anyPush = false;
            for (const AABB& box : allBoxes_) {
                if (pushOutCylinderAABB(pos, collider, box)) {
                    collided = true;
                    hitLabel = box.label;
                    anyPush = true;
                }
            }
            if (!anyPush) break;
        }

        // 3. Vincolo sul perimetro dell'aeroporto.
        clampToWorldBounds(pos, collider.radius, collided, hitLabel);

        // 4. Controllo finale di non-penetrazione (es. incuneamento in un angolo stretto).
        std::string residualHit;
        if (intersectsAny(pos, collider, &residualHit)) {
            collided = true;
            if (!residualHit.empty()) hitLabel = residualHit;
            pos = beforeStep;
            break;
        }
    }

    if (collidedOut) *collidedOut = collided;
    if (hitLabelOut) *hitLabelOut = hitLabel;
    return pos;
}
