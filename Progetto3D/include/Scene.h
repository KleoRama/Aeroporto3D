#pragma once
#include "Geometry.h"
#include "Material.h"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <memory>
#include <string>
#include <vector>
#include <cstddef>

// Trasformazione come nel progetto precedente: parametri TRS persistenti.
// La matrice e' derivata da position, rotation (gradi) e scale.
// Nessuna decomposizione di matrici e' necessaria nella GUI.
struct Transform {
    glm::vec3 position{0.0f};
    glm::vec3 rotation{0.0f}; // gradi attorno agli assi X, Y, Z
    glm::vec3 scale{1.0f};
    // Pivot espresso nel sistema locale di questa trasformazione.
    glm::vec3 pivot{0.0f};
    glm::mat4 modelMatrix{1.0f};

    void updateModelMatrix() {
        glm::mat4 m(1.0f);
        m = glm::translate(m, position);
        m = glm::translate(m, pivot);
        m = glm::rotate(m, glm::radians(rotation.z), glm::vec3(0,0,1));
        m = glm::rotate(m, glm::radians(rotation.y), glm::vec3(0,1,0));
        m = glm::rotate(m, glm::radians(rotation.x), glm::vec3(1,0,0));
        m = glm::scale(m, scale);
        modelMatrix = glm::translate(m, -pivot);
    }

    void setTRS(const glm::vec3& p,
                const glm::vec3& r = glm::vec3(0.0f),
                const glm::vec3& s = glm::vec3(1.0f)) {
        position = p;
        rotation = r;
        scale = s;
        updateModelMatrix();
    }
};

struct Instance : Transform {
    std::size_t geometryIndex = 0;
    std::string name;
    std::string materialName;
    glm::vec3 color{1.0f};
    bool useUniformColor = false;
    Material material;
    Material importedMaterial;
    bool hasImportedMaterial = false;
    Material originalProceduralMaterial;
    glm::vec3 originalProceduralColor{1.0f};
    bool originalProceduralUseUniformColor = false;
    bool hasOriginalProceduralMaterial = false;
    bool visible = true;
    bool selectable = true;
    // Se true e l'Object genitore ha collidable && colliderPerPart, genera un AABB.
    bool collidable = true;
    // Trasformazione del nodo Assimp, identita' per primitive procedurali.
    glm::mat4 sourceTransform{1.0f};
};

// Un solo livello di raggruppamento: un Object contiene una o piu' Instance.
struct Object : Transform {
    std::string name;
    bool visible = true;
    bool selectable = true;
    // Se true, l'Object genera uno o piu' volumi AABB nel CollisionSystem.
    bool collidable = false;
    // Se true genera un AABB per ciascuna Instance collidable (es. stanze/pareti);
    // se false genera un unico AABB globale per l'intero Object (es. mobili, OBJ).
    bool colliderPerPart = false;
    // Se true, l'Object e' disegnato ma non influenza lo zoom automatico F5.
    bool excludeFromAutoFit = false;
    glm::mat4 normalizationMatrix{1.0f};
    // Mostra l'ancora esattamente sul pivot (per oggetti composti).
    bool anchorAtPivot = false;
    std::vector<Instance> instances;
};

class Scene {
public:
    std::size_t addGeometry(const MeshData& data);
    std::size_t addObject(const std::string& name,
                          const glm::mat4& normalization = glm::mat4(1.0f));
    // Primitiva indipendente: crea automaticamente un Object con una Instance.
    std::size_t addInstance(std::size_t geometryIndex, const std::string& name);
    // Parte di un Object composito; l'indice e' locale all'Object.
    std::size_t addPart(std::size_t objectIndex, std::size_t geometryIndex,
                        const std::string& name,
                        const glm::mat4& sourceTransform = glm::mat4(1.0f));
    Object& object(std::size_t index) { return objects_.at(index); }
    const Object& object(std::size_t index) const { return objects_.at(index); }
    const std::vector<Object>& objects() const { return objects_; }
    std::size_t objectCount() const { return objects_.size(); }
    // Indici globali delle istanze: compatibilita' con utility e builder esistenti.
    std::size_t instanceCount() const;
    Instance& instance(std::size_t flatIndex);
    const Instance& instance(std::size_t flatIndex) const;
    // Ritorna l'Object che possiede l'istanza con indice globale.
    std::size_t ownerOf(std::size_t flatIndex) const;
    const Geometry& geometry(std::size_t index) const { return *geometries_.at(index); }
    glm::mat4 worldMatrix(std::size_t objectIndex, const Instance& part) const;
    glm::mat4 worldMatrix(const Instance& part) const;
    // Duplica un Object, riutilizzando le Geometry.
    std::size_t duplicateObject(std::size_t sourceObjectId);
    bool isVisible(const Instance& part) const;
    bool objectAnchorWorld(std::size_t objectIndex, glm::vec3& center) const;
    // Imposta il pivot al centro del bounding box in coordinate LOCALI.
    bool centerObjectPivot(std::size_t objectIndex);
    void removeObject(std::size_t objectIndex);
    void removeInstance(std::size_t flatIndex);
private:
    std::vector<std::unique_ptr<Geometry>> geometries_;
    std::vector<Object> objects_;
};
