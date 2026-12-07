#include "AirportBuilder.h"
#include "Scene.h"
#include "TextureLibrary.h"
#include "CollisionSystem.h"
#include "Camera.h"
#include "ObjLoader.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <limits>
#include <memory>

namespace {

// Limite prudenziale per evitare blocchi/freeze in Debug su file OBJ enormi (> 50 MB).
constexpr std::uintmax_t kMaxSafeObjBytes = 50ull * 1024ull * 1024ull;

// Caricamento sicuro di una texture: non interrompe mai l'avvio se il file manca.
std::shared_ptr<Texture2D> loadTextureSafe(TextureLibrary& textures,
                                           const std::string& relativePath) {
    try {
        if (!std::filesystem::exists(relativePath)) {
            std::cerr << "[Texture] File non trovato (fallback colore): " << relativePath << '\n';
            return nullptr;
        }
        return textures.load(relativePath);
    } catch (const std::exception& e) {
        std::cerr << "[Texture] Errore caricamento " << relativePath << ": " << e.what() << '\n';
        return nullptr;
    }
}

void setupMaterial(Instance& part,
                   const glm::vec3& diffuse,
                   const glm::vec3& specular = glm::vec3(0.35f),
                   float shininess = 32.0f,
                   std::shared_ptr<Texture2D> tex = nullptr,
                   const glm::vec2& uvTiling = glm::vec2(1.0f)) {
    part.useUniformColor = true;
    part.color = glm::vec3(1.0f);
    part.material.diffuseColor = diffuse;
    part.material.specularColor = specular;
    part.material.shininess = shininess;
    part.material.lighting = true;
    part.material.shadingMode = 2; // Phong di default
    part.material.uvTiling = uvTiling;
    if (tex) {
        part.material.diffuseTexture = std::move(tex);
        part.material.useTexture = true;
    } else {
        part.material.diffuseTexture.reset();
        part.material.useTexture = false;
    }

    part.originalProceduralMaterial = part.material;
    part.originalProceduralColor = part.color;
    part.originalProceduralUseUniformColor = part.useUniformColor;
    part.hasOriginalProceduralMaterial = true;
}

// Aggiunge una parte a un Object usando centro + dimensioni totali (per il cubo di lato 2).
Instance& addBoxPart(Scene& scene, std::size_t objectId, std::size_t cubeGeom,
                     const std::string& name,
                     const glm::vec3& center, const glm::vec3& fullSize,
                     const glm::vec3& diffuse,
                     const glm::vec3& specular = glm::vec3(0.25f),
                     float shininess = 24.0f,
                     std::shared_ptr<Texture2D> tex = nullptr,
                     const glm::vec2& uvTiling = glm::vec2(1.0f),
                     bool collidable = true,
                     const glm::vec3& rotationDeg = glm::vec3(0.0f)) {
    const std::size_t idx = scene.addPart(objectId, cubeGeom, name);
    Instance& part = scene.object(objectId).instances[idx];
    part.setTRS(center, rotationDeg, fullSize * 0.5f);
    part.collidable = collidable;
    setupMaterial(part, diffuse, specular, shininess, std::move(tex), uvTiling);
    return part;
}

// Aggiunge una parte generica (cilindro/sfera/cono/toro/piramide) con TRS diretto.
Instance& addShapePart(Scene& scene, std::size_t objectId, std::size_t geomId,
                       const std::string& name,
                       const glm::vec3& pos, const glm::vec3& rotDeg, const glm::vec3& scale,
                       const glm::vec3& diffuse,
                       const glm::vec3& specular = glm::vec3(0.45f),
                       float shininess = 32.0f,
                       std::shared_ptr<Texture2D> tex = nullptr,
                       const glm::vec2& uvTiling = glm::vec2(1.0f),
                       bool collidable = true) {
    const std::size_t idx = scene.addPart(objectId, geomId, name);
    Instance& part = scene.object(objectId).instances[idx];
    part.setTRS(pos, rotDeg, scale);
    part.collidable = collidable;
    setupMaterial(part, diffuse, specular, shininess, std::move(tex), uvTiling);
    return part;
}

// Calcola il minimo Y in coordinate mondo di tutte le parti visibili di un Object.
bool computeObjectWorldMinY(const Scene& scene, std::size_t objectId, float& outMinY) {
    if (objectId >= scene.objectCount()) return false;
    const Object& obj = scene.object(objectId);
    float minY = std::numeric_limits<float>::max();
    bool found = false;
    for (const Instance& part : obj.instances) {
        if (!part.visible) continue;
        const Geometry& geom = scene.geometry(part.geometryIndex);
        if (!geom.hasAnchor()) continue;
        const glm::mat4 M = scene.worldMatrix(objectId, part);
        const glm::vec3 bMin = geom.boundsMin();
        const glm::vec3 bMax = geom.boundsMax();
        for (int c = 0; c < 8; ++c) {
            const glm::vec3 corner(
                (c & 1) ? bMax.x : bMin.x,
                (c & 2) ? bMax.y : bMin.y,
                (c & 4) ? bMax.z : bMin.z);
            const glm::vec3 w = glm::vec3(M * glm::vec4(corner, 1.0f));
            minY = std::min(minY, w.y);
            found = true;
        }
    }
    if (found) outMinY = minY;
    return found;
}

// Aggiunge la segnaletica gialla e rossa per una piazzola di parcheggio aereo in scala reale.
void addStandMarkings(Scene& scene, std::size_t objectId, std::size_t cubeGeom,
                      const std::string& label, const glm::vec3& center, float width, float depth) {
    const glm::vec3 yellow(0.95f, 0.76f, 0.12f);
    const glm::vec3 redSafety(0.85f, 0.20f, 0.16f);
    const float y = 0.012f;

    addBoxPart(scene, objectId, cubeGeom, label + " Linea Guida",
               glm::vec3(center.x, y, center.z - 2.0f), glm::vec3(0.34f, 0.02f, depth + 6.0f),
               yellow, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);
    addBoxPart(scene, objectId, cubeGeom, label + " Barra Stop",
               glm::vec3(center.x, y, center.z + depth * 0.38f), glm::vec3(4.8f, 0.02f, 0.38f),
               yellow, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);

    addBoxPart(scene, objectId, cubeGeom, label + " Bordo Ovest",
               glm::vec3(center.x - width * 0.5f, y, center.z), glm::vec3(0.22f, 0.02f, depth),
               redSafety, glm::vec3(0.12f), 16.0f, nullptr, glm::vec2(1.0f), false);
    addBoxPart(scene, objectId, cubeGeom, label + " Bordo Est",
               glm::vec3(center.x + width * 0.5f, y, center.z), glm::vec3(0.22f, 0.02f, depth),
               redSafety, glm::vec3(0.12f), 16.0f, nullptr, glm::vec2(1.0f), false);
}

// =============================================================================
// 1. SUOLO, GRANDE PIAZZALE APRON (184m x 124m), STAND 1:1, ELIPORTO E PISTA
// =============================================================================
void buildGroundAndRunway(Scene& scene, const AirportGeometries& g,
                          std::shared_ptr<Texture2D> grassTex,
                          std::shared_ptr<Texture2D> apronTex,
                          std::shared_ptr<Texture2D> runwayTex) {
    // Prato circostante ampio (escluso dall'auto-fit F5 per mantenere lo zoom sul complesso).
    {
        const std::size_t id = scene.addObject("Prato Aeroportuale");
        Object& obj = scene.object(id);
        obj.collidable = false;
        obj.selectable = false;
        obj.excludeFromAutoFit = true;

        Instance& p = addShapePart(
            scene, id, g.plane, "Erba",
            glm::vec3(0.0f, -0.06f, -30.0f), glm::vec3(0.0f), glm::vec3(540.0f, 1.0f, 440.0f),
            grassTex ? glm::vec3(1.0f) : glm::vec3(0.30f, 0.52f, 0.24f),
            glm::vec3(0.05f), 8.0f, grassTex, glm::vec2(56.0f, 44.0f), false);
        p.selectable = false;
    }

    // Grande Piazzale Apron asfaltato (184m x 124m: X in [-92, +92], Z in [-78, +46]).
    {
        const std::size_t id = scene.addObject("Piazzale Apron");
        Object& obj = scene.object(id);
        obj.collidable = false;
        obj.selectable = false;
        obj.excludeFromAutoFit = true;

        Instance& p = addShapePart(
            scene, id, g.plane, "Asfalto Piazzale",
            glm::vec3(0.0f, 0.0f, -16.0f), glm::vec3(0.0f), glm::vec3(184.0f, 1.0f, 124.0f),
            apronTex ? glm::vec3(1.0f) : glm::vec3(0.24f, 0.25f, 0.27f),
            glm::vec3(0.14f), 18.0f, apronTex, glm::vec2(32.0f, 22.0f), false);
        p.selectable = false;

        const glm::vec3 yellow(0.95f, 0.76f, 0.12f);
        const glm::vec3 whitePaint(0.94f, 0.95f, 0.96f);

        // Taxiway principale Est-Ovest (Z = -52).
        addBoxPart(scene, id, g.cube, "Taxiway Principale Est-Ovest",
                   glm::vec3(0.0f, 0.012f, -52.0f), glm::vec3(168.0f, 0.02f, 0.42f),
                   yellow, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);

        // Raccordi taxiway verso la pista di decollo (Nord).
        addBoxPart(scene, id, g.cube, "Raccordo Pista Ovest",
                   glm::vec3(-40.0f, 0.012f, -65.0f), glm::vec3(0.42f, 0.02f, 26.0f),
                   yellow, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);
        addBoxPart(scene, id, g.cube, "Raccordo Pista Est",
                   glm::vec3(40.0f, 0.012f, -65.0f), glm::vec3(0.42f, 0.02f, 26.0f),
                   yellow, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);

        // Linea di raccordo verso il Grande Hangar (Ovest).
        addBoxPart(scene, id, g.cube, "Linea Guida Hangar",
                   glm::vec3(-50.0f, 0.012f, -19.0f), glm::vec3(22.0f, 0.02f, 0.36f),
                   yellow, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);

        // Corsia sicurezza pedonale / mezzi davanti al Terminal (Z = +16.5).
        addBoxPart(scene, id, g.cube, "Linea Sicurezza Terminal",
                   glm::vec3(0.0f, 0.012f, 16.5f), glm::vec3(84.0f, 0.02f, 0.32f),
                   whitePaint, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);

        // 3 Grandi Stand in scala reale davanti ai 3 Gate del Terminal (spaziatura 34m!).
        addStandMarkings(scene, id, g.cube, "Stand Gate A1", glm::vec3(-34.0f, 0.0f, -6.0f), 30.0f, 34.0f);
        addStandMarkings(scene, id, g.cube, "Stand Gate A2", glm::vec3(  0.0f, 0.0f, -7.0f), 30.0f, 34.0f);
        addStandMarkings(scene, id, g.cube, "Stand Gate A3", glm::vec3( 34.0f, 0.0f, -6.0f), 30.0f, 34.0f);

        // Piazzola Eliporto dedicata sul lato Est (X = +68, Z = -6) 24m x 24m con 'H' bianca.
        const glm::vec3 heliCenter(68.0f, 0.012f, -6.0f);
        addBoxPart(scene, id, g.cube, "Eliporto Bordo Nord",
                   heliCenter + glm::vec3(0.0f, 0.0f, -12.0f), glm::vec3(24.4f, 0.02f, 0.44f),
                   yellow, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);
        addBoxPart(scene, id, g.cube, "Eliporto Bordo Sud",
                   heliCenter + glm::vec3(0.0f, 0.0f, 12.0f), glm::vec3(24.4f, 0.02f, 0.44f),
                   yellow, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);
        addBoxPart(scene, id, g.cube, "Eliporto Bordo Ovest",
                   heliCenter + glm::vec3(-12.0f, 0.0f, 0.0f), glm::vec3(0.44f, 0.02f, 24.4f),
                   yellow, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);
        addBoxPart(scene, id, g.cube, "Eliporto Bordo Est",
                   heliCenter + glm::vec3(12.0f, 0.0f, 0.0f), glm::vec3(0.44f, 0.02f, 24.4f),
                   yellow, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);
        addBoxPart(scene, id, g.cube, "Eliporto H Sinistra",
                   heliCenter + glm::vec3(-2.8f, 0.002f, 0.0f), glm::vec3(0.95f, 0.02f, 10.2f),
                   whitePaint, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);
        addBoxPart(scene, id, g.cube, "Eliporto H Destra",
                   heliCenter + glm::vec3(2.8f, 0.002f, 0.0f), glm::vec3(0.95f, 0.02f, 10.2f),
                   whitePaint, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);
        addBoxPart(scene, id, g.cube, "Eliporto H Traversa",
                   heliCenter + glm::vec3(0.0f, 0.002f, 0.0f), glm::vec3(6.4f, 0.02f, 0.95f),
                   whitePaint, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);
    }

    // Grande Pista di decollo/atterraggio sullo sfondo (oltre la recinzione Nord, Z = -98).
    {
        const std::size_t id = scene.addObject("Pista Decollo");
        Object& obj = scene.object(id);
        obj.collidable = false;
        obj.selectable = false;
        obj.excludeFromAutoFit = true;

        Instance& p = addShapePart(
            scene, id, g.plane, "Pista Asfalto",
            glm::vec3(0.0f, 0.01f, -98.0f), glm::vec3(0.0f, 90.0f, 0.0f),
            glm::vec3(26.0f, 1.0f, 380.0f),
            runwayTex ? glm::vec3(1.0f) : glm::vec3(0.20f, 0.20f, 0.22f),
            glm::vec3(0.16f), 20.0f, runwayTex, glm::vec2(1.0f, 24.0f), false);
        p.selectable = false;

        // Raccordi asfaltati tra piazzale e pista.
        addBoxPart(scene, id, g.cube, "Asfalto Raccordo Ovest",
                   glm::vec3(-40.0f, 0.005f, -82.0f), glm::vec3(16.0f, 0.02f, 16.0f),
                   glm::vec3(0.22f, 0.23f, 0.25f), glm::vec3(0.12f), 16.0f, nullptr, glm::vec2(1.0f), false);
        addBoxPart(scene, id, g.cube, "Asfalto Raccordo Est",
                   glm::vec3(40.0f, 0.005f, -82.0f), glm::vec3(16.0f, 0.02f, 16.0f),
                   glm::vec3(0.22f, 0.23f, 0.25f), glm::vec3(0.12f), 16.0f, nullptr, glm::vec2(1.0f), false);

        // Luci bordo pista.
        for (int x = -150; x <= 150; x += 25) {
            addShapePart(scene, id, g.sphere, "Luce Pista Sud",
                         glm::vec3(static_cast<float>(x), 0.42f, -84.5f), glm::vec3(0.0f), glm::vec3(0.32f),
                         glm::vec3(1.0f, 0.94f, 0.68f), glm::vec3(1.0f), 96.0f, nullptr, glm::vec2(1.0f), false);
            addShapePart(scene, id, g.sphere, "Luce Pista Nord",
                         glm::vec3(static_cast<float>(x), 0.42f, -111.5f), glm::vec3(0.0f), glm::vec3(0.32f),
                         glm::vec3(1.0f, 0.94f, 0.68f), glm::vec3(1.0f), 96.0f, nullptr, glm::vec2(1.0f), false);
        }
    }
}

// =============================================================================
// 2. GRANDE TERMINAL PASSEGGERI (64m x 18m x 8.0m, 3 GATE PERCORRIBILI)
// =============================================================================
void buildTerminal(Scene& scene, const AirportGeometries& g,
                   std::shared_ptr<Texture2D> floorTex,
                   std::shared_ptr<Texture2D> wallTex,
                   std::shared_ptr<Texture2D> brickTex,
                   std::shared_ptr<Texture2D> hazardTex,
                   std::shared_ptr<Texture2D> departuresTex) {
    const std::size_t id = scene.addObject("Terminal Passeggeri");
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = true; // Ogni parete/pilastro genera il proprio AABB; interno e 3 gate percorribili!

    const glm::vec3 white(1.0f);
    const glm::vec3 darkSteel(0.22f, 0.27f, 0.34f);
    const glm::vec3 glassBlue(0.45f, 0.72f, 0.88f);
    const glm::vec3 signBlue(0.08f, 0.36f, 0.72f);

    // Ingombro Terminal: X in [-32, +32] (64m), Z in [24, 42] (18m), altezza 8.0m.
    addBoxPart(scene, id, g.cube, "Pavimento Terminal",
               glm::vec3(0.0f, 0.025f, 33.0f), glm::vec3(64.0f, 0.05f, 18.0f),
               floorTex ? white : glm::vec3(0.80f, 0.82f, 0.85f),
               glm::vec3(0.35f), 48.0f, floorTex, glm::vec2(16.0f, 5.0f), false);

    // Parete Sud (Z = +42).
    addBoxPart(scene, id, g.cube, "Parete Sud",
               glm::vec3(0.0f, 4.0f, 42.0f), glm::vec3(64.5f, 8.0f, 0.55f),
               wallTex ? white : glm::vec3(0.86f, 0.87f, 0.89f),
               glm::vec3(0.20f), 20.0f, wallTex, glm::vec2(12.0f, 2.5f), true);

    // Parete Ovest (X = -32, mattoni).
    addBoxPart(scene, id, g.cube, "Parete Ovest",
               glm::vec3(-32.0f, 4.0f, 33.0f), glm::vec3(0.55f, 8.0f, 18.0f),
               brickTex ? white : glm::vec3(0.68f, 0.45f, 0.36f),
               glm::vec3(0.12f), 12.0f, brickTex, glm::vec2(4.5f, 2.5f), true);

    // Parete Est (X = +32).
    addBoxPart(scene, id, g.cube, "Parete Est",
               glm::vec3(32.0f, 4.0f, 33.0f), glm::vec3(0.55f, 8.0f, 18.0f),
               wallTex ? white : glm::vec3(0.86f, 0.87f, 0.89f),
               glm::vec3(0.20f), 20.0f, wallTex, glm::vec2(4.5f, 2.5f), true);

    // Parete Nord lato Piazzale (Z = +24) con 3 ampi Gate aperti (6.4m ciascuno):
    //   Gate A1: X in [-25.2, -18.8] (centro -22.0)
    //   Gate A2: X in [ -3.2,  +3.2] (centro   0.0)
    //   Gate A3: X in [+18.8, +25.2] (centro +22.0)
    struct WallSeg { const char* name; float xMin; float xMax; };
    const WallSeg northSegments[] = {
        { "Parete Nord Estrema Ovest",  -32.0f, -25.2f },
        { "Parete Nord Tra A1 e A2",    -18.8f,  -3.2f },
        { "Parete Nord Tra A2 e A3",      3.2f,  18.8f },
        { "Parete Nord Estrema Est",     25.2f,  32.0f }
    };
    for (const WallSeg& seg : northSegments) {
        const float w = seg.xMax - seg.xMin;
        const float cx = 0.5f * (seg.xMin + seg.xMax);
        addBoxPart(scene, id, g.cube, seg.name,
                   glm::vec3(cx, 4.0f, 24.0f), glm::vec3(w, 8.0f, 0.55f),
                   wallTex ? white : glm::vec3(0.86f, 0.87f, 0.89f),
                   glm::vec3(0.22f), 24.0f, wallTex, glm::vec2(w * 0.28f, 2.5f), true);
        addBoxPart(scene, id, g.cube, std::string("Vetrata ") + seg.name,
                   glm::vec3(cx, 4.0f, 23.68f), glm::vec3(w - 1.2f, 4.4f, 0.08f),
                   glassBlue, glm::vec3(0.95f), 128.0f, nullptr, glm::vec2(1.0f), false);
    }

    // Architravi, insegne, stipiti e soglie di sicurezza per i 3 Gate.
    const float gateCenters[3] = { -22.0f, 0.0f, 22.0f };
    const char* gateNames[3] = { "Gate A1", "Gate A2", "Gate A3" };
    for (int i = 0; i < 3; ++i) {
        const float gx = gateCenters[i];
        const std::string gn = gateNames[i];

        addBoxPart(scene, id, g.cube, "Architrave " + gn,
                   glm::vec3(gx, 6.2f, 24.0f), glm::vec3(6.6f, 3.6f, 0.68f),
                   darkSteel, glm::vec3(0.55f), 64.0f, nullptr, glm::vec2(1.0f), false);
        addBoxPart(scene, id, g.cube, "Insegna " + gn,
                   glm::vec3(gx, 5.15f, 24.38f), glm::vec3(4.0f, 0.78f, 0.10f),
                   signBlue, glm::vec3(0.75f), 80.0f, nullptr, glm::vec2(1.0f), false);
        addBoxPart(scene, id, g.cube, "Insegna Esterna " + gn,
                   glm::vec3(gx, 5.15f, 23.62f), glm::vec3(4.0f, 0.78f, 0.10f),
                   signBlue, glm::vec3(0.75f), 80.0f, nullptr, glm::vec2(1.0f), false);

        addBoxPart(scene, id, g.cube, "Stipite Sx " + gn,
                   glm::vec3(gx - 3.2f, 2.2f, 24.0f), glm::vec3(0.28f, 4.4f, 0.72f),
                   darkSteel, glm::vec3(0.65f), 72.0f, nullptr, glm::vec2(1.0f), true);
        addBoxPart(scene, id, g.cube, "Stipite Dx " + gn,
                   glm::vec3(gx + 3.2f, 2.2f, 24.0f), glm::vec3(0.28f, 4.4f, 0.72f),
                   darkSteel, glm::vec3(0.65f), 72.0f, nullptr, glm::vec2(1.0f), true);

        addBoxPart(scene, id, g.cube, "Soglia " + gn,
                   glm::vec3(gx, 0.035f, 24.0f), glm::vec3(6.1f, 0.03f, 0.70f),
                   hazardTex ? white : glm::vec3(0.95f, 0.76f, 0.12f),
                   glm::vec3(0.15f), 16.0f, hazardTex, glm::vec2(6.0f, 0.6f), false);
    }

    // 8 Colonne cilindriche portanti interne collidibili.
    const glm::vec2 colPositions[8] = {
        { -22.0f, 31.0f }, { -11.0f, 31.0f }, { 11.0f, 31.0f }, { 22.0f, 31.0f },
        { -16.5f, 37.5f }, {  -5.5f, 37.5f }, {  5.5f, 37.5f }, { 16.5f, 37.5f }
    };
    for (int c = 0; c < 8; ++c) {
        addShapePart(scene, id, g.cylinder, "Colonna Terminal " + std::to_string(c + 1),
                     glm::vec3(colPositions[c].x, 4.0f, colPositions[c].y),
                     glm::vec3(0.0f), glm::vec3(0.50f, 4.0f, 0.50f),
                     glm::vec3(0.76f, 0.79f, 0.84f), glm::vec3(0.70f), 64.0f,
                     nullptr, glm::vec2(1.0f), true);
    }

    // Due grandi Tabelloni Partenze (departures_board.png) sulla parete interna Nord.
    const float boardX[2] = { -11.0f, 11.0f };
    for (int b = 0; b < 2; ++b) {
        addBoxPart(scene, id, g.cube, "Cornice Tabellone Voli " + std::to_string(b + 1),
                   glm::vec3(boardX[b], 3.45f, 24.34f), glm::vec3(5.6f, 2.7f, 0.12f),
                   darkSteel, glm::vec3(0.50f), 48.0f, nullptr, glm::vec2(1.0f), false);
        addBoxPart(scene, id, g.cube, "Display Partenze " + std::to_string(b + 1),
                   glm::vec3(boardX[b], 3.45f, 24.42f), glm::vec3(5.3f, 2.45f, 0.04f),
                   departuresTex ? white : glm::vec3(0.10f, 0.20f, 0.40f),
                   glm::vec3(0.35f), 64.0f, departuresTex, glm::vec2(1.0f), false);
    }

    // Tetto moderno con ampia pensilina esterna sul lato piazzale (Y = 8.25).
    addBoxPart(scene, id, g.cube, "Tetto e Pensilina Terminal",
               glm::vec3(0.0f, 8.25f, 31.8f), glm::vec3(66.5f, 0.55f, 22.0f),
               glm::vec3(0.30f, 0.35f, 0.42f), glm::vec3(0.35f), 32.0f,
               nullptr, glm::vec2(1.0f), false);

    // Fascia azzurra aeronautica sul bordo anteriore della pensilina.
    addBoxPart(scene, id, g.cube, "Insegna Blu Terminal",
               glm::vec3(0.0f, 8.42f, 20.82f), glm::vec3(66.5f, 0.85f, 0.24f),
               signBlue, glm::vec3(0.65f), 80.0f, nullptr, glm::vec2(1.0f), false);

    // Travi decorative sul soffitto della hall.
    for (int x = -28; x <= 28; x += 8) {
        addBoxPart(scene, id, g.cube, "Trave Soffitto Terminal",
                   glm::vec3(static_cast<float>(x), 7.72f, 33.0f), glm::vec3(0.36f, 0.52f, 17.6f),
                   darkSteel, glm::vec3(0.55f), 64.0f, nullptr, glm::vec2(1.0f), false);
    }

    scene.centerObjectPivot(id);
}

// =============================================================================
// 3. OGGETTO COMPOSTO: BANCO CHECK-IN (TRASFORMAZIONE COMUNE + MATERIALI DIVERSI)
// =============================================================================
void buildCheckInDesk(Scene& scene, const AirportGeometries& g,
                      std::shared_ptr<Texture2D> hazardTex,
                      const std::string& name,
                      const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    addBoxPart(scene, id, g.cube, "Corpo Banco",
               glm::vec3(0.0f, 0.55f, 0.0f), glm::vec3(3.6f, 1.1f, 1.1f),
               glm::vec3(0.14f, 0.24f, 0.38f), glm::vec3(0.20f), 18.0f);
    addBoxPart(scene, id, g.cube, "Piano Superiore",
               glm::vec3(0.0f, 1.14f, 0.05f), glm::vec3(3.75f, 0.08f, 1.25f),
               glm::vec3(0.92f, 0.93f, 0.95f), glm::vec3(0.75f), 96.0f);
    addBoxPart(scene, id, g.cube, "Nastro Bagagli",
               glm::vec3(2.35f, 0.18f, 0.0f), glm::vec3(1.1f, 0.36f, 1.0f),
               hazardTex ? glm::vec3(1.0f) : glm::vec3(0.9f, 0.7f, 0.1f),
               glm::vec3(0.15f), 16.0f, hazardTex, glm::vec2(2.0f, 1.0f));
    addShapePart(scene, id, g.cylinder, "Supporto Monitor",
                 glm::vec3(-0.6f, 1.32f, -0.15f), glm::vec3(0.0f), glm::vec3(0.05f, 0.16f, 0.05f),
                 glm::vec3(0.20f, 0.22f, 0.25f), glm::vec3(0.80f), 96.0f);
    addBoxPart(scene, id, g.cube, "Monitor Check-in",
               glm::vec3(-0.6f, 1.56f, -0.15f), glm::vec3(0.68f, 0.42f, 0.06f),
               glm::vec3(0.12f, 0.55f, 0.78f), glm::vec3(0.90f), 128.0f);
    addBoxPart(scene, id, g.cube, "Divisorio Vetro",
               glm::vec3(0.95f, 1.48f, 0.38f), glm::vec3(1.3f, 0.62f, 0.04f),
               glm::vec3(0.65f, 0.85f, 0.96f), glm::vec3(0.95f), 140.0f);

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);
}

