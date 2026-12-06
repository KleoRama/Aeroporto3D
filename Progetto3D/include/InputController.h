#pragma once

#include "CollisionSystem.h"
#include <glm/glm.hpp>
#include <string>

struct GLFWwindow;
struct Transform;
class Camera;
class Scene;
class GuiLayer;
class Picker;
class ViewportManager;

// Gestisce l'interazione utente sia in Modalita' Visita 1a Persona (con collisioni)
// sia in Modalita' Editor 3D (picking, 4 viste F5, spostamento oggetti G/T/R/H).
class InputController {
public:
    void update(GLFWwindow* window, Camera& camera, Scene& scene,
                GuiLayer& gui, const Picker& picker,
                ViewportManager& viewportManager,
                const CollisionSystem& collisions,
                const CameraCollider& collider,
                float dt);

    // Applica il picking pendente (in modalita' Editor) e restituisce l'Object sotto il mouse.
    int updateSelectionAndHover(GLFWwindow* window, Scene& scene,
                                Camera& camera, GuiLayer& gui,
                                const Picker& picker,
                                ViewportManager& viewportManager);

    static void drawHoveredLabel(const Scene& scene, int hoveredIndex);

    void setMouseCapture(GLFWwindow* window, bool enabled);
    void toggleMouseCapture(GLFWwindow* window, const ViewportManager& viewportManager);

    bool moveMode() const { return state_.moveMode; }
    bool moving() const { return state_.moving; }
    bool freeLook() const { return state_.freeLook; }
    bool lastCollided() const { return state_.lastCollided; }
    const std::string& lastHitLabel() const { return state_.lastHitLabel; }

    bool consumeResetShortcut() {
        const bool v = state_.resetRequested;
        state_.resetRequested = false;
        return v;
    }

private:
    struct InputState {
        bool mouseDown = false;
        bool rightMouseDown = false;
        bool rightLooking = false;
        double rightLastX = 0.0;
        double rightLastY = 0.0;

        bool pickPending = false;
        double pickX = 0.0, pickY = 0.0;
        double pressedX = 0.0, pressedY = 0.0;
        bool canPick = false;
        bool draggingScene = false;
        int navigationRegionKind = -1;

        bool previousTab = false;
        bool previousSpace = false;
        bool previousDelete = false;
        bool previousF2 = false;
        bool previousF5 = false;
        bool previousF6 = false;
        bool previousHome = false;
        bool previousG = false;
        bool previousEscape = false;

        bool freeLook = false;
        bool freeLookMouseReady = false;
        double freeLookLastX = 0.0;
        double freeLookLastY = 0.0;

        bool moveMode = false;
        bool moving = false;
        Transform* moveTarget = nullptr;
        glm::vec3 originalPosition{0.0f};
        glm::vec3 anchorAtPress{0.0f};
        glm::vec3 grabPoint{0.0f};
        glm::vec3 planeNormal{0.0f, 1.0f, 0.0f};
        glm::mat3 parentToWorld{1.0f};
        int dragRegionKind = 3;
        double lastX = 0.0;
        double lastY = 0.0;

        bool lastCollided = false;
        std::string lastHitLabel;
        bool resetRequested = false;
    };

    InputState state_;
};
