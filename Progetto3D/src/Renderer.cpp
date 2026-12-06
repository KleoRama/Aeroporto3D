#include "Renderer.h"
#include "Texture2D.h"
#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>

void Renderer::draw(const Scene& scene, const Camera& camera, float aspect,
                    bool wireframe, bool showAnchor, int selected,
                    const glm::mat4* projectionOverride, int hovered,
                    int selectedPart) const {
    const glm::mat4 projection = projectionOverride
        ? *projectionOverride : camera.projection(aspect);
    if (skyboxEnabled_) skybox_.draw(camera.view(), projection);

    shader_.use();
    shader_.setMatrix("uView", camera.view());
    shader_.setMatrix("uProjection", projection);
    shader_.setVec3("uCameraPosition", camera.position);
    shader_.setInt("uSpecularModel", specularModel_);
    shader_.setInt("uDiffuseTexture", 0);

    // Invio uniforme di entrambe le sorgenti luminose agli shader.
    static const char* kPosNames[2]  = { "uLightPositions[0]", "uLightPositions[1]" };
    static const char* kColNames[2]  = { "uLightColors[0]",    "uLightColors[1]" };
    static const char* kAmbNames[2]  = { "uLightAmbient[0]",   "uLightAmbient[1]" };
    static const char* kDiffNames[2] = { "uLightDiffuse[0]",   "uLightDiffuse[1]" };
    static const char* kSpecNames[2] = { "uLightSpecular[0]",  "uLightSpecular[1]" };
    static const char* kEnNames[2]   = { "uLightEnabled[0]",   "uLightEnabled[1]" };

    for (std::size_t i = 0; i < 2; ++i) {
        shader_.setVec3(kPosNames[i], lights_[i].position);
        shader_.setVec3(kColNames[i], lights_[i].color);
        shader_.setFloat(kAmbNames[i], lights_[i].ambientIntensity);
        shader_.setFloat(kDiffNames[i], lights_[i].diffuseIntensity);
        shader_.setFloat(kSpecNames[i], lights_[i].specularIntensity);
        shader_.setInt(kEnNames[i], lights_[i].enabled ? 1 : 0);
    }

    glPolygonMode(GL_FRONT_AND_BACK, wireframe ? GL_LINE : GL_FILL);
    for (std::size_t o = 0; o < scene.objectCount(); ++o) {
        const Object& object = scene.object(o);
        if (!object.visible) continue;
        for (std::size_t p = 0; p < object.instances.size(); ++p) {
            const Instance& part = object.instances[p];
            if (!part.visible) continue;
            const bool highlight = (static_cast<int>(o) == selected &&
                                    static_cast<int>(p) == selectedPart);
            const bool objWireframe = highlight && part.hasImportedMaterial && !wireframe;
            const Material& m = part.material;
            shader_.setMatrix("uModel", scene.worldMatrix(o, part));
            shader_.setVec3("uObjectColor", part.color);
            shader_.setInt("uUseUniformColor", part.useUniformColor ? 1 : 0);
            const glm::vec3 diffuse = static_cast<int>(o) == hovered
                ? glm::mix(m.diffuseColor, glm::vec3(1.0f, 0.88f, 0.27f), 0.60f)
                : m.diffuseColor;
            shader_.setVec3("uDiffuseColor", diffuse);
            shader_.setVec3("uSpecularColor", m.specularColor);
            shader_.setFloat("uShininess", m.shininess);
            shader_.setInt("uLighting", (m.lighting && globalLightingEnabled_) ? 1 : 0);
            shader_.setInt("uShadingMode", useGlobalShading_ ? globalShadingMode_ : m.shadingMode);
            shader_.setVec2("uUvTiling", m.uvTiling);

            const bool textured = globalTexturesEnabled_ && m.useTexture &&
                                  static_cast<bool>(m.diffuseTexture);
            shader_.setInt("uUseTexture", textured ? 1 : 0);
            if (textured) m.diffuseTexture->bind(0);
            else { glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, 0); }

            if (objWireframe) glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
            scene.geometry(part.geometryIndex).draw();
            if (objWireframe) glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

            // Contorno wireframe della sola parte selezionata (funzione editor).
            if (highlight && !wireframe && !objWireframe) {
                glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
                glEnable(GL_POLYGON_OFFSET_LINE);
                glPolygonOffset(-1.0f, -1.0f);
                glDepthFunc(GL_LEQUAL);
                glDepthMask(GL_FALSE);

                shader_.setVec3("uObjectColor", glm::vec3(1.0f, 0.95f, 0.12f));
                shader_.setVec3("uDiffuseColor", glm::vec3(1.0f));
                shader_.setInt("uUseUniformColor", 1);
                shader_.setInt("uUseTexture", 0);
                shader_.setInt("uLighting", 0);
                scene.geometry(part.geometryIndex).draw();

                glDepthMask(GL_TRUE);
                glDepthFunc(GL_LESS);
                glDisable(GL_POLYGON_OFFSET_LINE);
                glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
            }
        }
    }
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    // Marcatori visivi delle due sorgenti luminose.
    if (showLightMarker_) {
        const glm::vec3 markerColors[2] = {
            glm::vec3(1.0f, 0.92f, 0.18f), // Luce 1 (Sole): giallo caldo
            glm::vec3(0.35f, 0.90f, 1.0f)  // Luce 2 (Faro mobile): ciano brillante
        };
        shader_.setVec3("uDiffuseColor", glm::vec3(1.0f));
        shader_.setVec3("uSpecularColor", glm::vec3(0.0f));
        shader_.setFloat("uShininess", 1.0f);
        shader_.setInt("uUseUniformColor", 1);
        shader_.setInt("uUseTexture", 0);
        shader_.setInt("uLighting", 0);
        shader_.setInt("uShadingMode", 2);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, 0);

        for (std::size_t i = 0; i < 2; ++i) {
            if (!lights_[i].enabled) continue;
            glm::mat4 marker(1.0f);
            marker = glm::translate(marker, lights_[i].position);
            // Il sole lontano ha un marcatore leggermente piu' grande per essere visibile.
            const float radius = (i == 0) ? lightMarkerRadius_ * 2.2f : lightMarkerRadius_;
            marker = glm::scale(marker, glm::vec3(radius));
            shader_.setMatrix("uModel", marker);
            shader_.setVec3("uObjectColor", markerColors[i]);
            lightMarker_.draw();
        }
    }

    // Visualizzazione debug dei volumi AABB di collisione (wireframe verde).
    if (showColliders_ && collisionBoxes_ != nullptr) {
        glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
        shader_.setVec3("uObjectColor", glm::vec3(0.15f, 0.95f, 0.35f));
        shader_.setVec3("uDiffuseColor", glm::vec3(1.0f));
        shader_.setVec3("uSpecularColor", glm::vec3(0.0f));
        shader_.setInt("uUseUniformColor", 1);
        shader_.setInt("uUseTexture", 0);
        shader_.setInt("uLighting", 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, 0);

        for (const AABB& box : *collisionBoxes_) {
            const glm::vec3 center = 0.5f * (box.min + box.max);
            const glm::vec3 halfExtents = 0.5f * (box.max - box.min);
            glm::mat4 m(1.0f);
            m = glm::translate(m, center);
            m = glm::scale(m, halfExtents);
            shader_.setMatrix("uModel", m);
            debugBox_.draw();
        }
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    }

    if (!showAnchor) return;

    const GLboolean depthTest = glIsEnabled(GL_DEPTH_TEST);
    GLboolean depthWrite = GL_TRUE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    shader_.setVec3("uDiffuseColor", glm::vec3(1.0f));
    shader_.setVec3("uSpecularColor", glm::vec3(0.0f));
    shader_.setInt("uUseUniformColor", 1);
    shader_.setInt("uUseTexture", 0);
    shader_.setInt("uLighting", 0);

    // Una sola ancora per Object, anche quando contiene molte Instance.
    for (std::size_t o = 0; o < scene.objectCount(); ++o) {
        glm::vec3 center;
        if (!scene.objectAnchorWorld(o, center)) continue;
        const Object& obj = scene.object(o);
        for (const Instance& part : obj.instances) {
            if (!part.visible || !part.selectable) continue;
            const Geometry& geometry = scene.geometry(part.geometryIndex);
            if (!geometry.hasAnchor()) continue;
            const glm::mat4 M = scene.worldMatrix(o, part);
            const glm::vec3 original = glm::vec3(
                M * glm::vec4(geometry.localAnchor(), 1.0f));
            const glm::mat4 shift = glm::translate(glm::mat4(1.0f), center - original);
            shader_.setMatrix("uModel", shift * M);
            shader_.setVec3("uObjectColor",
                static_cast<int>(o) == hovered ? glm::vec3(1.0f, 1.0f, 0.1f) :
                static_cast<int>(o) == selected ? glm::vec3(0.1f, 0.8f, 1.0f) :
                glm::vec3(1.0f, 0.55f, 0.08f));
            geometry.drawAnchor(anchorSizePixels_);
            break;
        }
    }
    glDepthMask(depthWrite);
    if (depthTest) glEnable(GL_DEPTH_TEST);
    else glDisable(GL_DEPTH_TEST);
}
