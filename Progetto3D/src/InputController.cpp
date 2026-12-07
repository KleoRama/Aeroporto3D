#include "InputController.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/constants.hpp>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <string>

#include "Camera.h"
#include "Scene.h"
#include "GuiLayer.h"
#include "Picker.h"
#include "ViewportManager.h"

static bool selectedTransform(Scene& scene, const GuiLayer& gui,
                              Transform*& target, glm::mat3& parentLinear,
                              glm::vec3& anchor) {
    target = nullptr;
    parentLinear = glm::mat3(1.0f);
    if (gui.selected() < 0 ||
        static_cast<std::size_t>(gui.selected()) >= scene.objectCount()) return false;
    const std::size_t index = static_cast<std::size_t>(gui.selected());
    target = &scene.object(index);
    return scene.objectAnchorWorld(index, anchor);
}

static bool rayPlanePoint(const PickingRay& ray, const glm::vec3& point,
                          const glm::vec3& normal, glm::vec3& result) {
    const float denominator = glm::dot(ray.direction, normal);
    if (std::abs(denominator) < 1e-5f) return false;
    const float t = glm::dot(point - ray.origin, normal) / denominator;
    if (t < 0.0f) return false;
    result = ray.origin + t * ray.direction;
    return true;
}

static bool isCurrentSelection(const Scene&, const GuiLayer& gui, int hit) {
    return hit >= 0 && gui.selected() == hit;
}