// =============================================================================
// 4. OGGETTO COMPOSTO: PANCHINA ATTESA TERMINAL
// =============================================================================
void buildWaitingBench(Scene& scene, const AirportGeometries& g,
                       const std::string& name, const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    const glm::vec3 steel(0.62f, 0.66f, 0.70f);
    const glm::vec3 seatBlue(0.14f, 0.32f, 0.58f);

    addBoxPart(scene, id, g.cube, "Telaio Acciaio",
               glm::vec3(0.0f, 0.36f, 0.0f), glm::vec3(3.2f, 0.08f, 0.12f),
               steel, glm::vec3(0.85f), 96.0f);
    addBoxPart(scene, id, g.cube, "Gamba Sinistra",
               glm::vec3(-1.32f, 0.20f, 0.0f), glm::vec3(0.08f, 0.40f, 0.58f),
               steel, glm::vec3(0.85f), 96.0f);
    addBoxPart(scene, id, g.cube, "Gamba Destra",
               glm::vec3(1.32f, 0.20f, 0.0f), glm::vec3(0.08f, 0.40f, 0.58f),
               steel, glm::vec3(0.85f), 96.0f);

    for (int i = 0; i < 4; ++i) {
        const float ox = -1.17f + i * 0.78f;
        addBoxPart(scene, id, g.cube, "Seduta " + std::to_string(i + 1),
                   glm::vec3(ox, 0.46f, 0.04f), glm::vec3(0.68f, 0.10f, 0.54f),
                   seatBlue, glm::vec3(0.32f), 28.0f);
        addBoxPart(scene, id, g.cube, "Schienale " + std::to_string(i + 1),
                   glm::vec3(ox, 0.78f, -0.22f), glm::vec3(0.68f, 0.56f, 0.09f),
                   seatBlue, glm::vec3(0.32f), 28.0f);
    }

    obj.setTRS(worldPos, glm::vec3(0.0f, rotY, 0.0f));
    scene.centerObjectPivot(id);
}

