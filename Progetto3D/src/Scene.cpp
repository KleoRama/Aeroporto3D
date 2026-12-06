#include "Scene.h"
#include <algorithm>
#include <limits>
#include <stdexcept>

std::size_t Scene::addGeometry(const MeshData& data) {
    geometries_.push_back(std::make_unique<Geometry>(data));
    return geometries_.size() - 1;
}
std::size_t Scene::addObject(const std::string& name, const glm::mat4& normalization) {
    Object object;
    object.name = name;
    object.normalizationMatrix = normalization;
    objects_.push_back(std::move(object));
    return objects_.size() - 1;
}
std::size_t Scene::addPart(std::size_t objectIndex, std::size_t geometryIndex,
                           const std::string& name, const glm::mat4& source) {
    if (geometryIndex >= geometries_.size()) throw std::out_of_range("Geometry inesistente");
    auto& object = objects_.at(objectIndex);
    Instance part;
    part.geometryIndex = geometryIndex;
    part.name = name;
    part.sourceTransform = source;
    object.instances.push_back(std::move(part));
    return object.instances.size() - 1;
}
std::size_t Scene::addInstance(std::size_t geometryIndex, const std::string& name) {
    const std::size_t first = instanceCount();
    const std::size_t object = addObject(name);
    addPart(object, geometryIndex, name);
    return first;
}
std::size_t Scene::instanceCount() const {
    std::size_t n = 0;
    for (const Object& object : objects_) n += object.instances.size();
    return n;
}
std::size_t Scene::ownerOf(std::size_t flat) const {
    for (std::size_t i = 0; i < objects_.size(); ++i) {
        const auto n = objects_[i].instances.size();
        if (flat < n) return i;
        flat -= n;
    }
    throw std::out_of_range("Indice istanza inesistente");
}
Instance& Scene::instance(std::size_t flat) {
    for (Object& obj : objects_) {
        if (flat < obj.instances.size()) return obj.instances[flat];
        flat -= obj.instances.size();
    }
    throw std::out_of_range("Indice istanza inesistente");
}
const Instance& Scene::instance(std::size_t flat) const {
    for (const Object& obj : objects_) {
        if (flat < obj.instances.size()) return obj.instances[flat];
        flat -= obj.instances.size();
    }
    throw std::out_of_range("Indice istanza inesistente");
}
glm::mat4 Scene::worldMatrix(std::size_t objectIndex, const Instance& part) const {
    const Object& obj = objects_.at(objectIndex);
    return obj.modelMatrix * obj.normalizationMatrix * part.sourceTransform * part.modelMatrix;
}
glm::mat4 Scene::worldMatrix(const Instance& part) const {
    for (std::size_t i = 0; i < objects_.size(); ++i)
        for (const Instance& p : objects_[i].instances)
            if (&p == &part) return worldMatrix(i, part);
    throw std::invalid_argument("Instance non appartenente alla Scene");
}
bool Scene::isVisible(const Instance& part) const {
    if (!part.visible) return false;
    for (const Object& obj : objects_)
        for (const Instance& p : obj.instances)
            if (&p == &part) return obj.visible;
    return false;
}

std::size_t Scene::duplicateObject(std::size_t sourceObjectId)
{
    // Copio l'Object originale.
    Object copia = objects_.at(sourceObjectId);

    // Assegno un nome alla copia.
    copia.name += " (copia)";

    // Aggiungo il nuovo Object alla scena.
    objects_.push_back(std::move(copia));

    // Restituisco l'indice del nuovo Object.
    return objects_.size() - 1;
}


bool Scene::centerObjectPivot(std::size_t id) {
    if (id >= objects_.size()) return false;
    Object& obj = objects_[id];
    glm::vec3 lo(std::numeric_limits<float>::max());
    glm::vec3 hi(std::numeric_limits<float>::lowest());
    bool found = false;
    for (const Instance& part : obj.instances) {
        if (!part.visible) continue;
        const Geometry& g = geometry(part.geometryIndex);
        if (!g.hasAnchor()) continue;
        // Il pivot e' espresso nel riferimento dell'Object:
        // NON includiamo obj.modelMatrix, che dipende gia' dal pivot.
        const glm::mat4 local = obj.normalizationMatrix *
                                part.sourceTransform * part.modelMatrix;
        for (int corner = 0; corner < 8; ++corner) {
            const glm::vec3 q((corner & 1) ? g.boundsMax().x : g.boundsMin().x,
                              (corner & 2) ? g.boundsMax().y : g.boundsMin().y,
                              (corner & 4) ? g.boundsMax().z : g.boundsMin().z);
            const glm::vec3 p = glm::vec3(local * glm::vec4(q, 1.0f));
            lo = glm::min(lo, p);
            hi = glm::max(hi, p);
            found = true;
        }
    }
    if (!found) return false;
    const glm::vec3 newPivot = 0.5f * (lo + hi);
    // Conserva la trasformazione mondiale anche se il pivot cambia quando
    // l'Object e' gia' ruotato o scalato.
    // T(p) T(c) A T(-c) = [A, p + (I-A)c].
    const glm::mat3 A(obj.modelMatrix);
    obj.position += (glm::mat3(1.0f) - A) * (obj.pivot - newPivot);
    obj.pivot = newPivot;
    obj.anchorAtPivot = true;
    obj.updateModelMatrix();
    return true;
}

bool Scene::objectAnchorWorld(std::size_t id, glm::vec3& center) const {
    if (id >= objects_.size()) return false;
    const Object& obj = objects_[id];
    if (!obj.visible || !obj.selectable) return false;
    if (obj.anchorAtPivot) {
        // Punto fisso della rotazione: modelMatrix * pivot = position + pivot.
        center = glm::vec3(obj.modelMatrix * glm::vec4(obj.pivot, 1.0f));
        return true;
    }
    glm::vec3 lo(std::numeric_limits<float>::max());
    glm::vec3 hi(std::numeric_limits<float>::lowest());
    bool found = false;
    for (const Instance& p : obj.instances) {
        if (!p.visible || !p.selectable) continue;
        const Geometry& g = geometry(p.geometryIndex);
        if (!g.hasAnchor()) continue;
        const glm::mat4 M = worldMatrix(id, p);
        for (int corner = 0; corner < 8; ++corner) {
            const glm::vec3 q((corner & 1) ? g.boundsMax().x : g.boundsMin().x,
                              (corner & 2) ? g.boundsMax().y : g.boundsMin().y,
                              (corner & 4) ? g.boundsMax().z : g.boundsMin().z);
            const glm::vec3 w = glm::vec3(M * glm::vec4(q, 1));
            lo = glm::min(lo, w);
            hi = glm::max(hi, w);
            found = true;
        }
    }
    if (found) center = 0.5f * (lo + hi);
    return found;
}
void Scene::removeObject(std::size_t id) {
    if (id < objects_.size()) objects_.erase(objects_.begin() + static_cast<std::ptrdiff_t>(id));
}
void Scene::removeInstance(std::size_t flat) {
    for (std::size_t i=0; i<objects_.size(); ++i) {
        auto& parts = objects_[i].instances;
        if (flat < parts.size()) {
            parts.erase(parts.begin() + static_cast<std::ptrdiff_t>(flat));
            if (parts.empty()) removeObject(i);
            return;
        }
        flat -= parts.size();
    }
}
