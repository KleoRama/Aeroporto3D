#include "Texture2D.h"
#include <stb_image.h>
#include <stdexcept>
#include <utility>

Texture2D::Texture2D(const std::string& filename) : path_(filename) {
    int w=0,h=0,channels=0;
    // Flip verticale dei pixel stb per coordinate UV OpenGL (origine inferiore).
    stbi_set_flip_vertically_on_load(true);
    stbi_uc* pixels=stbi_load(filename.c_str(),&w,&h,&channels,4);
    if (!pixels) throw std::runtime_error("Impossibile caricare texture: " + filename);
    glGenTextures(1,&id_);
    glBindTexture(GL_TEXTURE_2D,id_);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D,0);
    stbi_image_free(pixels);
}
Texture2D::~Texture2D() { if(id_) glDeleteTextures(1,&id_); }
void Texture2D::bind(unsigned int unit) const {
    glActiveTexture(GL_TEXTURE0+unit);
    glBindTexture(GL_TEXTURE_2D,id_);
}
