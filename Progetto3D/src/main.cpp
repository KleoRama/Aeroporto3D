#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

#include "ShapeGenerator.h"
#include "Scene.h"
#include "Shader.h"
#include "Camera.h"
#include "Renderer.h"
#include "GuiLayer.h"
#include "TextureLibrary.h"
#include "Picker.h"
#include "ViewportManager.h"
#include "InputController.h"
#include "CollisionSystem.h"
#include "AirportBuilder.h"

int main() {
    // 1. Inizializzazione finestra GLFW e contesto OpenGL 3.3 Core.
    if (!glfwInit()) {
        std::cerr << "Errore: impossibile inizializzare GLFW.\n";
        return -1;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(
        1360, 800, "Aeroporto 3D - Progetto 2 Computer Graphics", nullptr, nullptr);
    if (!window) {
        std::cerr << "Errore: impossibile creare la finestra GLFW.\n";
        glfwTerminate();
        return -1;
    }
    glfwMakeContextCurrent(window);
    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
        std::cerr << "Errore: impossibile inizializzare GLAD.\n";
        glfwDestroyWindow(window);
        glfwTerminate();
        return -1;
    }
    glfwSwapInterval(1);
    glEnable(GL_DEPTH_TEST);

    // Lo scope distrugge ordinatamente tutte le risorse OpenGL prima del contesto GLFW.
    try {
        Shader shader("shaders/objects.vert", "shaders/objects.frag");
        Renderer renderer(shader);
        Picker picker(0.20f);

        Scene scene;
        TextureLibrary textures;
        Camera camera;
        CollisionSystem collisions;
        CameraCollider playerCollider;
        playerCollider.radius = 0.55f;
        playerCollider.eyeHeight = 1.75f;
        playerCollider.headClearance = 0.20f;

        // 2. Geometrie procedurali condivise (una sola copia GPU per ciascuna primitiva).
        AirportGeometries g;
        g.cube     = scene.addGeometry(ShapeGenerator::cube());
        g.plane    = scene.addGeometry(ShapeGenerator::plane());
        g.pyramid  = scene.addGeometry(ShapeGenerator::pyramid());
        g.sphere   = scene.addGeometry(ShapeGenerator::sphere(36, 24));
        g.torus    = scene.addGeometry(ShapeGenerator::torus(36, 20));
        g.cylinder = scene.addGeometry(ShapeGenerator::cylinder(28));
        g.cone     = scene.addGeometry(ShapeGenerator::cone(28));

        std::array<std::size_t, 7> geometryIds = {
            g.cube, g.plane, g.pyramid, g.sphere, g.torus, g.cylinder, g.cone
        };

        // 3. Costruzione della scena completa dell'Aeroporto Regionale.
        AirportBuilder::build(scene, textures, collisions, g);
        renderer.setCollisionBoxes(&collisions.boxes());

        // 4. Stato iniziale della telecamera in prima persona (dentro il Terminal).
        AirportBuilder::applyViewpointPreset(camera, 0, playerCollider.eyeHeight);

        GuiLayer gui(window, scene, geometryIds, textures);
        InputController input;
        ViewportManager viewportManager;

        auto resetVisitState = [&]() {
            input.setMouseCapture(window, false);
            viewportManager.exitFourViews();
            renderer.resetDefaults();
            gui.resetVisitUi();
            AirportBuilder::applyViewpointPreset(camera, 0, playerCollider.eyeHeight);
            collisions.rebuildFromScene(scene);
        };

        double lastTime = glfwGetTime();

        // 5. Ciclo principale di aggiornamento e rendering.
        while (!glfwWindowShouldClose(window)) {
            const double time = glfwGetTime();
            const float dt = std::min(static_cast<float>(time - lastTime), 0.05f);
            lastTime = time;
            glfwPollEvents();

            int width = 0, height = 0;
            glfwGetFramebufferSize(window, &width, &height);
            if (width < 2 || height < 2) continue;

            // Aggiorna animazioni leggere (radar Torre ATC) e gli AABB di collisione.
            AirportBuilder::updateAnimations(scene, dt);
            collisions.rebuildFromScene(scene);

            VisitHudState hudState;
            hudState.mouseCaptured = input.freeLook();
            hudState.colliding = input.lastCollided();
            hudState.hitObstacle = input.lastHitLabel();
            hudState.cameraPos = camera.position;
            hudState.fourViews = viewportManager.fourViews();

            gui.beginFrame();
            gui.draw(renderer, input.moveMode(), input.moving(), hudState);

            // Azioni richieste dai pulsanti GUI o dalle scorciatoie.
            if (gui.consumeExitRequest()) {
                glfwSetWindowShouldClose(window, true);
            }
            if (gui.consumeToggleCaptureRequest()) {
                input.toggleMouseCapture(window, viewportManager);
            }
            const int preset = gui.consumeTeleportPreset();
            if (preset >= 0) {
                input.setMouseCapture(window, false);
                viewportManager.exitFourViews();
                gui.setVisitMode(true);
                AirportBuilder::applyViewpointPreset(camera, preset, playerCollider.eyeHeight);
            }
            if (gui.consumeResetRequest() || input.consumeResetShortcut()) {
                resetVisitState();
            }

            picker.setAnchorPickRadiusPixels(renderer.anchorSizePixels() * 0.5f + 2.0f);
            renderer.setSkyboxEnabled(gui.showCubemap());

            input.update(window, camera, scene, gui, picker,
                         viewportManager, collisions, playerCollider, dt);

            glViewport(0, 0, width, height);
            glClearColor(gui.background().r, gui.background().g,
                         gui.background().b, gui.background().a);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

            const int hoveredIndex = input.updateSelectionAndHover(
                window, scene, camera, gui, picker, viewportManager);

            viewportManager.draw(
                scene, renderer, camera, width, height,
                gui.wireframe(),
                gui.showAnchor(),
                gui.selected(),
                hoveredIndex,
                gui.selectedPart());

            input.drawHoveredLabel(scene, hoveredIndex);
            gui.render();
            glfwSwapBuffers(window);
        }
    } catch (const std::exception& e) {
        std::cerr << "Errore applicazione: " << e.what() << '\n';
        glfwDestroyWindow(window);
        glfwTerminate();
        return -1;
    }

    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
