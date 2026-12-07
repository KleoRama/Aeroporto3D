#pragma once

#include "Scene.h"
#include "Shader.h"
#include "Camera.h"
#include "Geometry.h"
#include "ShapeGenerator.h"
#include "Skybox.h"
#include "CollisionSystem.h"

#include <array>
#include <vector>

// Parametri di una singola sorgente luminosa.
struct LightSource {
    glm::vec3 position{0.0f, 10.0f, 0.0f};
    glm::vec3 color{1.0f, 1.0f, 1.0f};
    float ambientIntensity = 0.15f;
    float diffuseIntensity = 0.75f;
    float specularIntensity = 0.50f;
    bool enabled = true;
};

// Renderer didattico con 2 sorgenti luminose, shading Flat/Gouraud/Phong,
// modello speculare Phong/Blinn-Phong, skybox cubemap e debug AABB opzionale.
class Renderer {
public:
    explicit Renderer(const Shader& shader)
        : shader_(shader),
          lightMarker_(ShapeGenerator::sphere(16, 10)),
          debugBox_(ShapeGenerator::cube()) {
        resetDefaults();
    }

    void resetDefaults() {
        // Luce 1: Sole diurno (coerente con la direzione del sole nella skybox).
        lights_[0].position = glm::vec3(58.0f, 65.0f, 68.0f);
        lights_[0].color = glm::vec3(1.0f, 0.97f, 0.91f);
        lights_[0].ambientIntensity = 0.24f;
        lights_[0].diffuseIntensity = 0.76f;
        lights_[0].specularIntensity = 0.45f;
        lights_[0].enabled = true;

        // Luce 2: Faro mobile da piazzale/hangar (regolabile indipendentemente via GUI X/Y/Z).
        lights_[1].position = glm::vec3(-40.5f, 6.0f, -10.5f);
        lights_[1].color = glm::vec3(0.84f, 0.93f, 1.0f);
        lights_[1].ambientIntensity = 0.08f;
        lights_[1].diffuseIntensity = 0.68f;
        lights_[1].specularIntensity = 0.78f;
        lights_[1].enabled = true;

        globalShadingMode_ = 2;      // 2 = Phong shading
        useGlobalShading_ = true;    // Controllo rapido globale dalla GUI
        specularModel_ = 0;          // 0 = Phong, 1 = Blinn-Phong
        globalLightingEnabled_ = true;
        globalTexturesEnabled_ = true;
        skyboxEnabled_ = true;
        showLightMarker_ = true;
        lightMarkerRadius_ = 0.35f;
        showColliders_ = false;
    }

    void draw(const Scene& scene, const Camera& camera, float aspect,
              bool wireframe, bool showAnchor, int selected,
              const glm::mat4* projectionOverride = nullptr,
              int hovered = -1, int selectedPart = -1) const;

    void setAnchorSizePixels(float pixels) {
        anchorSizePixels_ = glm::clamp(pixels, 3.0f, 35.0f);
    }
    float anchorSizePixels() const { return anchorSizePixels_; }

    void setSkyboxEnabled(bool value) { skyboxEnabled_ = value; }
    bool skyboxEnabled() const { return skyboxEnabled_; }

    // Accesso alle due sorgenti luminose (indice 0 = Luce 1, indice 1 = Luce 2).
    LightSource& light(std::size_t index) { return lights_.at(index); }
    const LightSource& light(std::size_t index) const { return lights_.at(index); }

    // Metodi di compatibilita' con Base1 (agiscono sulla Luce 1).
    void setLightPosition(const glm::vec3& position) { lights_[0].position = position; }
    const glm::vec3& lightPosition() const { return lights_[0].position; }

    void setLight2Position(const glm::vec3& position) { lights_[1].position = position; }
    const glm::vec3& light2Position() const { return lights_[1].position; }

    void setShowLightMarker(bool value) { showLightMarker_ = value; }
    bool showLightMarker() const { return showLightMarker_; }

    void setLightMarkerRadius(float value) {
        if (value > 0.0f) lightMarkerRadius_ = value;
    }
    float lightMarkerRadius() const { return lightMarkerRadius_; }

    // Modalita' di shading: 0 = Flat, 1 = Gouraud, 2 = Phong.
    void setGlobalShadingMode(int mode) { globalShadingMode_ = glm::clamp(mode, 0, 2); }
    int globalShadingMode() const { return globalShadingMode_; }

    void setUseGlobalShading(bool value) { useGlobalShading_ = value; }
    bool useGlobalShading() const { return useGlobalShading_; }

    // Modello speculare (separato dallo shading): 0 = Phong, 1 = Blinn-Phong.
    void setSpecularModel(int model) { specularModel_ = glm::clamp(model, 0, 1); }
    int specularModel() const { return specularModel_; }

    // Interruttori globali per confronti didattici (illuminazione / texture).
    void setGlobalLightingEnabled(bool value) { globalLightingEnabled_ = value; }
    bool globalLightingEnabled() const { return globalLightingEnabled_; }

    void setGlobalTexturesEnabled(bool value) { globalTexturesEnabled_ = value; }
    bool globalTexturesEnabled() const { return globalTexturesEnabled_; }

    // Visualizzazione wireframe opzionale dei volumi AABB di collisione.
    void setCollisionBoxes(const std::vector<AABB>* boxes) { collisionBoxes_ = boxes; }
    void setShowColliders(bool value) { showColliders_ = value; }
    bool showColliders() const { return showColliders_; }

private:
    const Shader& shader_;
    Geometry lightMarker_;
    Geometry debugBox_;
    Skybox skybox_;
    bool skyboxEnabled_ = true;
    float anchorSizePixels_ = 10.0f;

    std::array<LightSource, 2> lights_{};
    bool showLightMarker_ = true;
    float lightMarkerRadius_ = 0.35f;

    int globalShadingMode_ = 2;
    bool useGlobalShading_ = true;
    int specularModel_ = 0;
    bool globalLightingEnabled_ = true;
    bool globalTexturesEnabled_ = true;

    const std::vector<AABB>* collisionBoxes_ = nullptr;
    bool showColliders_ = false;
};
