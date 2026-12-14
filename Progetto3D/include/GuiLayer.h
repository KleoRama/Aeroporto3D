#pragma once
#include "Scene.h"
#include "TextureLibrary.h"
#include <array>
#include <string>
#include <glm/glm.hpp>

struct GLFWwindow;
class Renderer;

struct VisitHudState {
    bool mouseCaptured = false;
    bool colliding = false;
    std::string hitObstacle;
    glm::vec3 cameraPos{0.0f};
    bool fourViews = false;
};

// GUI semplificata: seleziona sempre un Object, non livelli gerarchici diversi.
class GuiLayer {
public:
    GuiLayer(GLFWwindow* window, Scene& scene,
             const std::array<std::size_t, 7>& geometryIds, TextureLibrary& textures);
    ~GuiLayer();

    void beginFrame();
    void draw(Renderer& renderer, bool moveMode, bool moving,
              const VisitHudState& hudState);
    void render();

    const glm::vec4& background() const { return background_; }
    bool wireframe() const { return wireframe_; }
    bool showAnchor() const { return showAnchor_; }
    bool showCubemap() const { return showCubemap_; }
    bool navigationMode() const { return navigationMode_; }
    bool visitMode() const { return visitMode_; }
    bool showPanel() const { return showPanel_; }

    void setVisitMode(bool value) {
        visitMode_ = value;
        showAnchor_ = !value; // in Editor mostra gli anchor per il picking
    }
    void toggleVisitMode() { setVisitMode(!visitMode_); }
    void togglePanel() { showPanel_ = !showPanel_; }

    int selected() const { return selected_; } // indice di Object
    void setSelected(int id) {
        if (selected_ != id) {
            highlightedPart_ = -1;
            partIndex_ = 0;
            selectionTabPending_ = true;
        }
        selected_ = id;
    }
    void clearSelection() {
        selected_ = -1;
        highlightedPart_ = -1;
        partIndex_ = 0;
    }
    int selectedPart() const { return highlightedPart_; }

    void toggleWireframe() { wireframe_ = !wireframe_; }
    void toggleNavigationMode() { navigationMode_ = !navigationMode_; }
    void setAxis(const std::string& value) { axis_ = value; }
    const std::string& axis() const { return axis_; }
    void setOperation(const std::string& value) { operation_ = value; }
    const std::string& operation() const { return operation_; }
    void setMessage(const std::string& msg) { message_ = msg; }

    void resetVisitUi() {
        visitMode_ = true;
        wireframe_ = false;
        showAnchor_ = false;
        showCubemap_ = true;
        showHud_ = true;
        clearSelection();
    }

    // Flag one-shot impostati dai pulsanti GUI e letti nel loop di main.cpp
    bool consumeResetRequest() {
        const bool v = resetRequested_;
        resetRequested_ = false;
        return v;
    }
    bool consumeExitRequest() {
        const bool v = exitRequested_;
        exitRequested_ = false;
        return v;
    }
    bool consumeToggleCaptureRequest() {
        const bool v = toggleCaptureRequested_;
        toggleCaptureRequested_ = false;
        return v;
    }
    int consumeTeleportPreset() {
        const int v = teleportPresetRequested_;
        teleportPresetRequested_ = -1;
        return v;
    }

private:
    Scene& scene_;
    TextureLibrary& textures_;
    std::array<std::size_t, 7> geometryIds_;
    std::array<int, 7> counters_{};

    glm::vec4 background_{0.52f, 0.74f, 0.94f, 1.0f};
    bool visitMode_ = true;
    bool wireframe_ = false;
    bool showAnchor_ = false;
    bool showCubemap_ = true;
    bool navigationMode_ = true;
    bool showHud_ = true;
    bool showPanel_ = true;

    bool resetRequested_ = false;
    bool exitRequested_ = false;
    bool toggleCaptureRequested_ = false;
    int teleportPresetRequested_ = -1;

    int selected_ = -1;
    int type_ = 0;
    int partIndex_ = 0;
    int highlightedPart_ = -1;
    bool selectionTabPending_ = false;
    std::string axis_ = "Y", operation_ = "Nessuna";
    char texturePath_[512]{};
    std::shared_ptr<Texture2D> previewTexture_; // Tiene valida la texture della miniatura
    char modelPath_[512]{};
    std::string message_;
    bool normalizeObj_ = true;

    bool editTransform(Transform& transform);
    void drawVisitAndRenderingTab(Renderer& renderer, const VisitHudState& hudState);
    void drawEditorSceneTab(Renderer& renderer, bool moveMode, bool moving);
    void drawObjectEditor();
    void drawMaterials();
    void drawHudOverlay(const Renderer& renderer, const VisitHudState& hudState);
};
