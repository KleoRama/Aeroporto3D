#include "CollisionSystem.h"
#include "Scene.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

// Trasforma gli 8 vertici del bounding box locale in mondo e aggiorna l'AABB risultante
bool expandBoundsFromPart(const Scene& scene, std::size_t objectIndex,
                          const Instance& part, glm::vec3& lo, glm::vec3& hi) {
    if (!part.visible) return false;
    const Geometry& g = scene.geometry(part.geometryIndex);
    if (!g.hasAnchor()) return false;

    const glm::mat4 M = scene.worldMatrix(objectIndex, part);
    const glm::vec3 bMin = g.boundsMin();
    const glm::vec3 bMax = g.boundsMax();

    // Trasformo tutti gli 8 spigoli (bit 0/1/2 di corner) cosi' l'AABB resta esatto anche se l'oggetto e' ruotato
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

// Ricostruisce la lista di AABB mondo unendo i box statici manuali e gli oggetti collidibili della Scene
void CollisionSystem::rebuildFromScene(const Scene& scene) {
    allBoxes_ = staticBoxes_;

    for (std::size_t o = 0; o < scene.objectCount(); ++o) {
        const Object& obj = scene.object(o);
        if (!obj.visible || !obj.collidable) continue;

        if (obj.colliderPerPart) {
            // Edifici percorribili (Terminal, Hangar): un AABB per ogni muro/colonna, lasciando liberi i varchi
            for (const Instance& part : obj.instances) {
                if (!part.visible || !part.collidable) continue;
                glm::vec3 lo(std::numeric_limits<float>::max());
                glm::vec3 hi(std::numeric_limits<float>::lowest());
                if (expandBoundsFromPart(scene, o, part, lo, hi)) {
                    allBoxes_.push_back({lo, hi, obj.name + " / " + part.name});
                }
            }
        } else {
            // Arredi/oggetti compatti: un unico AABB che avvolge tutte le parti dell'Object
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
    // Overlap verticale del cilindro [piedi, testa] rispetto alla box
    const float cylMinY = cameraPos.y - collider.eyeHeight;
    const float cylMaxY = cameraPos.y + collider.headClearance;
    if (cylMaxY <= box.min.y || cylMinY >= box.max.y) return false;

    // Distanza dal centro del cerchio al punto piu' vicino della box sul piano XZ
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

    // Margine numerico minimo per evitare che dopo lo spostamento resti ancora in contatto
    const float eps = 1e-4f;

    if (dist2 > 1e-10f) {
        // Centro fuori dall'AABB: spinge fuori radialmente (copre sia pareti sia spigoli)
        const float dist = std::sqrt(dist2);
        const float push = (r - dist) + eps;
        cameraPos.x += (dx / dist) * push;
        cameraPos.z += (dz / dist) * push;
    } else {
        // Centro finito dentro l'AABB: spinge fuori dal lato con penetrazione minore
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

    // Spezza spostamenti grandi in sub-step (<= 0.45 * r) per evitare il tunneling attraverso muri sottili
    glm::vec3 totalDelta = desiredPos - currentPos;
    const float horizDist = std::hypot(totalDelta.x, totalDelta.z);
    const float maxStep = std::max(0.15f, collider.radius * 0.45f);
    const int substeps = std::max(1, static_cast<int>(std::ceil(horizDist / maxStep)));
    const glm::vec3 stepDelta = totalDelta / static_cast<float>(substeps);

    glm::vec3 pos = currentPos;

    for (int s = 0; s < substeps; ++s) {
        const glm::vec3 beforeStep = pos;

        // Risolvo X e Z separatamente cosi' contro una parete il giocatore scivola invece di bloccarsi.
        // Il ciclo fino a 4 iterazioni gestisce gli angoli (spingere fuori dal muro A puo' toccare il muro B).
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

        clampToWorldBounds(pos, collider.radius, collided, hitLabel);

        // Se in un angolo stretto resta comunque penetrazione, annulla questo sub-step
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