void InputController::setMouseCapture(GLFWwindow* window, bool enabled) {
    state_.freeLook = enabled;
    state_.freeLookMouseReady = false;
    state_.mouseDown = false;
    state_.draggingScene = false;
    state_.canPick = false;
    state_.rightLooking = false;
    glfwSetInputMode(window, GLFW_CURSOR,
                     enabled ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
}

void InputController::toggleMouseCapture(GLFWwindow* window,
                                         const ViewportManager& viewportManager) {
    if (state_.freeLook || !viewportManager.fourViews()) {
        setMouseCapture(window, !state_.freeLook);
    }
}

void InputController::update(GLFWwindow* window, Camera& camera, Scene& scene,
                             GuiLayer& gui, const Picker& picker,
                             ViewportManager& viewportManager,
                             const CollisionSystem& collisions,
                             const CameraCollider& collider,
                             float dt) {
    InputState& input = state_;
    input.lastCollided = false;

    // -------------------------------------------------------------------------
    // 1. TASTO ESC: rilascia mouse / annulla operazione / chiude app.
    // -------------------------------------------------------------------------
    const bool escapePressed = glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS;
    if (escapePressed && !input.previousEscape) {
        if (input.freeLook) {
            setMouseCapture(window, false);
        } else if (input.moving && input.moveTarget) {
            input.moveTarget->position = input.originalPosition;
            input.moveTarget->updateModelMatrix();
            input.moving = false;
            input.moveTarget = nullptr;
            input.moveMode = false;
            input.canPick = false;
        } else if (input.moveMode) {
            input.moveMode = false;
        } else {
            glfwSetWindowShouldClose(window, true);
        }
    }
    input.previousEscape = escapePressed;
    if (escapePressed) return;

    const bool keyboardOnGui = !input.freeLook && ImGui::GetIO().WantCaptureKeyboard;
    const bool mouseOnGui = !input.freeLook && (ImGui::GetIO().WantCaptureMouse ||
                            ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow));

    // -------------------------------------------------------------------------
    // 2. SCORCIATOIE GLOBALI (F2, HOME, TAB, F6)
    // -------------------------------------------------------------------------
    if (!keyboardOnGui) {
        const bool f2 = glfwGetKey(window, GLFW_KEY_F2) == GLFW_PRESS;
        if (f2 && !input.previousF2) gui.togglePanel();
        input.previousF2 = f2;

        const bool home = glfwGetKey(window, GLFW_KEY_HOME) == GLFW_PRESS;
        if (home && !input.previousHome) {
            setMouseCapture(window, false);
            input.resetRequested = true;
        }
        input.previousHome = home;

        const bool tab = glfwGetKey(window, GLFW_KEY_TAB) == GLFW_PRESS;
        if (tab && !input.previousTab) {
            setMouseCapture(window, false);
            gui.toggleVisitMode();
            if (gui.visitMode()) {
                viewportManager.exitFourViews();
                glm::vec3 snapped = camera.position;
                snapped.y = collider.eyeHeight;
                camera.setPositionKeepingLook(snapped);
            }
        }
        input.previousTab = tab;

        const bool f6 = glfwGetKey(window, GLFW_KEY_F6) == GLFW_PRESS;
        if (f6 && !input.previousF6) {
            toggleMouseCapture(window, viewportManager);
        }
        input.previousF6 = f6;
    }

    // -------------------------------------------------------------------------
    // 3. MODALITA' VISITA IN PRIMA PERSONA CON COLLISIONI
    // -------------------------------------------------------------------------
    if (gui.visitMode()) {
        if (viewportManager.fourViews()) {
            viewportManager.exitFourViews();
        }

        // F5 passa rapidamente alla modalita' Editor con le 4 viste.
        if (!keyboardOnGui) {
            const bool f5 = glfwGetKey(window, GLFW_KEY_F5) == GLFW_PRESS;
            if (f5 && !input.previousF5) {
                setMouseCapture(window, false);
                gui.setVisitMode(false);
                viewportManager.toggleFourViews(scene);
                input.previousF5 = f5;
                return;
            }
            input.previousF5 = f5;
        }

        // A. Rotazione della vista (SEMPRE attiva anche quando il movimento e' bloccato).
        double x = 0.0, y = 0.0;
        glfwGetCursorPos(window, &x, &y);
        const bool rightBtn = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;

        if (input.freeLook) {
            if (input.freeLookMouseReady) {
                camera.rotateFreeLook(static_cast<float>(x - input.freeLookLastX),
                                      static_cast<float>(y - input.freeLookLastY),
                                      0.0028f);
            }
            input.freeLookLastX = x;
            input.freeLookLastY = y;
            input.freeLookMouseReady = true;
        } else {
            if (rightBtn && !input.rightMouseDown && !mouseOnGui) {
                input.rightLooking = true;
                input.rightLastX = x;
                input.rightLastY = y;
            }
            if (!rightBtn) input.rightLooking = false;
            if (input.rightLooking) {
                camera.rotateFreeLook(static_cast<float>(x - input.rightLastX),
                                      static_cast<float>(y - input.rightLastY),
                                      0.0038f);
                input.rightLastX = x;
                input.rightLastY = y;
            }
        }
        input.rightMouseDown = rightBtn;

        if (!keyboardOnGui) {
            const float lookSpeed = 1.85f * dt;
            float yawStep = 0.0f, pitchStep = 0.0f;
            if (glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS)  yawStep -= lookSpeed;
            if (glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS) yawStep += lookSpeed;
            if (glfwGetKey(window, GLFW_KEY_UP) == GLFW_PRESS)    pitchStep -= lookSpeed;
            if (glfwGetKey(window, GLFW_KEY_DOWN) == GLFW_PRESS)  pitchStep += lookSpeed;
            if (yawStep != 0.0f || pitchStep != 0.0f) {
                camera.rotateFreeLook(yawStep, pitchStep, 1.0f);
            }

            // B. Spostamento sul piano XZ indipendente dal framerate (delta time) + collisioni.
            const bool sprint = (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS) ||
                                (glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS);
            const float speed = sprint ? 15.5f : 7.2f;
            const float step = speed * dt;

            float forward = 0.0f, right = 0.0f;
            if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) forward += step;
            if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) forward -= step;
            if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) right += step;
            if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) right -= step;

            // Normalizza il movimento diagonale per mantenere velocita' costante.
            if (forward != 0.0f && right != 0.0f) {
                const float invSqrt2 = 0.70710678f;
                forward *= invSqrt2;
                right *= invSqrt2;
            }

            glm::vec3 currentPos = camera.position;
            currentPos.y = collider.eyeHeight;

            if (forward != 0.0f || right != 0.0f) {
                const glm::vec3 delta = camera.computeFreeLookDelta(forward, right, 0.0f);
                glm::vec3 desiredPos = currentPos + delta;
                desiredPos.y = collider.eyeHeight;

                std::string hitLabel;
                bool collided = false;
                const glm::vec3 resolved = collisions.resolveMovement(
                    currentPos, desiredPos, collider, &collided, &hitLabel);
                camera.setPositionKeepingLook(resolved);
                input.lastCollided = collided;
                if (collided) input.lastHitLabel = hitLabel;
            } else if (std::abs(camera.position.y - collider.eyeHeight) > 1e-4f) {
                camera.setPositionKeepingLook(currentPos);
            }
        }
        return;
    }

    // -------------------------------------------------------------------------
    // 4. MODALITA' EDITOR 3D (funzionalita' di Base1 integralmente conservate)
    // -------------------------------------------------------------------------
    if (input.freeLook) {
        double x = 0.0, y = 0.0;
        glfwGetCursorPos(window, &x, &y);
        if (input.freeLookMouseReady) {
            camera.rotateFreeLook(static_cast<float>(x - input.freeLookLastX),
                                  static_cast<float>(y - input.freeLookLastY), 0.003f);
        }
        input.freeLookLastX = x;
        input.freeLookLastY = y;
        input.freeLookMouseReady = true;
        const float step = 12.0f * dt;
        float forward = 0.0f, right = 0.0f, vertical = 0.0f;
        if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) forward += step;
        if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) forward -= step;
        if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) right += step;
        if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) right -= step;
        if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS) vertical += step;
        if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS) vertical -= step;
        camera.moveFreeLook(forward, right, vertical);

        const bool f5 = glfwGetKey(window, GLFW_KEY_F5) == GLFW_PRESS;
        if (f5 && !input.previousF5) {
            setMouseCapture(window, false);
            viewportManager.toggleFourViews(scene);
        }
        input.previousF5 = f5;
        return;
    }

    if (!keyboardOnGui) {
        const bool f5 = glfwGetKey(window, GLFW_KEY_F5) == GLFW_PRESS;
        if (f5 && !input.previousF5) viewportManager.toggleFourViews(scene);
        input.previousF5 = f5;

        const bool g = glfwGetKey(window, GLFW_KEY_G) == GLFW_PRESS;
        if (g && !input.previousG && !input.moving) input.moveMode = !input.moveMode;
        input.previousG = g;

        const bool space = glfwGetKey(window, GLFW_KEY_SPACE) == GLFW_PRESS;
        if (space && !input.previousSpace) gui.toggleWireframe();
        input.previousSpace = space;

        if (glfwGetKey(window, GLFW_KEY_1) == GLFW_PRESS) gui.setAxis("X");
        if (glfwGetKey(window, GLFW_KEY_2) == GLFW_PRESS) gui.setAxis("Y");
        if (glfwGetKey(window, GLFW_KEY_3) == GLFW_PRESS) gui.setAxis("Z");

        if (viewportManager.fourViews()) {
            if (glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS)
                viewportManager.orbitPerspective(-dt, 0);
            if (glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS)
                viewportManager.orbitPerspective(dt, 0);
            if (glfwGetKey(window, GLFW_KEY_UP) == GLFW_PRESS)
                viewportManager.orbitPerspective(0, dt);
            if (glfwGetKey(window, GLFW_KEY_DOWN) == GLFW_PRESS)
                viewportManager.orbitPerspective(0, -dt);
            const float step = 25.0f * dt;
            if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS)
                viewportManager.movePerspective(step, 0, 0);
            if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS)
                viewportManager.movePerspective(-step, 0, 0);
            if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS)
                viewportManager.movePerspective(0, -step, 0);
            if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS)
                viewportManager.movePerspective(0, step, 0);
            if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS)
                viewportManager.movePerspective(0, 0, step);
            if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS)
                viewportManager.movePerspective(0, 0, -step);
        } else {
            if (glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS) camera.orbit(-dt, 0);
            if (glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS) camera.orbit(dt, 0);
            if (glfwGetKey(window, GLFW_KEY_UP) == GLFW_PRESS) camera.orbit(0, dt);
            if (glfwGetKey(window, GLFW_KEY_DOWN) == GLFW_PRESS) camera.orbit(0, -dt);
            const float step = 12.0f * dt;
            if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) camera.moveLocal(step, 0, 0);
            if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) camera.moveLocal(-step, 0, 0);
            if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) camera.moveLocal(0, -step, 0);
            if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) camera.moveLocal(0, step, 0);
            if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS) camera.moveLocal(0, 0, step);
            if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS) camera.moveLocal(0, 0, -step);
        }

        // TRS sull'Object selezionato.
        Transform* target = nullptr;
        if (gui.selected() >= 0 &&
            static_cast<std::size_t>(gui.selected()) < scene.objectCount())
            target = &scene.object(static_cast<std::size_t>(gui.selected()));
        if (target && !input.moving) {
            glm::vec3 axis(0.0f);
            if (gui.axis() == "X") axis.x = 1;
            else if (gui.axis() == "Z") axis.z = 1;
            else axis.y = 1;
            bool changed = false;
            if (glfwGetKey(window, GLFW_KEY_T) == GLFW_PRESS) {
                target->position += axis * (3.0f * dt);
                gui.setOperation("Traslazione"); changed = true;
            }
            if (glfwGetKey(window, GLFW_KEY_R) == GLFW_PRESS) {
                target->rotation += axis * glm::degrees(dt);
                gui.setOperation("Rotazione"); changed = true;
            }
            if (glfwGetKey(window, GLFW_KEY_H) == GLFW_PRESS) {
                target->scale *= 1.0f + dt * 0.5f;
                gui.setOperation("Scalatura"); changed = true;
            }
            if (changed) target->updateModelMatrix();
        }
        const bool del = glfwGetKey(window, GLFW_KEY_DELETE) == GLFW_PRESS;
        if (del && !input.previousDelete) {
            if (gui.selected() >= 0) {
                scene.removeObject(static_cast<std::size_t>(gui.selected()));
                gui.clearSelection();
            }
        }
        input.previousDelete = del;
    }

    // Mouse in modalita' Editor: picking, trascinamento con G, orbit/pan.
    double x = 0.0, y = 0.0;
    glfwGetCursorPos(window, &x, &y);
    const bool left = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;

    if (left && !input.mouseDown) {
        input.draggingScene = !mouseOnGui;
        input.canPick = !mouseOnGui;
        input.pressedX = x;
        input.pressedY = y;
        input.navigationRegionKind = !mouseOnGui
            ? viewportManager.regionAtCursor(window, x, y) : -1;

        const int pressedHit = !mouseOnGui
            ? viewportManager.pickAtCursor(window, scene, camera, picker, x, y)
            : -1;
        if (input.moveMode && !mouseOnGui &&
            isCurrentSelection(scene, gui, pressedHit)) {
            Transform* target = nullptr;
            glm::mat3 parentLinear(1.0f);
            glm::vec3 anchor(0.0f);
            MouseRegionRay mouseRay;
            if (selectedTransform(scene, gui, target, parentLinear, anchor) &&
                target && viewportManager.cursorRay(window, camera, x, y, mouseRay)) {
                if (std::abs(glm::determinant(parentLinear)) > 1e-15f) {
                    glm::vec3 normal(0.0f, 1.0f, 0.0f);
                    if (mouseRay.kind == 0) normal = glm::vec3(0, 0, 1);
                    if (mouseRay.kind == 1) normal = glm::vec3(0, 1, 0);
                    if (mouseRay.kind == 2) normal = glm::vec3(1, 0, 0);
                    glm::vec3 hit;
                    if (rayPlanePoint(mouseRay.ray, anchor, normal, hit)) {
                        input.moving = true;
                        input.moveTarget = target;
                        input.originalPosition = target->position;
                        input.anchorAtPress = anchor;
                        input.grabPoint = hit;
                        input.planeNormal = normal;
                        input.parentToWorld = parentLinear;
                        input.dragRegionKind = mouseRay.kind;
                        input.canPick = false;
                        gui.setOperation("Traslazione mouse");
                    }
                }
            }
        }
    }

    if (input.moving && left && input.moveTarget) {
        MouseRegionRay mouseRay;
        if (viewportManager.cursorRay(window, camera, x, y, mouseRay) &&
            mouseRay.kind == input.dragRegionKind) {
            glm::vec3 hit;
            if (rayPlanePoint(mouseRay.ray, input.anchorAtPress,
                              input.planeNormal, hit)) {
                const glm::vec3 deltaWorld = hit - input.grabPoint;
                const glm::vec3 deltaLocal =
                    glm::inverse(input.parentToWorld) * deltaWorld;
                input.moveTarget->position = input.originalPosition + deltaLocal;
                input.moveTarget->updateModelMatrix();
            }
        }
    }

    if (!left && input.mouseDown) {
        if (input.moving) {
            input.moving = false;
            input.moveTarget = nullptr;
            input.canPick = false;
        } else if (input.canPick && !mouseOnGui &&
                   std::abs(x - input.pressedX) < 4.0 &&
                   std::abs(y - input.pressedY) < 4.0) {
            input.pickPending = true;
            input.pickX = x;
            input.pickY = y;
        }
    }

    const double dxFromPress = x - input.pressedX;
    const double dyFromPress = y - input.pressedY;
    const bool isMouseDrag =
        dxFromPress * dxFromPress + dyFromPress * dyFromPress >= 16.0;

    if (left && input.mouseDown && input.draggingScene &&
        !input.moving && !mouseOnGui &&
        (gui.navigationMode() || viewportManager.fourViews()) && isMouseDrag) {
        input.canPick = false;
        const float dx = float(x - input.lastX);
        const float dy = float(y - input.lastY);
        if (!viewportManager.fourViews()) {
            camera.orbit(dx * 0.007f, -dy * 0.007f);
        } else if (viewportManager.regionAtCursor(window, x, y) ==
                   input.navigationRegionKind) {
            if (input.navigationRegionKind == 3) {
                viewportManager.orbitPerspective(dx * 0.007f, -dy * 0.007f);
            } else if (input.navigationRegionKind >= 0 &&
                       input.navigationRegionKind <= 2) {
                int fw = 0, fh = 0;
                glfwGetFramebufferSize(window, &fw, &fh);
                viewportManager.panOrthographic(input.navigationRegionKind,
                                                dx, dy, fh / 2, fw / 2);
            }
        }
    }

    if (!left) input.draggingScene = false;
    input.mouseDown = left;
    input.lastX = x;
    input.lastY = y;
}