// =============================================================================
// 5. GRANDE HANGAR AERONAUTICO APERTO (OVEST: X in [-88, -56], Z in [-32, -2])
// =============================================================================
void buildHangar(Scene& scene, const AirportGeometries& g,
                 std::shared_ptr<Texture2D> hangarFloorTex,
                 std::shared_ptr<Texture2D> corrugatedTex,
                 std::shared_ptr<Texture2D> hazardTex) {
    const std::size_t id = scene.addObject("Hangar Aeronautico");
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = true; // Pareti e portoni collidibili, interno e varco di 20m percorribili!

    const glm::vec3 white(1.0f);
    const glm::vec3 steelBeam(0.24f, 0.29f, 0.36f);
    const glm::vec3 doorBlue(0.20f, 0.34f, 0.52f);

    // Pavimento industriale in cemento (32m x 30m, tiling 9 x 9, non collidibile).
    addBoxPart(scene, id, g.cube, "Pavimento Cemento Hangar",
               glm::vec3(-72.0f, 0.025f, -17.0f), glm::vec3(32.0f, 0.05f, 30.0f),
               hangarFloorTex ? white : glm::vec3(0.58f, 0.60f, 0.62f),
               glm::vec3(0.28f), 32.0f, hangarFloorTex, glm::vec2(9.0f, 9.0f), false);

    // Parete Ovest (fondo hangar, X = -88).
    addBoxPart(scene, id, g.cube, "Parete Fondo Hangar",
               glm::vec3(-88.0f, 6.25f, -17.0f), glm::vec3(0.55f, 12.5f, 30.5f),
               corrugatedTex ? white : glm::vec3(0.58f, 0.64f, 0.70f),
               glm::vec3(0.45f), 42.0f, corrugatedTex, glm::vec2(8.0f, 3.0f), true);

    // Parete Nord (Z = -32).
    addBoxPart(scene, id, g.cube, "Parete Nord Hangar",
               glm::vec3(-72.0f, 6.25f, -32.0f), glm::vec3(32.5f, 12.5f, 0.55f),
               corrugatedTex ? white : glm::vec3(0.58f, 0.64f, 0.70f),
               glm::vec3(0.45f), 42.0f, corrugatedTex, glm::vec2(8.0f, 3.0f), true);

    // Parete Sud (Z = -2).
    addBoxPart(scene, id, g.cube, "Parete Sud Hangar",
               glm::vec3(-72.0f, 6.25f, -2.0f), glm::vec3(32.5f, 12.5f, 0.55f),
               corrugatedTex ? white : glm::vec3(0.58f, 0.64f, 0.70f),
               glm::vec3(0.45f), 42.0f, corrugatedTex, glm::vec2(8.0f, 3.0f), true);

    // Grandi portelloni scorrevoli a Est (X = -56), varco centrale aperto di 20m (Z in [-27, -7]).
    addBoxPart(scene, id, g.cube, "Portellone Nord Hangar",
               glm::vec3(-56.0f, 5.1f, -29.5f), glm::vec3(0.50f, 10.2f, 5.0f),
               doorBlue, glm::vec3(0.55f), 56.0f, corrugatedTex, glm::vec2(1.8f, 2.5f), true);
    addBoxPart(scene, id, g.cube, "Portellone Sud Hangar",
               glm::vec3(-56.0f, 5.1f, -4.5f), glm::vec3(0.50f, 10.2f, 5.0f),
               doorBlue, glm::vec3(0.55f), 56.0f, corrugatedTex, glm::vec2(1.8f, 2.5f), true);

    // Fasce di sicurezza giallo/nere ai bordi dei portelloni.
    addBoxPart(scene, id, g.cube, "Bordo Sicurezza Portellone Nord",
               glm::vec3(-55.70f, 0.50f, -29.5f), glm::vec3(0.08f, 1.0f, 4.95f),
               hazardTex ? white : glm::vec3(0.95f, 0.75f, 0.1f),
               glm::vec3(0.15f), 16.0f, hazardTex, glm::vec2(5.0f, 1.0f), false);
    addBoxPart(scene, id, g.cube, "Bordo Sicurezza Portellone Sud",
               glm::vec3(-55.70f, 0.50f, -4.5f), glm::vec3(0.08f, 1.0f, 4.95f),
               hazardTex ? white : glm::vec3(0.95f, 0.75f, 0.1f),
               glm::vec3(0.15f), 16.0f, hazardTex, glm::vec2(5.0f, 1.0f), false);

    // Architrave + copertura + 5 capriate metalliche.
    addBoxPart(scene, id, g.cube, "Architrave Hangar",
               glm::vec3(-56.0f, 11.35f, -17.0f), glm::vec3(0.80f, 2.3f, 30.8f),
               steelBeam, glm::vec3(0.60f), 64.0f, nullptr, glm::vec2(1.0f), false);
    addBoxPart(scene, id, g.cube, "Copertura Hangar",
               glm::vec3(-72.0f, 12.75f, -17.0f), glm::vec3(33.4f, 0.45f, 31.4f),
               glm::vec3(0.32f, 0.37f, 0.44f), glm::vec3(0.45f), 40.0f,
               nullptr, glm::vec2(1.0f), false);

    for (int k = 0; k < 5; ++k) {
        const float bx = -84.0f + k * 6.0f;
        addBoxPart(scene, id, g.cube, "Capriata " + std::to_string(k + 1),
                   glm::vec3(bx, 11.95f, -17.0f), glm::vec3(0.42f, 0.75f, 29.5f),
                   steelBeam, glm::vec3(0.65f), 72.0f, nullptr, glm::vec2(1.0f), false);
    }

    scene.centerObjectPivot(id);
}

