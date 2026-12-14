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

    // Free Look: rotazione dello sguardo e movimento sul piano XZ.
    // Non modificano le funzioni preesistenti.
    void rotateFreeLook(float deltaX, float deltaY, float sensitivity);
    void moveFreeLook(float forward, float right, float vertical);

    // Restituisce il delta sul piano XZ senza spostare la camera, cosi' lo risolve CollisionSystem
    glm::vec3 computeFreeLookDelta(float forward, float right, float vertical) const;
    // Sposta position e target dello stesso offset per mantenere lo sguardo invariato
    void setPositionKeepingLook(const glm::vec3& newPosition);
};
