#pragma once

#include <glm/glm.hpp>

class Scene;
class Camera;

// Raggio nello spazio del mondo, con direzione normalizzata.
struct PickingRay {
    glm::vec3 origin{0.0f};
    glm::vec3 direction{0.0f, 0.0f, -1.0f};
};

// Selezione degli oggetti tramite intersezione raggio-sfera.
// Ogni sfera e' centrata nel vertice-anchor realmente disegnato da Geometry::drawAnchor().
class Picker {
public:
    explicit Picker(float radius = 0.20f);

    // Le coordinate del mouse sono espresse in pixel del framebuffer,
    // con origine nell'angolo superiore sinistro.
    // Restituisce l'indice dell'istanza selezionata, oppure -1.
    int pick(const Scene& scene, const Camera& camera,
             int width, int height, int x, int y,
             const glm::mat4* projectionOverride = nullptr) const;

    static PickingRay createRay(const Camera& camera,
                                int width, int height, int x, int y,
                                const glm::mat4* projectionOverride);
    void setPickingRadius(float radius);
    float pickingRadius() const;
    void setAnchorPickRadiusPixels(float pixels);
    float anchorPickRadiusPixels() const { return anchorPickRadiusPixels_; }

private:
    float radius_ = 0.20f;
    float anchorPickRadiusPixels_ = 7.0f;

    static bool intersectSphere(const PickingRay& ray,
                                const glm::vec3& center, float radius,
                                float& hitDistance);
};
