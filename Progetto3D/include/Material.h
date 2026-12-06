#pragma once
#include <glm/glm.hpp>
#include <memory>
class Texture2D;

// Materiale Phong con texture, ripetizione UV e modalita di shading.
// Tutti i campi sono modificabili dalla GuiLayer.
struct Material {
    glm::vec3 diffuseColor{1.0f};
    glm::vec3 specularColor{1.0f};
    float shininess=32.0f;
    bool useTexture=false;
    // Fattori di ripetizione UV per l'istanza (GL_REPEAT).
    glm::vec2 uvTiling{1.0f, 1.0f};
    bool lighting=true; // Illuminazione abilitata per primitive e OBJ.
    // 0 = Flat (normale di faccia), 1 = Gouraud (luce ai vertici),
    // 2 = Phong (luce per frammento con normali interpolate).
    int shadingMode=2;
    std::shared_ptr<Texture2D> diffuseTexture;
};
