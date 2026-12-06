#version 330 core
layout (location = 0) in vec3 aPosition;
out vec3 vDirection;
uniform mat4 uViewRotation;
uniform mat4 uProjection;
void main()
{
    vDirection = aPosition;
    vec4 clip = uProjection * uViewRotation * vec4(aPosition, 1.0);
    gl_Position = clip.xyww; // Profondita' massima: lo skybox resta dietro le mesh.
}
