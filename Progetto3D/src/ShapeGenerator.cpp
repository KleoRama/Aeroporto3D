#include "ShapeGenerator.h"
#include <glm/gtc/constants.hpp>
#include <glm/geometric.hpp>
#include <algorithm>
#include <cmath>

namespace {
// Le coordinate UV sono definite localmente ad ogni primitiva.
// Le geometrie chiuse duplicano i vertici sulle cuciture dove U passa da 1 a 0.
// Cubo, piano e piramide: proiezioni piane; sfera e toro: parametrizzazioni;
// cilindro e cono: mappatura laterale e dischi con UV indipendenti.
const glm::vec4 WHITE(1.0f);
// Ogni faccia planare possiede vertici indipendenti: spigoli netti e UV coerenti.
void triangle(MeshData& m, const Vertex& a, const Vertex& b, const Vertex& c) {
    const unsigned start=static_cast<unsigned>(m.vertices.size());
    m.vertices.insert(m.vertices.end(), {a,b,c});
    m.indices.insert(m.indices.end(), {start,start+1,start+2});
}
Vertex vertex(glm::vec3 p, glm::vec3 n, glm::vec2 uv) {
    Vertex v; v.position=p; v.color=WHITE;
    v.normal=glm::normalize(n); v.texCoord=uv; return v;
}
void quad(MeshData& m, glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d,
          glm::vec3 normal) {
    triangle(m,vertex(a,normal,{0,0}),vertex(b,normal,{1,0}),vertex(c,normal,{1,1}));
    triangle(m,vertex(a,normal,{0,0}),vertex(c,normal,{1,1}),vertex(d,normal,{0,1}));
}
}
MeshData ShapeGenerator::cube() {
    MeshData m;
    const glm::vec3 p000(-1,-1,-1),p001(-1,-1,1),p010(-1,1,-1),p011(-1,1,1);
    const glm::vec3 p100(1,-1,-1),p101(1,-1,1),p110(1,1,-1),p111(1,1,1);
    quad(m,p001,p101,p111,p011,{0,0,1});
    quad(m,p100,p000,p010,p110,{0,0,-1});
    quad(m,p101,p100,p110,p111,{1,0,0});
    quad(m,p000,p001,p011,p010,{-1,0,0});
    quad(m,p011,p111,p110,p010,{0,1,0});
    quad(m,p000,p100,p101,p001,{0,-1,0});
    return m;
}
MeshData ShapeGenerator::plane() {
    MeshData m;
    quad(m,{-0.5f,0,0.5f},{0.5f,0,0.5f},{0.5f,0,-0.5f},
         {-0.5f,0,-0.5f},{0,1,0});
    return m;
}
MeshData ShapeGenerator::pyramid() {
    MeshData m;
    const glm::vec3 p0(-1,0,1),p1(1,0,1),p2(1,0,-1),p3(-1,0,-1),tip(0,1,0);
    quad(m,p0,p3,p2,p1,{0,-1,0});
    auto side=[&](glm::vec3 a,glm::vec3 b) {
        const glm::vec3 n=glm::normalize(glm::cross(b-a,tip-a));
        triangle(m,vertex(a,n,{0,0}),vertex(b,n,{1,0}),vertex(tip,n,{0.5f,1}));
    };
    side(p0,p1);side(p1,p2);side(p2,p3);side(p3,p0);
    return m;
}
MeshData ShapeGenerator::sphere(int slices,int stacks) {
    slices=std::max(slices,3); stacks=std::max(stacks,2);
    MeshData m;
    for(int j=0;j<=stacks;++j) {
        const float phi=glm::pi<float>()*float(j)/stacks;
        for(int i=0;i<=slices;++i) {
            const float theta=glm::two_pi<float>()*float(i)/slices;
            glm::vec3 p(std::sin(phi)*std::cos(theta),std::cos(phi),
                        std::sin(phi)*std::sin(theta));
            m.vertices.push_back(vertex(p,p,{float(i)/slices,1.0f-float(j)/stacks}));
        }
    }
    for(int j=0;j<stacks;++j) for(int i=0;i<slices;++i) {
        unsigned a=j*(slices+1)+i, b=a+slices+1;
        // CCW rivolto all'esterno, senza triangoli degeneri ai poli.
        if(j>0) m.indices.insert(m.indices.end(),{a,a+1,b});
        if(j<stacks-1) m.indices.insert(m.indices.end(),{a+1,b+1,b});
    }
    return m;
}
MeshData ShapeGenerator::torus(int slices,int rings) {
    slices=std::max(slices,3);rings=std::max(rings,3);
    MeshData m;
    const float R=1.0f,r=0.35f;
    for(int j=0;j<=rings;++j) {
        const float v=glm::two_pi<float>()*float(j)/rings;
        for(int i=0;i<=slices;++i) {
            const float u=glm::two_pi<float>()*float(i)/slices;
            const float radial=R+r*std::cos(v);
            glm::vec3 p(radial*std::cos(u),r*std::sin(v),radial*std::sin(u));
            glm::vec3 n(std::cos(v)*std::cos(u),std::sin(v),std::cos(v)*std::sin(u));
            m.vertices.push_back(vertex(p,n,{float(i)/slices,float(j)/rings}));
        }
    }
    for(int j=0;j<rings;++j) for(int i=0;i<slices;++i) {
        unsigned a=j*(slices+1)+i,b=a+slices+1;
        // In questa parametrizzazione: (dP/dv) x (dP/du) punta all'esterno.
        m.indices.insert(m.indices.end(),{a,b,a+1, a+1,b,b+1});
    }
    return m;
}
MeshData ShapeGenerator::cylinder(int slices) {
    slices=std::max(slices,3); MeshData m;
    // Laterale: normali radiali. Vertici della cucitura duplicati per UV.
    for(int i=0;i<=slices;++i) {
        const float u=float(i)/slices, a=glm::two_pi<float>()*u;
        const glm::vec3 n(std::cos(a),0,std::sin(a));
        m.vertices.push_back(vertex({n.x,-1,n.z},n,{u,0}));
        m.vertices.push_back(vertex({n.x,1,n.z},n,{u,1}));
    }
    for(int i=0;i<slices;++i) {
        const unsigned a=2*i,b=a+2;
        m.indices.insert(m.indices.end(),{a,a+1,b,b,a+1,b+1});
    }
    // Basi con normali separate: il bordo deve rimanere spigoloso.
    for(int i=0;i<slices;++i) {
        float a=glm::two_pi<float>()*float(i)/slices;
        float b=glm::two_pi<float>()*float(i+1)/slices;
        glm::vec3 lo(std::cos(a),-1,std::sin(a)),ln(std::cos(b),-1,std::sin(b));
        glm::vec3 hi(std::cos(a),1,std::sin(a)),hn(std::cos(b),1,std::sin(b));
        auto uv=[](glm::vec3 p){return glm::vec2(p.x*.5f+.5f,p.z*.5f+.5f);};
        triangle(m,vertex({0,-1,0},{0,-1,0},{.5f,.5f}),vertex(lo,{0,-1,0},uv(lo)),vertex(ln,{0,-1,0},uv(ln)));
        triangle(m,vertex({0,1,0},{0,1,0},{.5f,.5f}),vertex(hn,{0,1,0},uv(hn)),vertex(hi,{0,1,0},uv(hi)));
    }
    return m;
}
MeshData ShapeGenerator::cone(int slices) {
    slices=std::max(slices,3); MeshData m;
    // Cono: r=1, altezza=2, quindi normale laterale n=(cos t, r/h, sin t).
    const glm::vec3 top(0,1,0);
    for(int i=0;i<slices;++i) {
        const float u0=float(i)/slices,u1=float(i+1)/slices;
        const float a=glm::two_pi<float>()*u0,b=glm::two_pi<float>()*u1;
        const glm::vec3 p0(std::cos(a),-1,std::sin(a));
        const glm::vec3 p1(std::cos(b),-1,std::sin(b));
        const glm::vec3 n0=glm::normalize(glm::vec3(std::cos(a),.5f,std::sin(a)));
        const glm::vec3 n1=glm::normalize(glm::vec3(std::cos(b),.5f,std::sin(b)));
        const float mid=(a+b)*.5f;
        const glm::vec3 nt=glm::normalize(glm::vec3(std::cos(mid),.5f,std::sin(mid)));
        // Rivolto all'esterno: p0, top, p1.
        triangle(m,vertex(p0,n0,{u0,0}),vertex(top,nt,{(u0+u1)*.5f,1}),vertex(p1,n1,{u1,0}));
        auto uv=[](glm::vec3 p){return glm::vec2(p.x*.5f+.5f,p.z*.5f+.5f);};
        triangle(m,vertex({0,-1,0},{0,-1,0},{.5f,.5f}),
                   vertex(p0,{0,-1,0},uv(p0)),vertex(p1,{0,-1,0},uv(p1)));
    }
    return m;
}
