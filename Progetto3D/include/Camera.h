#pragma once
#include <glm/glm.hpp>

class Camera {
public:
    glm::vec3 position{0, 4, 18};
    glm::vec3 target{0, 0, 0};
    glm::vec3 up{0, 1, 0};
    float fovDegrees = 55.0f;

    glm::mat4 view() const;
    glm::mat4 projection(float aspect) const;
    void orbit(float horizontal, float vertical);
    void zoom(float amount);
    void moveLocal(float forward, float right, float vertical);

    // Free Look / Prima Persona: rotazione sguardo e spostamento sul piano XZ.
    void rotateFreeLook(float deltaX, float deltaY, float sensitivity);
    void moveFreeLook(float forward, float right, float vertical);

    // Calcola lo spostamento desiderato senza applicarlo (usato dal CollisionSystem).
    glm::vec3 computeFreeLookDelta(float forward, float right, float vertical) const;

    // Aggiorna position preservando esattamente la direzione dello sguardo.
    void setPositionKeepingLook(const glm::vec3& newPosition);
};