int InputController::updateSelectionAndHover(GLFWwindow* window, Scene& scene,
                                             Camera& camera, GuiLayer& gui,
                                             const Picker& picker,
                                             ViewportManager& viewportManager) {
    InputState& input = state_;
    if (gui.visitMode()) {
        input.pickPending = false;
        return -1;
    }

    if (!input.freeLook && input.pickPending) {
        const int selectedIndex = viewportManager.pickAtCursor(
            window, scene, camera, picker, input.pickX, input.pickY);
        gui.setSelected(selectedIndex);
        input.pickPending = false;
    }

    int hoveredIndex = -1;
    double mouseX = 0.0, mouseY = 0.0;
    glfwGetCursorPos(window, &mouseX, &mouseY);
    const bool mouseOnGui = ImGui::GetIO().WantCaptureMouse ||
        ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow);
    if (!input.freeLook && gui.showAnchor() && !mouseOnGui &&
        !input.moving && !input.mouseDown) {
        hoveredIndex = viewportManager.pickAtCursor(
            window, scene, camera, picker, mouseX, mouseY);
    }
    return hoveredIndex;
}

void InputController::drawHoveredLabel(const Scene& scene, int hoveredIndex) {
    if (hoveredIndex < 0 ||
        static_cast<std::size_t>(hoveredIndex) >= scene.objectCount()) return;

    const std::string label = scene.object(
        static_cast<std::size_t>(hoveredIndex)).name;
    const ImVec2 textSize = ImGui::CalcTextSize(label.c_str());
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const ImVec2 cursor = ImGui::GetMousePos();
    const float labelWidth = textSize.x + 18.0f;
    const float labelHeight = textSize.y + 12.0f;
    const float x = std::max(0.0f,
        std::min(cursor.x + 18.0f, display.x - labelWidth));
    const float y = std::max(0.0f,
        std::min(cursor.y + 18.0f, display.y - labelHeight));
    ImDrawList* overlay = ImGui::GetForegroundDrawList();
    overlay->AddRectFilled(ImVec2(x, y),
        ImVec2(x + labelWidth, y + labelHeight),
        IM_COL32(24, 34, 48, 235), 4.0f);
    overlay->AddText(ImVec2(x + 9.0f, y + 6.0f),
        IM_COL32(255, 242, 125, 255), label.c_str());
}