// =============================================================================
// 6. VETRINA SPECULARE NELL'HANGAR (CONFRONTO FLAT/GOURAUD/PHONG & BLINN-PHONG)
// =============================================================================
void buildSpecularShowcase(Scene& scene, const AirportGeometries& g,
                           std::shared_ptr<Texture2D> hazardTex,
                           const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject("Vetrina Turbina Speculare");
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    addBoxPart(scene, id, g.cube, "Basamento Sicurezza",
               glm::vec3(0.0f, 0.22f, 0.0f), glm::vec3(2.4f, 0.44f, 2.4f),
               hazardTex ? glm::vec3(1.0f) : glm::vec3(0.9f, 0.72f, 0.1f),
               glm::vec3(0.15f), 14.0f, hazardTex, glm::vec2(3.0f, 0.6f));
    addShapePart(scene, id, g.cylinder, "Colonna Supporto",
                 glm::vec3(0.0f, 0.85f, 0.0f), glm::vec3(0.0f), glm::vec3(0.48f, 0.45f, 0.48f),
                 glm::vec3(0.24f, 0.27f, 0.32f), glm::vec3(0.55f), 32.0f);

    addShapePart(scene, id, g.sphere, "Cupola Turbina (Confronto Shading)",
                 glm::vec3(0.0f, 2.05f, 0.0f), glm::vec3(0.0f), glm::vec3(0.95f),
                 glm::vec3(0.16f, 0.46f, 0.78f), glm::vec3(1.0f, 1.0f, 1.0f), 32.0f);

    addShapePart(scene, id, g.torus, "Anello Turbina Acciaio",
                 glm::vec3(0.0f, 2.05f, 0.0f), glm::vec3(68.0f, 20.0f, 0.0f),
                 glm::vec3(1.18f, 0.85f, 1.18f),
                 glm::vec3(0.76f, 0.80f, 0.85f), glm::vec3(1.0f, 1.0f, 1.0f), 64.0f);

    addShapePart(scene, id, g.torus, "Anello Rame Sensore",
                 glm::vec3(0.0f, 1.32f, 0.0f), glm::vec3(0.0f), glm::vec3(0.72f, 0.45f, 0.72f),
                 glm::vec3(0.84f, 0.56f, 0.20f), glm::vec3(1.0f, 0.88f, 0.62f), 48.0f);

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);
}

