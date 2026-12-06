#pragma once

#include "Camera.h"
#include "Picker.h"
#include <array>
#include <glm/glm.hpp>

struct GLFWwindow;
class Scene;
class Renderer;

// Una porzione del framebuffer in pixel OpenGL (origine in basso a sinistra).
struct ViewRegion {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    int kind = 3; // 0 = frontale, 1 = alto, 2 = laterale, 3 = prospettica
};

// Informazioni per lo spostamento di un oggetto nella vista sotto il mouse.
struct MouseRegionRay {
    Camera camera;
    PickingRay ray;
    int kind = 3;
};

class ViewportManager {
public:
    bool fourViews() const { return fourViews_; }
    void exitFourViews() { fourViews_ = false; }

    // F5: passa fra vista singola e quattro viste.
    // Quando attiviamo le quattro viste, misuriamo la scena (bounding box).
    // La camera principale non viene cambiata.
    void toggleFourViews(const Scene& scene);

    // In modalita' F5 la prospettiva ha una camera propria, modificabile.
    void orbitPerspective(float horizontal, float vertical);
    void movePerspective(float forward, float right, float vertical);

    // Sposta (pan) una vista ortografica lungo i suoi assi sullo schermo.
    // Il movimento e' espresso in pixel del mouse, non in coordinate 3D.
    void panOrthographic(int kind, float dx, float dy, int viewportHeight,
                         int viewportWidth);

    // Individua la vista sotto il cursore. -1 se fuori dal framebuffer.
    int regionAtCursor(GLFWwindow* window, double x, double y) const;

    // Rendering della scena con una oppure quattro viewport.
    void draw(const Scene& scene, Renderer& renderer,
              const Camera& camera, int width, int height,
              bool wireframe, bool showAnchor, int selected,
              int hovered = -1, int selectedPart = -1) const;

    // Picking e trascinamento usano ESATTAMENTE le stesse camere e
    // proiezioni utilizzate per il rendering.
    bool cursorRay(GLFWwindow* window, const Camera& camera,
                   double cursorX, double cursorY,
                   MouseRegionRay& result) const;

    int pickAtCursor(GLFWwindow* window, const Scene& scene,
                     const Camera& camera, const Picker& picker,
                     double cursorX, double cursorY) const;

private:
    bool fourViews_ = false; // All'avvio: una sola vista prospettica.

    // Bounding box della scena, calcolato quando si preme F5.
    bool hasBounds_ = false;
    glm::vec3 boundsMin_{0.0f};
    glm::vec3 boundsMax_{0.0f};
    glm::vec3 sceneCenter_{0.0f};

    // Bounding box completo: usato solo per distanze e far plane.
    // Anche gli Object esclusi dall'auto-fit devono rimanere renderizzabili.
    glm::vec3 fullBoundsMin_{0.0f};
    glm::vec3 fullBoundsMax_{0.0f};

    // Stato di navigazione delle QUATTRO viste, indipendente dalla camera singola.
    Camera perspectiveFourCamera_;
    std::array<glm::vec3, 3> orthoCenters_{};

    void updateSceneBounds(const Scene& scene);
    std::array<glm::vec3, 8> boundsCorners() const;

    // Estensione ortografica iniziale: cambia solo con il bounding box.
    float orthoHalfHeight(int kind, int width, int height) const;

    // Camera e proiezione per ciascuna delle quattro viste.
    Camera cameraForRegion(const Camera& mainCamera, int kind,
                           int width, int height) const;
    glm::mat4 projectionForRegion(const Camera& viewCamera,
                                   int kind, int width, int height) const;

    static std::array<ViewRegion, 4> makeFourRegions(int width, int height);
    static const char* regionName(int kind);

    // Da coordinate GLFW a coordinate locali del viewport sotto il cursore.
    bool findMouseRegion(GLFWwindow* window, double cursorX, double cursorY,
                         ViewRegion& region, int& localX, int& localY) const;
};
