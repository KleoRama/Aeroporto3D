#pragma once
#include <glad/glad.h>
#include <string>

class Texture2D {
public:
    explicit Texture2D(const std::string& filename);
    ~Texture2D();
    Texture2D(const Texture2D&) = delete;
    Texture2D& operator=(const Texture2D&) = delete;
    void bind(unsigned int unit=0) const;
    const std::string& path() const { return path_; }
    GLuint id() const { return id_; } // Solo per ImGui::Image()
private:
    GLuint id_ = 0;
    std::string path_;
};