// =============================================================================
// 7. BANCO MANUTENZIONE HANGAR (OGGETTO COMPOSTO)
// =============================================================================
void buildMaintenanceBench(Scene& scene, const AirportGeometries& g,
                           const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject("Banco Manutenzione");
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    const glm::vec3 steel(0.30f, 0.34f, 0.38f);
    addBoxPart(scene, id, g.cube, "Piano Legno",
               glm::vec3(0.0f, 0.96f, 0.0f), glm::vec3(3.6f, 0.12f, 1.15f),
               glm::vec3(0.62f, 0.42f, 0.22f), glm::vec3(0.20f), 16.0f);
    const float lx[2] = {-1.65f, 1.65f};
    const float lz[2] = {-0.46f, 0.46f};
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 2; ++j)
            addBoxPart(scene, id, g.cube, "Gamba Banco",
                       glm::vec3(lx[i], 0.45f, lz[j]), glm::vec3(0.10f, 0.90f, 0.10f),
                       steel, glm::vec3(0.65f), 64.0f);

    addBoxPart(scene, id, g.cube, "Cassettiera Attrezzi",
               glm::vec3(-0.75f, 0.48f, 0.0f), glm::vec3(1.1f, 0.84f, 0.86f),
               glm::vec3(0.78f, 0.14f, 0.14f), glm::vec3(0.85f), 64.0f);

    addShapePart(scene, id, g.cylinder, "Fusto Lubrificante",
                 glm::vec3(2.45f, 0.56f, 0.0f), glm::vec3(0.0f), glm::vec3(0.38f, 0.56f, 0.38f),
                 glm::vec3(0.92f, 0.72f, 0.10f), glm::vec3(0.75f), 48.0f);

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);
}

// =============================================================================
// 8. TORRE DI CONTROLLO ATC (GRANDE OGGETTO COMPOSTO ~28m, MATERIALI DIVERSI)
// =============================================================================
void buildControlTower(Scene& scene, const AirportGeometries& g,
                       std::shared_ptr<Texture2D> wallTex,
                       std::shared_ptr<Texture2D> brickTex,
                       const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject("Torre di Controllo ATC");
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    const glm::vec3 white(1.0f);
    addBoxPart(scene, id, g.cube, "Basamento Torre",
               glm::vec3(0.0f, 2.2f, 0.0f), glm::vec3(9.0f, 4.4f, 9.0f),
               brickTex ? white : glm::vec3(0.65f, 0.44f, 0.35f),
               glm::vec3(0.15f), 14.0f, brickTex, glm::vec2(3.2f, 1.6f));
    addBoxPart(scene, id, g.cube, "Fusto Torre",
               glm::vec3(0.0f, 12.2f, 0.0f), glm::vec3(4.6f, 15.6f, 4.6f),
               wallTex ? white : glm::vec3(0.86f, 0.87f, 0.89f),
               glm::vec3(0.25f), 24.0f, wallTex, glm::vec2(1.8f, 5.2f));
    addShapePart(scene, id, g.cylinder, "Ballatoio Acciaio",
                 glm::vec3(0.0f, 20.1f, 0.0f), glm::vec3(0.0f), glm::vec3(4.5f, 0.45f, 4.5f),
                 glm::vec3(0.28f, 0.33f, 0.40f), glm::vec3(0.75f), 72.0f);
    addShapePart(scene, id, g.cylinder, "Cabina Vetrata ATC",
                 glm::vec3(0.0f, 22.2f, 0.0f), glm::vec3(0.0f), glm::vec3(4.0f, 1.85f, 4.0f),
                 glm::vec3(0.18f, 0.46f, 0.68f), glm::vec3(1.0f), 128.0f);
    addShapePart(scene, id, g.cylinder, "Tetto Cabina ATC",
                 glm::vec3(0.0f, 24.3f, 0.0f), glm::vec3(0.0f), glm::vec3(4.8f, 0.34f, 4.8f),
                 glm::vec3(0.88f, 0.90f, 0.92f), glm::vec3(0.40f), 32.0f);
    addShapePart(scene, id, g.sphere, "Cupola Radar",
                 glm::vec3(-1.3f, 25.8f, 0.0f), glm::vec3(0.0f), glm::vec3(1.45f),
                 glm::vec3(0.95f, 0.96f, 0.98f), glm::vec3(0.90f), 48.0f);
    addShapePart(scene, id, g.cylinder, "Palo Antenna",
                 glm::vec3(1.55f, 26.4f, 0.65f), glm::vec3(0.0f), glm::vec3(0.11f, 2.0f, 0.11f),
                 glm::vec3(0.75f, 0.78f, 0.82f), glm::vec3(0.85f), 96.0f);
    addShapePart(scene, id, g.sphere, "Faro Segnalazione Rosso",
                 glm::vec3(1.55f, 28.6f, 0.65f), glm::vec3(0.0f), glm::vec3(0.32f),
                 glm::vec3(0.95f, 0.14f, 0.12f), glm::vec3(0.90f), 64.0f);

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);
}

// =============================================================================
// 9. TORRI FARO, MANICA A VENTO, BANDIERA, CARRELLI BAGAGLI, RECINZIONI, CONI
// =============================================================================
void buildFloodlightTower(Scene& scene, const AirportGeometries& g,
                          const std::string& name, const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    addBoxPart(scene, id, g.cube, "Plinto Cemento",
               glm::vec3(0.0f, 0.40f, 0.0f), glm::vec3(1.1f, 0.80f, 1.1f),
               glm::vec3(0.55f, 0.57f, 0.60f), glm::vec3(0.15f), 14.0f);
    addShapePart(scene, id, g.cylinder, "Palo Metallico",
                 glm::vec3(0.0f, 6.4f, 0.0f), glm::vec3(0.0f), glm::vec3(0.18f, 6.0f, 0.18f),
                 glm::vec3(0.70f, 0.74f, 0.78f), glm::vec3(0.85f), 96.0f);
    addBoxPart(scene, id, g.cube, "Traversa Proiettori",
               glm::vec3(0.0f, 12.3f, 0.40f), glm::vec3(2.8f, 0.22f, 0.95f),
               glm::vec3(0.24f, 0.28f, 0.34f), glm::vec3(0.70f), 64.0f);
    addBoxPart(scene, id, g.cube, "Proiettore Sinistro",
               glm::vec3(-0.92f, 12.2f, 0.85f), glm::vec3(0.72f, 0.46f, 0.22f),
               glm::vec3(0.95f, 0.98f, 1.0f), glm::vec3(1.0f), 128.0f);
    addBoxPart(scene, id, g.cube, "Proiettore Destro",
               glm::vec3(0.92f, 12.2f, 0.85f), glm::vec3(0.72f, 0.46f, 0.22f),
               glm::vec3(0.95f, 0.98f, 1.0f), glm::vec3(1.0f), 128.0f);

    obj.setTRS(worldPos, glm::vec3(0.0f, rotY, 0.0f));
    scene.centerObjectPivot(id);
}

void buildWindsock(Scene& scene, const AirportGeometries& g, const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject("Manica a Vento");
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    addShapePart(scene, id, g.cylinder, "Base",
                 glm::vec3(0.0f, 0.22f, 0.0f), glm::vec3(0.0f), glm::vec3(0.50f, 0.22f, 0.50f),
                 glm::vec3(0.55f, 0.57f, 0.60f), glm::vec3(0.15f), 16.0f);
    addShapePart(scene, id, g.cylinder, "Asta",
                 glm::vec3(0.0f, 3.6f, 0.0f), glm::vec3(0.0f), glm::vec3(0.08f, 3.4f, 0.08f),
                 glm::vec3(0.88f, 0.90f, 0.92f), glm::vec3(0.75f), 80.0f);
    addShapePart(scene, id, g.cone, "Manica Arancione",
                 glm::vec3(1.45f, 6.8f, 0.0f), glm::vec3(0.0f, 0.0f, -82.0f),
                 glm::vec3(0.48f, 1.55f, 0.48f),
                 glm::vec3(0.98f, 0.42f, 0.06f), glm::vec3(0.25f), 20.0f);

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);
}

