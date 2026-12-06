#pragma once
#include "MeshData.h"
#include <glad/glad.h>

class Geometry {
public:
    explicit Geometry(const MeshData& data);
    ~Geometry();
    Geometry(const Geometry&) = delete;
    Geometry& operator=(const Geometry&) = delete;

    void draw() const;
    void drawAnchor(float pointSize = 10.0f) const;

    // L'ancora coincide con il primo vertice indicizzato dell'EBO.
    const glm::vec3& localAnchor() const { return localAnchor_; }
    bool hasAnchor() const { return hasAnchor_; }
    const glm::vec3& boundsMin() const { return boundsMin_; }
    const glm::vec3& boundsMax() const { return boundsMax_; }

private:
    GLuint vao_ = 0;
    GLuint vboPosition_ = 0;
    GLuint vboColor_ = 0;
    GLuint vboNormal_ = 0;
    GLuint vboTexCoord_ = 0;
    GLuint ebo_ = 0;
    GLsizei indexCount_ = 0;
    glm::vec3 localAnchor_{0.0f};
    bool hasAnchor_ = false;
    glm::vec3 boundsMin_{0.0f};
    glm::vec3 boundsMax_{0.0f};
};