void buildFlagpole(Scene& scene, const AirportGeometries& g,
                   std::shared_ptr<Texture2D> flagTex, const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject("Bandiera Aeroporto");
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    addBoxPart(scene, id, g.cube, "Basamento",
               glm::vec3(0.0f, 0.28f, 0.0f), glm::vec3(1.0f, 0.56f, 1.0f),
               glm::vec3(0.72f, 0.74f, 0.76f), glm::vec3(0.20f), 16.0f);
    addShapePart(scene, id, g.cylinder, "Pennone",
                 glm::vec3(0.0f, 4.6f, 0.0f), glm::vec3(0.0f), glm::vec3(0.07f, 4.3f, 0.07f),
                 glm::vec3(0.84f, 0.87f, 0.90f), glm::vec3(0.90f), 110.0f);
    addBoxPart(scene, id, g.cube, "Drappo Bandiera",
               glm::vec3(1.15f, 8.1f, 0.0f), glm::vec3(2.25f, 1.38f, 0.05f),
               flagTex ? glm::vec3(1.0f) : glm::vec3(0.15f, 0.65f, 0.30f),
               glm::vec3(0.15f), 16.0f, flagTex, glm::vec2(1.0f));

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);
}

void buildBaggageCart(Scene& scene, const AirportGeometries& g,
                      const std::string& name, const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    addBoxPart(scene, id, g.cube, "Pianale Carrello",
               glm::vec3(0.0f, 0.42f, 0.0f), glm::vec3(2.8f, 0.14f, 1.45f),
               glm::vec3(0.92f, 0.72f, 0.12f), glm::vec3(0.45f), 32.0f);
    const float wx[2] = {-1.0f, 1.0f};
    const float wz[2] = {-0.62f, 0.62f};
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 2; ++j)
            addShapePart(scene, id, g.cylinder, "Ruota",
                         glm::vec3(wx[i], 0.22f, wz[j]), glm::vec3(90.0f, 0.0f, 0.0f),
                         glm::vec3(0.22f, 0.10f, 0.22f),
                         glm::vec3(0.10f, 0.10f, 0.12f), glm::vec3(0.12f), 12.0f);

    addBoxPart(scene, id, g.cube, "Valigia Rossa",
               glm::vec3(-0.75f, 0.74f, 0.0f), glm::vec3(0.85f, 0.50f, 0.62f),
               glm::vec3(0.82f, 0.16f, 0.18f), glm::vec3(0.65f), 56.0f);
    addBoxPart(scene, id, g.cube, "Valigia Blu",
               glm::vec3(0.25f, 0.78f, -0.15f), glm::vec3(0.75f, 0.58f, 0.56f),
               glm::vec3(0.14f, 0.34f, 0.72f), glm::vec3(0.70f), 64.0f);
    addBoxPart(scene, id, g.cube, "Valigia Verde",
               glm::vec3(0.95f, 0.68f, 0.18f), glm::vec3(0.55f, 0.38f, 0.48f),
               glm::vec3(0.16f, 0.58f, 0.34f), glm::vec3(0.35f), 24.0f);

    obj.setTRS(worldPos, glm::vec3(0.0f, rotY, 0.0f));
    scene.centerObjectPivot(id);
}

void buildPerimeterFences(Scene& scene, const AirportGeometries& g) {
    const std::size_t id = scene.addObject("Recinzione Perimetrale");
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = true;
    obj.excludeFromAutoFit = true;

    const glm::vec3 railCol(0.55f, 0.60f, 0.66f);
    const glm::vec3 postCol(0.32f, 0.36f, 0.42f);

    // Perimetro percorribile: X in [-92, +92] (184m), Z in [-78, +46] (124m).
    addBoxPart(scene, id, g.cube, "Barriera Nord Superiore",
               glm::vec3(0.0f, 1.35f, -78.0f), glm::vec3(184.2f, 0.14f, 0.16f),
               railCol, glm::vec3(0.60f), 48.0f, nullptr, glm::vec2(1.0f), true);
    addBoxPart(scene, id, g.cube, "Barriera Nord Inferiore",
               glm::vec3(0.0f, 0.65f, -78.0f), glm::vec3(184.2f, 0.14f, 0.16f),
               railCol, glm::vec3(0.60f), 48.0f, nullptr, glm::vec2(1.0f), false);

    addBoxPart(scene, id, g.cube, "Barriera Sud",
               glm::vec3(0.0f, 1.15f, 46.0f), glm::vec3(184.2f, 1.8f, 0.22f),
               postCol, glm::vec3(0.25f), 20.0f, nullptr, glm::vec2(1.0f), true);

    addBoxPart(scene, id, g.cube, "Barriera Ovest",
               glm::vec3(-92.0f, 1.15f, -16.0f), glm::vec3(0.22f, 1.8f, 124.2f),
               postCol, glm::vec3(0.25f), 20.0f, nullptr, glm::vec2(1.0f), true);
    addBoxPart(scene, id, g.cube, "Barriera Est",
               glm::vec3(92.0f, 1.15f, -16.0f), glm::vec3(0.22f, 1.8f, 124.2f),
               postCol, glm::vec3(0.25f), 20.0f, nullptr, glm::vec2(1.0f), true);

    for (int x = -92; x <= 92; x += 8) {
        addBoxPart(scene, id, g.cube, "Paletto Nord",
                   glm::vec3(static_cast<float>(x), 0.85f, -78.0f),
                   glm::vec3(0.16f, 1.7f, 0.16f),
                   postCol, glm::vec3(0.65f), 64.0f, nullptr, glm::vec2(1.0f), false);
    }
}

void buildSafetyCones(Scene& scene, const AirportGeometries& g) {
    const glm::vec3 positions[] = {
        { -54.0f, 0.0f, -26.0f },
        { -54.0f, 0.0f,  -8.0f },
        { -49.0f, 0.0f,  11.5f },
        { -17.0f, 0.0f,  12.0f },
        {  17.0f, 0.0f,  12.0f },
        {  49.0f, 0.0f,  11.5f },
        {  58.0f, 0.0f, -15.5f },
        {  58.0f, 0.0f,   3.5f }
    };
    const std::size_t id = scene.addObject("Coni di Sicurezza");
    Object& obj = scene.object(id);
    obj.collidable = false;
    for (int i = 0; i < 8; ++i) {
        addShapePart(scene, id, g.cone, "Cono " + std::to_string(i + 1),
                     positions[i] + glm::vec3(0.0f, 0.42f, 0.0f),
                     glm::vec3(0.0f), glm::vec3(0.26f, 0.42f, 0.26f),
                     glm::vec3(0.98f, 0.36f, 0.05f), glm::vec3(0.40f), 32.0f,
                     nullptr, glm::vec2(1.0f), false);
    }
}

// =============================================================================
// 10. SEGNAPOSTO PROCEDURALI (FALLBACK SE UN FILE OBJ MANCA O E' TROPPO PESANTE)
// =============================================================================
void buildPlaceholderAirplane(Scene& scene, const AirportGeometries& g,
                              const std::string& name,
                              const glm::vec3& worldPos, float rotY,
                              const glm::vec3& liveryColor = glm::vec3(0.08f, 0.36f, 0.76f)) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    const glm::vec3 fuselageWhite(0.94f, 0.96f, 0.98f);
    const glm::vec3 metalGrey(0.68f, 0.72f, 0.78f);
    const glm::vec3 darkGlass(0.10f, 0.20f, 0.32f);

    addShapePart(scene, id, g.cylinder, "Fusoliera",
                 glm::vec3(0.0f, 3.6f, 0.0f), glm::vec3(90.0f, 0.0f, 0.0f),
                 glm::vec3(1.8f, 11.0f, 1.8f),
                 fuselageWhite, glm::vec3(0.95f), 80.0f);
    addShapePart(scene, id, g.cone, "Muso",
                 glm::vec3(0.0f, 3.6f, -13.5f), glm::vec3(-90.0f, 0.0f, 0.0f),
                 glm::vec3(1.8f, 2.8f, 1.8f),
                 fuselageWhite, glm::vec3(0.95f), 96.0f);
    addShapePart(scene, id, g.sphere, "Vetrata Cockpit",
                 glm::vec3(0.0f, 4.4f, -10.8f), glm::vec3(0.0f),
                 glm::vec3(1.4f, 0.8f, 1.8f),
                 darkGlass, glm::vec3(1.0f), 128.0f);
    addBoxPart(scene, id, g.cube, "Ali Principali",
               glm::vec3(0.0f, 3.2f, -0.5f), glm::vec3(27.0f, 0.45f, 4.2f),
               metalGrey, glm::vec3(0.85f), 72.0f);
    addBoxPart(scene, id, g.cube, "Deriva Verticale",
               glm::vec3(0.0f, 7.2f, 9.5f), glm::vec3(0.45f, 5.2f, 3.4f),
               liveryColor, glm::vec3(0.75f), 64.0f);
    addBoxPart(scene, id, g.cube, "Stabilizzatore Orizzontale",
               glm::vec3(0.0f, 4.5f, 10.0f), glm::vec3(9.5f, 0.30f, 2.2f),
               liveryColor, glm::vec3(0.75f), 64.0f);
    addShapePart(scene, id, g.cylinder, "Motore Sinistro",
                 glm::vec3(-5.8f, 2.15f, -1.0f), glm::vec3(90.0f, 0.0f, 0.0f),
                 glm::vec3(0.92f, 2.1f, 0.92f),
                 liveryColor, glm::vec3(0.90f), 96.0f);
    addShapePart(scene, id, g.cylinder, "Motore Destro",
                 glm::vec3(5.8f, 2.15f, -1.0f), glm::vec3(90.0f, 0.0f, 0.0f),
                 glm::vec3(0.92f, 2.1f, 0.92f),
                 liveryColor, glm::vec3(0.90f), 96.0f);
    addShapePart(scene, id, g.cylinder, "Carrello Anteriore",
                 glm::vec3(0.0f, 1.0f, -8.5f), glm::vec3(0.0f), glm::vec3(0.18f, 1.0f, 0.18f),
                 glm::vec3(0.20f), glm::vec3(0.50f), 32.0f);
    addShapePart(scene, id, g.cylinder, "Carrello Sinistro",
                 glm::vec3(-3.2f, 1.0f, 0.5f), glm::vec3(0.0f), glm::vec3(0.22f, 1.0f, 0.22f),
                 glm::vec3(0.20f), glm::vec3(0.50f), 32.0f);
    addShapePart(scene, id, g.cylinder, "Carrello Destro",
                 glm::vec3(3.2f, 1.0f, 0.5f), glm::vec3(0.0f), glm::vec3(0.22f, 1.0f, 0.22f),
                 glm::vec3(0.20f), glm::vec3(0.50f), 32.0f);

    obj.setTRS(worldPos, glm::vec3(0.0f, rotY, 0.0f));
    scene.centerObjectPivot(id);
}

void buildPlaceholderHelicopter(Scene& scene, const AirportGeometries& g,
                                const std::string& name,
                                const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    const glm::vec3 rescueRed(0.84f, 0.16f, 0.16f);
    const glm::vec3 darkGlass(0.12f, 0.25f, 0.38f);
    const glm::vec3 metal(0.25f, 0.28f, 0.32f);

    // Elicottero in scala reale (~12m lunghezza, ~4m altezza).
    addShapePart(scene, id, g.sphere, "Cabina Elicottero",
                 glm::vec3(0.0f, 1.95f, 0.0f), glm::vec3(0.0f), glm::vec3(1.55f, 1.25f, 2.65f),
                 rescueRed, glm::vec3(0.95f), 72.0f);
    addShapePart(scene, id, g.sphere, "Cupola Vetro",
                 glm::vec3(0.0f, 2.20f, -1.35f), glm::vec3(0.0f), glm::vec3(1.22f, 0.90f, 1.40f),
                 darkGlass, glm::vec3(1.0f), 128.0f);
    addShapePart(scene, id, g.cylinder, "Trave di Coda",
                 glm::vec3(0.0f, 2.10f, 3.85f), glm::vec3(90.0f, 0.0f, 0.0f),
                 glm::vec3(0.30f, 2.45f, 0.30f),
                 rescueRed, glm::vec3(0.80f), 64.0f);
    addShapePart(scene, id, g.cylinder, "Albero Rotore",
                 glm::vec3(0.0f, 3.55f, 0.0f), glm::vec3(0.0f), glm::vec3(0.14f, 0.50f, 0.14f),
                 metal, glm::vec3(0.80f), 96.0f);
    addBoxPart(scene, id, g.cube, "Pale Rotore 1",
               glm::vec3(0.0f, 4.02f, 0.0f), glm::vec3(10.5f, 0.08f, 0.38f),
               metal, glm::vec3(0.75f), 64.0f);
    addBoxPart(scene, id, g.cube, "Pale Rotore 2",
               glm::vec3(0.0f, 4.02f, 0.0f), glm::vec3(0.38f, 0.08f, 10.5f),
               metal, glm::vec3(0.75f), 64.0f);
    addBoxPart(scene, id, g.cube, "Pattino Sinistro",
               glm::vec3(-1.28f, 0.18f, 0.0f), glm::vec3(0.18f, 0.18f, 4.4f),
               metal, glm::vec3(0.70f), 48.0f);
    addBoxPart(scene, id, g.cube, "Pattino Destro",
               glm::vec3(1.28f, 0.18f, 0.0f), glm::vec3(0.18f, 0.18f, 4.4f),
               metal, glm::vec3(0.70f), 48.0f);

    obj.setTRS(worldPos, glm::vec3(0.0f, rotY, 0.0f));
    scene.centerObjectPivot(id);
}

std::string findFirstExisting(const std::initializer_list<const char*>& candidates) {
    for (const char* path : candidates) {
        if (std::filesystem::exists(path)) return std::string(path);
    }
    return {};
}

} // namespace

void AirportBuilder::placeObjectOnGround(Scene& scene,
                                         std::size_t objectId,
                                         const glm::vec3& groundPosition,
                                         const glm::vec3& rotationDeg,
                                         float uniformScale) {
    if (objectId >= scene.objectCount()) return;
    Object& obj = scene.object(objectId);
    obj.setTRS(glm::vec3(groundPosition.x, groundPosition.y, groundPosition.z),
               rotationDeg, glm::vec3(uniformScale));

    float minY = 0.0f;
    if (computeObjectWorldMinY(scene, objectId, minY)) {
        obj.position.y += (groundPosition.y - minY);
        obj.updateModelMatrix();
    }
}

std::size_t AirportBuilder::loadObjSlotOnGround(Scene& scene,
                                                TextureLibrary& textures,
                                                const std::string& path,
                                                const glm::vec3& groundPosition,
                                                const glm::vec3& rotationDeg,
                                                float targetMaxSpan,
                                                const std::string& displayName) {
    constexpr std::size_t kInvalid = static_cast<std::size_t>(-1);
    if (path.empty() || !std::filesystem::exists(path)) return kInvalid;

    try {
        const std::uintmax_t fileBytes = std::filesystem::file_size(path);
        if (fileBytes > kMaxSafeObjBytes) {
            std::cerr << "[OBJ] File troppo pesante (" << (fileBytes / (1024 * 1024))
                      << " MB > 50 MB): " << path
                      << " - ottimizzare/decimare in Blender prima di caricarlo (uso fallback).\n";
            return kInvalid;
        }

        const std::size_t before = scene.objectCount();
        ObjLoader::loadInto(scene, textures, path, true);
        if (scene.objectCount() > before) {
            Object& obj = scene.object(before);
            if (!displayName.empty()) obj.name = displayName;
            obj.collidable = true;
            obj.colliderPerPart = false;
            // ObjLoader normalizza il lato piu' lungo a 2.0: scala = targetMaxSpan / 2.0.
            const float uniformScale = std::max(0.05f, targetMaxSpan * 0.5f);
            placeObjectOnGround(scene, before, groundPosition, rotationDeg, uniformScale);
            return before;
        }
    } catch (const std::exception& e) {
        std::cerr << "[OBJ] Impossibile caricare " << path << ": " << e.what() << '\n';
    }
    return kInvalid;
}

void AirportBuilder::build(Scene& scene,
                           TextureLibrary& textures,
                           CollisionSystem& collisions,
                           const AirportGeometries& g) {
    auto grassTex      = loadTextureSafe(textures, "textures/grass_field.png");
    auto apronTex      = loadTextureSafe(textures, "textures/asphalt_apron.png");
    auto runwayTex     = loadTextureSafe(textures, "textures/runway_asphalt.png");
    auto termFloorTex  = loadTextureSafe(textures, "textures/terminal_floor.png");
    auto termWallTex   = loadTextureSafe(textures, "textures/terminal_wall.png");
    auto hangarFlrTex  = loadTextureSafe(textures, "textures/hangar_floor.png");
    auto corrugatedTex = loadTextureSafe(textures, "textures/hangar_corrugated.png");
    auto hazardTex     = loadTextureSafe(textures, "textures/hazard_stripes.png");
    auto departuresTex = loadTextureSafe(textures, "textures/departures_board.png");
    auto brickTex      = loadTextureSafe(textures, "textures/muromattoni.jpg");
    auto flagTex       = loadTextureSafe(textures, "textures/bandiera_italiana.jpg");

    // 1. Terreno, grande piazzale apron (184x124m), stand in scala reale, eliporto e pista.
    buildGroundAndRunway(scene, g, grassTex, apronTex, runwayTex);

    // 2. Grande Terminal Passeggeri (64m x 18m x 8m, 3 Gate) e arredi interni collidibili.
    buildTerminal(scene, g, termFloorTex, termWallTex, brickTex, hazardTex, departuresTex);
    buildCheckInDesk(scene, g, hazardTex, "Banco Check-in 1", glm::vec3(-25.0f, 0.0f, 38.2f));
    buildCheckInDesk(scene, g, hazardTex, "Banco Check-in 2", glm::vec3(-18.5f, 0.0f, 38.2f));
    buildCheckInDesk(scene, g, hazardTex, "Banco Check-in 3", glm::vec3(-12.0f, 0.0f, 38.2f));
    buildCheckInDesk(scene, g, hazardTex, "Banco Check-in 4", glm::vec3( -5.5f, 0.0f, 38.2f));

    // Zone attesa passeggeri sul lato Est del Terminal.
    buildWaitingBench(scene, g, "Panchina Attesa 1", glm::vec3(11.0f, 0.0f, 34.5f), 180.0f);
    buildWaitingBench(scene, g, "Panchina Attesa 2", glm::vec3(17.5f, 0.0f, 34.5f), 180.0f);
    buildWaitingBench(scene, g, "Panchina Attesa 3", glm::vec3(24.0f, 0.0f, 34.5f), 180.0f);
    buildWaitingBench(scene, g, "Panchina Attesa 4", glm::vec3(11.0f, 0.0f, 30.2f), 180.0f);
    buildWaitingBench(scene, g, "Panchina Attesa 5", glm::vec3(17.5f, 0.0f, 30.2f), 180.0f);
    buildWaitingBench(scene, g, "Panchina Attesa 6", glm::vec3(24.0f, 0.0f, 30.2f), 180.0f);

    // 3. Grande Hangar Aeronautico (Ovest), Vetrina Speculare e Banco Manutenzione.
    buildHangar(scene, g, hangarFlrTex, corrugatedTex, hazardTex);
    buildSpecularShowcase(scene, g, hazardTex, glm::vec3(-61.5f, 0.0f, -7.0f));
    buildMaintenanceBench(scene, g, glm::vec3(-82.0f, 0.0f, -5.5f));

    // 4. Torre di Controllo ATC (Est-Nord-Est, alta ~29m).
    buildControlTower(scene, g, termWallTex, brickTex, glm::vec3(68.0f, 0.0f, -48.0f));

    // 5. Oggetti composti sul piazzale (4 Torri faro, Manica a vento, Bandiera, 2 Carrelli, Coni).
    buildFloodlightTower(scene, g, "Torre Faro Hangar Sud",   glm::vec3(-52.0f, 0.0f,   8.0f),   45.0f);
    buildFloodlightTower(scene, g, "Torre Faro Hangar Nord",  glm::vec3(-52.0f, 0.0f, -38.0f),  135.0f);
    buildFloodlightTower(scene, g, "Torre Faro Terminal Est", glm::vec3( 52.0f, 0.0f,  10.0f), -135.0f);
    buildFloodlightTower(scene, g, "Torre Faro Torre ATC",    glm::vec3( 52.0f, 0.0f, -42.0f),  -45.0f);
    buildWindsock(scene, g, glm::vec3(80.0f, 0.0f, -66.0f));
    buildFlagpole(scene, g, flagTex, glm::vec3(39.0f, 0.0f, 20.5f));
    buildBaggageCart(scene, g, "Carrello Bagagli Gate A1", glm::vec3(-18.0f, 0.0f, 14.0f),  18.0f);
    buildBaggageCart(scene, g, "Carrello Bagagli Gate A3", glm::vec3( 18.0f, 0.0f, 13.5f), -22.0f);
    buildSafetyCones(scene, g);

    // 6. Recinzioni fisiche perimetrali + limiti mondo del CollisionSystem.
    buildPerimeterFences(scene, g);
    collisions.setWorldBounds(-91.2f, 91.2f, -77.2f, 45.2f);

    // 7. Flotta Aerei in scala reale 1:1 (~34m di lunghezza, ~27.7m apertura alare, ~8.5m coda)
    //    rispetto alla telecamera umana (eyeHeight = 1.75m).
    //    Nel file aereo.obj il muso punta verso -X (coda verso +X):
    //      rotY = +90° -> muso verso Sud (+Z, parcheggiato nose-in davanti al Gate)
    //      rotY =   0° -> muso verso Ovest (-X, lungo la taxiway verso il raccordo pista)
    //      rotY = 180° -> muso verso Est (+X, rivolto verso l'uscita dell'Hangar)
    struct PlaneStand {
        const char* name;
        glm::vec3 pos;
        float rotY;
        float span;
        glm::vec3 fallbackColor;
    };
    const PlaneStand stands[4] = {
        { "Aereo Gate A1 (OBJ)",     glm::vec3(-34.0f, 0.0f,  -6.0f),  86.0f, 34.0f, glm::vec3(0.08f, 0.36f, 0.76f) },
        { "Aereo Gate A2 (OBJ)",     glm::vec3(  0.0f, 0.0f,  -7.0f),  90.0f, 35.0f, glm::vec3(0.78f, 0.14f, 0.18f) },
        { "Aereo Gate A3 (OBJ)",     glm::vec3( 34.0f, 0.0f,  -6.0f),  94.0f, 34.0f, glm::vec3(0.10f, 0.52f, 0.32f) },
        { "Aereo Raccordo B1 (OBJ)", glm::vec3(-10.0f, 0.0f, -52.0f),   0.0f, 34.0f, glm::vec3(0.88f, 0.56f, 0.10f) }
    };

    const std::string mainAirplanePath = findFirstExisting({
        "models/aereo/aereo.obj",
        "models/aereo_linea/aereo.obj",
        "models/aereo.obj"
    });

    constexpr std::size_t kInvalid = static_cast<std::size_t>(-1);
    std::size_t basePlaneId = kInvalid;
    if (!mainAirplanePath.empty()) {
        basePlaneId = loadObjSlotOnGround(
            scene, textures, mainAirplanePath,
            stands[0].pos, glm::vec3(0.0f, stands[0].rotY, 0.0f),
            stands[0].span, stands[0].name);
    }

    if (basePlaneId != kInvalid) {
        // Riutilizzo della stessa geometria GPU per gli altri 3 aerei sul piazzale.
        for (int i = 1; i < 4; ++i) {
            const std::size_t copyId = scene.duplicateObject(basePlaneId);
            Object& copyObj = scene.object(copyId);
            copyObj.name = stands[i].name;
            copyObj.collidable = true;
            copyObj.colliderPerPart = false;
            placeObjectOnGround(scene, copyId, stands[i].pos,
                                glm::vec3(0.0f, stands[i].rotY, 0.0f),
                                stands[i].span * 0.5f);
        }
    } else {
        for (int i = 0; i < 4; ++i) {
            buildPlaceholderAirplane(scene, g, stands[i].name,
                                     stands[i].pos, stands[i].rotY,
                                     stands[i].fallbackColor);
        }
    }

    // Slot 5: Aereo in manutenzione dentro il Grande Hangar (22m, scala realistica per jet regionale).
    const std::string smallPlanePath = findFirstExisting({
        "models/aereo_turismo/aereo_turismo.obj",
        "models/aereo_turismo.obj"
    });
    if (smallPlanePath.empty() ||
        loadObjSlotOnGround(scene, textures, smallPlanePath,
                            glm::vec3(-73.5f, 0.05f, -19.0f),
                            glm::vec3(0.0f, 180.0f, 0.0f),
                            20.0f, "Aereo Hangar (OBJ)") == kInvalid) {
        if (basePlaneId != kInvalid) {
            const std::size_t hangarPlaneId = scene.duplicateObject(basePlaneId);
            Object& hp = scene.object(hangarPlaneId);
            hp.name = "Aereo Manutenzione Hangar (OBJ)";
            hp.collidable = true;
            hp.colliderPerPart = false;
            placeObjectOnGround(scene, hangarPlaneId,
                                glm::vec3(-73.5f, 0.05f, -19.0f),
                                glm::vec3(0.0f, 180.0f, 0.0f),
                                11.0f); // 22.0m lunghezza totale
        } else {
            buildPlaceholderHelicopter(scene, g, "Elicottero Hangar (Segnaposto)",
                                       glm::vec3(-73.5f, 0.05f, -19.0f), 180.0f);
        }
    }

    // Slot 6: Elicottero EC135 sulla piazzola Eliporto dedicata (Est, ~19.5m).
    // Nel file chopper.obj il muso punta verso -Z e la coda verso +Z.
    const std::string heliPath = findFirstExisting({
        "models/elicottero/chopper.obj",
        "models/elicottero/elicottero.obj",
        "models/elicottero.obj"
    });
    if (heliPath.empty() ||
        loadObjSlotOnGround(scene, textures, heliPath,
                            glm::vec3(68.0f, 0.0f, -6.0f),
                            glm::vec3(0.0f, 55.0f, 0.0f),
                            19.5f, "Elicottero EC135 (OBJ)") == kInvalid) {
        buildPlaceholderHelicopter(scene, g, "Elicottero Eliporto (Segnaposto OBJ)",
                                   glm::vec3(68.0f, 0.0f, -6.0f), 55.0f);
    }

    // Costruzione iniziale di tutti gli AABB di collisione.
    collisions.rebuildFromScene(scene);
}

void AirportBuilder::applyViewpointPreset(Camera& camera, int presetIndex, float eyeHeight) {
    camera.fovDegrees = 55.0f;
    switch (presetIndex) {
        case 1: // Piazzale / Flotta Aerei 1:1 / Pista
            camera.position = glm::vec3(0.0f, eyeHeight, 18.5f);
            camera.target   = glm::vec3(0.0f, eyeHeight + 1.4f, -10.0f);
            break;
        case 2: // Ingresso Hangar / Vetrina Shading & Blinn-Phong
            camera.position = glm::vec3(-53.0f, eyeHeight, -7.0f);
            camera.target   = glm::vec3(-61.5f, eyeHeight + 0.15f, -7.0f);
            break;
        case 3: // Vista Torre di Controllo ATC & Eliporto
            camera.position = glm::vec3(48.0f, eyeHeight, 10.0f);
            camera.target   = glm::vec3(68.0f, 4.5f, -14.0f);
            break;
        case 0: // Ingresso Grande Terminal (stato iniziale della visita)
        default:
            camera.position = glm::vec3(0.0f, eyeHeight, 37.5f);
            camera.target   = glm::vec3(0.0f, eyeHeight + 0.4f, 10.0f);
            break;
    }
}
