#include "AirportBuilder.h"
#include "Scene.h"
#include "TextureLibrary.h"
#include "CollisionSystem.h"
#include "Camera.h"
#include "ObjLoader.h"

#include <algorithm>
#include <cmath>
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
            glm::vec3(0.0f, -0.06f, -30.0f), glm::vec3(0.0f), glm::vec3(760.0f, 1.0f, 660.0f),
            grassTex ? glm::vec3(1.0f) : glm::vec3(0.30f, 0.52f, 0.24f),
            glm::vec3(0.05f), 8.0f, grassTex, glm::vec2(76.0f, 66.0f), false);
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

        // Raccordi taxiway verso il lato Sud del circuito pista (da Z=-52 fino a Z=-90).
        addBoxPart(scene, id, g.cube, "Raccordo Pista Ovest",
                   glm::vec3(-40.0f, 0.015f, -71.0f), glm::vec3(0.42f, 0.02f, 38.0f),
                   yellow, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);
        addBoxPart(scene, id, g.cube, "Raccordo Pista Est",
                   glm::vec3(40.0f, 0.015f, -71.0f), glm::vec3(0.42f, 0.02f, 38.0f),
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

    // Circuito Pista a rettangolo smussato (anello simmetrico a larghezza uniforme 24m):
    //   - Lato Sud (Z = -90, largo 24m, Z in [-102, -78]): corsia di rullaggio adiacente al piazzale
    //   - Lato Nord (Z = -130, largo 24m, Z in [-142, -118]): pista principale di decollo/atterraggio
    //   - Curve semicircolari lisce (12 segmenti da 15° ciascuna, raggio medio R=20m, larghezza 24m)
    //     a Ovest (X=-148) ed Est (X=+148) che raccordano tangenzialmente i due lati senza spigoli!
    {
        const std::size_t id = scene.addObject("Pista Decollo");
        Object& obj = scene.object(id);
        obj.collidable = false;
        obj.selectable = false;
        obj.excludeFromAutoFit = true;

        const glm::vec3 runwayWhite(0.94f, 0.95f, 0.96f);
        const glm::vec3 taxiYellow(0.95f, 0.76f, 0.12f);
        constexpr float kStraightHalfLen = 148.0f; // Rettilinei da X = -148 a +148 (296m)
        constexpr float kTrackWidth      = 24.0f;  // Larghezza IDENTICA su entrambi i lati e nelle curve!
        constexpr float kSouthZ          = -90.0f; // Z in [-102, -78] (a filo col piazzale Z=-78)
        constexpr float kNorthZ          = -130.0f;// Z in [-142, -118]
        constexpr float kLoopCenterZ     = 0.5f * (kSouthZ + kNorthZ); // -110.0
        constexpr float kCurveRadius     = 0.5f * (kSouthZ - kNorthZ); //  20.0

        // 1. Pista principale Nord (Z = -130, larga 24m, lunga 296m).
        Instance& p = addShapePart(
            scene, id, g.plane, "Pista Asfalto Nord",
            glm::vec3(0.0f, 0.010f, kNorthZ), glm::vec3(0.0f, 90.0f, 0.0f),
            glm::vec3(kTrackWidth, 1.0f, kStraightHalfLen * 2.0f),
            runwayTex ? glm::vec3(1.0f) : glm::vec3(0.20f, 0.20f, 0.22f),
            glm::vec3(0.16f), 20.0f, runwayTex, glm::vec2(1.0f, 18.0f), false);
        p.selectable = false;

        // 2. Corsia di rullaggio Sud (Z = -90, STESSA larghezza 24m, lunga 296m).
        Instance& tw = addShapePart(
            scene, id, g.plane, "Corsia Rullaggio Sud",
            glm::vec3(0.0f, 0.005f, kSouthZ), glm::vec3(0.0f),
            glm::vec3(kStraightHalfLen * 2.0f, 1.0f, kTrackWidth),
            apronTex ? glm::vec3(1.0f) : glm::vec3(0.24f, 0.25f, 0.27f),
            glm::vec3(0.14f), 18.0f, apronTex, glm::vec2(48.0f, 4.0f), false);
        tw.selectable = false;

        // Linea gialla centrale lungo tutta la corsia Sud (Z = -90).
        addBoxPart(scene, id, g.cube, "Linea Guida Corsia Sud",
                   glm::vec3(0.0f, 0.016f, kSouthZ), glm::vec3(kStraightHalfLen * 2.0f, 0.02f, 0.42f),
                   taxiYellow, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);

        // 3. Curve semicircolari lisce (Est X=+148, Ovest X=-148) larghe esattamente 24m!
        constexpr int kArcSteps = 12;
        constexpr float kStepDeg = 180.0f / kArcSteps;
        for (int sideIdx = 0; sideIdx < 2; ++sideIdx) {
            const float sign = (sideIdx == 0) ? 1.0f : -1.0f; // +1 = Est, -1 = Ovest
            const float cx = sign * kStraightHalfLen;
            for (int k = 0; k < kArcSteps; ++k) {
                // Angolo da Sud (+90°) a Nord (-90°) passando per l'esterno (0° a Est, 180° a Ovest)
                const float midDeg = (sideIdx == 0)
                    ? (90.0f - (k + 0.5f) * kStepDeg)
                    : (90.0f + (k + 0.5f) * kStepDeg);
                const float rad = glm::radians(midDeg);
                const float px = cx + std::cos(rad) * kCurveRadius;
                const float pz = kLoopCenterZ + std::sin(rad) * kCurveRadius;
                // Lunghezza tangenziale generosa per sovrapposizione pulita senza fessure sul bordo esterno
                const float segTangent = 2.0f * (kCurveRadius + kTrackWidth * 0.5f) *
                                         std::tan(glm::radians(kStepDeg * 0.5f)) + 0.8f;
                const float yawDeg = -midDeg; // Asse X radiale (larghezza 24m), asse Z tangenziale
                const float yLayer = 0.004f + (k % 2) * 0.0008f;

                Instance& arcSeg = addShapePart(
                    scene, id, g.plane, "Curva Pista",
                    glm::vec3(px, yLayer, pz), glm::vec3(0.0f, yawDeg, 0.0f),
                    glm::vec3(kTrackWidth, 1.0f, segTangent),
                    apronTex ? glm::vec3(1.0f) : glm::vec3(0.24f, 0.25f, 0.27f),
                    glm::vec3(0.14f), 18.0f, apronTex, glm::vec2(4.0f, 1.4f), false);
                arcSeg.selectable = false;

                // Linea gialla centrale lungo l'arco curvo
                const float yellowLen = 2.0f * kCurveRadius * std::tan(glm::radians(kStepDeg * 0.5f)) + 0.45f;
                addBoxPart(scene, id, g.cube, "Linea Guida Curva",
                           glm::vec3(px, 0.017f, pz), glm::vec3(0.42f, 0.02f, yellowLen),
                           taxiYellow, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false,
                           glm::vec3(0.0f, yawDeg, 0.0f));
            }
        }

        // 4. Segnaletica pista Nord (Z = -130): soglie "tasti di pianoforte" e zone touchdown.
        const float threshX[2] = { -136.0f, 136.0f };
        for (int end = 0; end < 2; ++end) {
            for (int k = -3; k <= 3; ++k) {
                if (k == 0) continue;
                addBoxPart(scene, id, g.cube, "Soglia Pista",
                           glm::vec3(threshX[end], 0.022f, kNorthZ + k * 2.9f),
                           glm::vec3(14.0f, 0.02f, 1.35f),
                           runwayWhite, glm::vec3(0.12f), 16.0f, nullptr, glm::vec2(1.0f), false);
            }
        }
        const float aimX[2] = { -88.0f, 88.0f };
        for (int a = 0; a < 2; ++a) {
            addBoxPart(scene, id, g.cube, "Zona Touchdown Sud",
                       glm::vec3(aimX[a], 0.022f, kNorthZ + 5.2f), glm::vec3(18.0f, 0.02f, 2.6f),
                       runwayWhite, glm::vec3(0.12f), 16.0f, nullptr, glm::vec2(1.0f), false);
            addBoxPart(scene, id, g.cube, "Zona Touchdown Nord",
                       glm::vec3(aimX[a], 0.022f, kNorthZ - 5.2f), glm::vec3(18.0f, 0.02f, 2.6f),
                       runwayWhite, glm::vec3(0.12f), 16.0f, nullptr, glm::vec2(1.0f), false);
        }

        // Luci bordo pista lungo i due lati della pista Nord (Z = -117.6 e Z = -142.4).
        for (int x = -140; x <= 140; x += 28) {
            addShapePart(scene, id, g.sphere, "Luce Pista Sud",
                         glm::vec3(static_cast<float>(x), 0.40f, kNorthZ + 12.4f), glm::vec3(0.0f), glm::vec3(0.30f),
                         glm::vec3(1.0f, 0.94f, 0.68f), glm::vec3(1.0f), 96.0f, nullptr, glm::vec2(1.0f), false);
            addShapePart(scene, id, g.sphere, "Luce Pista Nord",
                         glm::vec3(static_cast<float>(x), 0.40f, kNorthZ - 12.4f), glm::vec3(0.0f), glm::vec3(0.30f),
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

    // Travi decorative + plafoniere luminose sul soffitto della hall.
    for (int x = -28; x <= 28; x += 8) {
        addBoxPart(scene, id, g.cube, "Trave Soffitto Terminal",
                   glm::vec3(static_cast<float>(x), 7.72f, 33.0f), glm::vec3(0.36f, 0.52f, 17.6f),
                   darkSteel, glm::vec3(0.55f), 64.0f, nullptr, glm::vec2(1.0f), false);
        for (float lz : { 28.5f, 37.5f }) {
            Instance& lamp = addBoxPart(scene, id, g.cube, "Plafoniera Terminal",
                                        glm::vec3(static_cast<float>(x), 7.42f, lz),
                                        glm::vec3(0.45f, 0.10f, 3.6f),
                                        glm::vec3(1.0f, 0.98f, 0.92f), glm::vec3(0.0f), 1.0f,
                                        nullptr, glm::vec2(1.0f), false);
            lamp.material.lighting = false;
        }
    }

    // Corsia tappeto blu di guida centrale dall'ingresso verso il Gate A2.
    addBoxPart(scene, id, g.cube, "Corsia Guida Terminal",
               glm::vec3(0.0f, 0.055f, 32.5f), glm::vec3(3.4f, 0.015f, 15.0f),
               glm::vec3(0.12f, 0.28f, 0.54f), glm::vec3(0.12f), 14.0f,
               nullptr, glm::vec2(1.0f), false);

    scene.centerObjectPivot(id);
}

// =============================================================================
// 2b. ARREDI INTERNI TERMINAL (BANCHI GATE, VARCHI SICUREZZA, CAFFE', INFO, PIANTE, VALIGIE)
// =============================================================================
void buildGateDesk(Scene& scene, const AirportGeometries& g,
                   const std::string& name, const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    const glm::vec3 navy(0.09f, 0.26f, 0.52f);
    const glm::vec3 steel(0.68f, 0.72f, 0.76f);
    const glm::vec3 beltRed(0.82f, 0.14f, 0.16f);

    // Podio banco imbarco con monitor operatore e divisorio in vetro.
    addBoxPart(scene, id, g.cube, "Corpo Podio Gate",
               glm::vec3(0.0f, 0.56f, 0.0f), glm::vec3(1.8f, 1.12f, 0.85f),
               navy, glm::vec3(0.28f), 28.0f);
    addBoxPart(scene, id, g.cube, "Piano Podio Gate",
               glm::vec3(0.0f, 1.15f, 0.0f), glm::vec3(1.92f, 0.08f, 0.96f),
               glm::vec3(0.92f, 0.94f, 0.96f), glm::vec3(0.75f), 88.0f);
    addBoxPart(scene, id, g.cube, "Monitor Imbarco",
               glm::vec3(-0.35f, 1.48f, -0.08f), glm::vec3(0.56f, 0.38f, 0.06f),
               glm::vec3(0.10f, 0.52f, 0.78f), glm::vec3(0.90f), 128.0f);
    addBoxPart(scene, id, g.cube, "Schermo Vetro Gate",
               glm::vec3(0.35f, 1.45f, 0.22f), glm::vec3(0.78f, 0.52f, 0.04f),
               glm::vec3(0.62f, 0.84f, 0.96f), glm::vec3(0.95f), 140.0f);

    // Due colonnine tendinastro con nastro rosso di delimitazione fila.
    for (float sx : { -1.45f, 1.45f }) {
        addShapePart(scene, id, g.cylinder, "Base Colonnina",
                     glm::vec3(sx, 0.04f, 0.95f), glm::vec3(0.0f), glm::vec3(0.20f, 0.04f, 0.20f),
                     steel, glm::vec3(0.85f), 96.0f);
        addShapePart(scene, id, g.cylinder, "Asta Colonnina",
                     glm::vec3(sx, 0.52f, 0.95f), glm::vec3(0.0f), glm::vec3(0.035f, 0.48f, 0.035f),
                     steel, glm::vec3(0.90f), 110.0f);
    }
    addBoxPart(scene, id, g.cube, "Nastro Tendinastro",
               glm::vec3(0.0f, 0.88f, 0.95f), glm::vec3(2.85f, 0.06f, 0.03f),
               beltRed, glm::vec3(0.20f), 18.0f);

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);
}

void buildSecurityGate(Scene& scene, const AirportGeometries& g,
                       std::shared_ptr<Texture2D> hazardTex,
                       const std::string& name, const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = true; // Montanti e scanner X-ray collidibili; arco superiore percorribile!

    const glm::vec3 archGrey(0.78f, 0.81f, 0.85f);
    const glm::vec3 darkSteel(0.20f, 0.24f, 0.30f);

    // Arco metal detector percorribile (luce libera interna 1.4m, architrave a Y=2.45m > 1.95m).
    addBoxPart(scene, id, g.cube, "Montante Metal Detector Sx",
               glm::vec3(-0.82f, 1.20f, 0.0f), glm::vec3(0.22f, 2.40f, 0.65f),
               archGrey, glm::vec3(0.45f), 42.0f, nullptr, glm::vec2(1.0f), true);
    addBoxPart(scene, id, g.cube, "Montante Metal Detector Dx",
               glm::vec3( 0.82f, 1.20f, 0.0f), glm::vec3(0.22f, 2.40f, 0.65f),
               archGrey, glm::vec3(0.45f), 42.0f, nullptr, glm::vec2(1.0f), true);
    addBoxPart(scene, id, g.cube, "Architrave Metal Detector",
               glm::vec3(0.0f, 2.52f, 0.0f), glm::vec3(1.88f, 0.28f, 0.68f),
               darkSteel, glm::vec3(0.65f), 64.0f, nullptr, glm::vec2(1.0f), false);
    addBoxPart(scene, id, g.cube, "LED Stato Varco",
               glm::vec3(0.0f, 2.52f, 0.36f), glm::vec3(0.45f, 0.10f, 0.04f),
               glm::vec3(0.18f, 0.90f, 0.32f), glm::vec3(0.80f), 80.0f,
               nullptr, glm::vec2(1.0f), false);

    // Scanner bagagli a raggi X affiancato sul lato destro (X = +1.85).
    addBoxPart(scene, id, g.cube, "Nastro Scanner Bagagli",
               glm::vec3(1.85f, 0.42f, 0.0f), glm::vec3(0.95f, 0.84f, 2.8f),
               darkSteel, glm::vec3(0.35f), 32.0f, nullptr, glm::vec2(1.0f), true);
    addBoxPart(scene, id, g.cube, "Tunnel Raggi X",
               glm::vec3(1.85f, 1.22f, 0.0f), glm::vec3(1.05f, 0.85f, 1.25f),
               archGrey, glm::vec3(0.55f), 56.0f, nullptr, glm::vec2(1.0f), true);
    addBoxPart(scene, id, g.cube, "Bordo Sicurezza Scanner",
               glm::vec3(1.85f, 0.84f, 0.66f), glm::vec3(0.98f, 0.14f, 0.06f),
               hazardTex ? glm::vec3(1.0f) : glm::vec3(0.95f, 0.76f, 0.12f),
               glm::vec3(0.15f), 16.0f, hazardTex, glm::vec2(3.0f, 0.5f), false);

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);
}

void buildAirportCafe(Scene& scene, const AirportGeometries& g,
                      const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject("Caffe' Terminal");
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    const glm::vec3 woodWarm(0.54f, 0.34f, 0.18f);
    const glm::vec3 marbleTop(0.94f, 0.93f, 0.90f);
    const glm::vec3 darkSteel(0.18f, 0.21f, 0.25f);
    const glm::vec3 chrome(0.84f, 0.86f, 0.90f);
    const glm::vec3 glassCol(0.68f, 0.88f, 0.96f);

    // Bancone bar principale + piano superiore lucido.
    addBoxPart(scene, id, g.cube, "Bancone Legno Caffe'",
               glm::vec3(0.0f, 0.55f, 0.0f), glm::vec3(5.4f, 1.10f, 1.15f),
               woodWarm, glm::vec3(0.22f), 20.0f);
    addBoxPart(scene, id, g.cube, "Piano Marmo Caffe'",
               glm::vec3(0.0f, 1.14f, 0.05f), glm::vec3(5.6f, 0.09f, 1.32f),
               marbleTop, glm::vec3(0.80f), 96.0f);
    // Teca vetrata pasticceria (alta brillantezza per riflessi).
    addBoxPart(scene, id, g.cube, "Vetrina Pasticceria",
               glm::vec3(-1.35f, 1.52f, 0.08f), glm::vec3(1.8f, 0.68f, 0.78f),
               glassCol, glm::vec3(1.0f), 140.0f);
    // Macchina espresso cromata lucida.
    addBoxPart(scene, id, g.cube, "Macchina Caffe' Cromata",
               glm::vec3(1.35f, 1.48f, -0.10f), glm::vec3(0.95f, 0.62f, 0.55f),
               chrome, glm::vec3(1.0f), 128.0f);
    // Lavagna menu posteriore rialzata.
    addBoxPart(scene, id, g.cube, "Menu Caffe'",
               glm::vec3(0.0f, 2.75f, -1.15f), glm::vec3(4.2f, 1.25f, 0.10f),
               darkSteel, glm::vec3(0.35f), 32.0f);
    // 3 Sgabelli davanti al bancone.
    for (int s = -1; s <= 1; ++s) {
        const float sx = s * 1.55f;
        addShapePart(scene, id, g.cylinder, "Gamba Sgabello",
                     glm::vec3(sx, 0.36f, 1.12f), glm::vec3(0.0f), glm::vec3(0.06f, 0.36f, 0.06f),
                     chrome, glm::vec3(0.90f), 110.0f);
        addShapePart(scene, id, g.cylinder, "Seduta Sgabello",
                     glm::vec3(sx, 0.74f, 1.12f), glm::vec3(0.0f), glm::vec3(0.24f, 0.06f, 0.24f),
                     glm::vec3(0.76f, 0.20f, 0.18f), glm::vec3(0.45f), 40.0f);
    }

    obj.setTRS(worldPos, glm::vec3(0.0f, rotY, 0.0f));
    scene.centerObjectPivot(id);
}

void buildInfoKiosk(Scene& scene, const AirportGeometries& g,
                    const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject("Banco Informazioni");
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    const glm::vec3 infoBlue(0.08f, 0.38f, 0.76f);
    addBoxPart(scene, id, g.cube, "Corpo Info",
               glm::vec3(0.0f, 0.55f, 0.0f), glm::vec3(3.2f, 1.10f, 1.05f),
               infoBlue, glm::vec3(0.40f), 36.0f);
    addBoxPart(scene, id, g.cube, "Piano Info",
               glm::vec3(0.0f, 1.14f, 0.04f), glm::vec3(3.35f, 0.08f, 1.18f),
               glm::vec3(0.95f, 0.96f, 0.98f), glm::vec3(0.80f), 96.0f);
    addShapePart(scene, id, g.cylinder, "Totem Info",
                 glm::vec3(0.0f, 1.75f, -0.32f), glm::vec3(0.0f), glm::vec3(0.32f, 1.75f, 0.32f),
                 infoBlue, glm::vec3(0.65f), 64.0f);
    addShapePart(scene, id, g.sphere, "Sfera Insegna Info",
                 glm::vec3(0.0f, 3.72f, -0.32f), glm::vec3(0.0f), glm::vec3(0.38f),
                 glm::vec3(0.98f, 0.80f, 0.14f), glm::vec3(0.95f), 96.0f);

    obj.setTRS(worldPos, glm::vec3(0.0f, rotY, 0.0f));
    scene.centerObjectPivot(id);
}

void buildPlanter(Scene& scene, const AirportGeometries& g,
                  const std::string& name, const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    addBoxPart(scene, id, g.cube, "Vaso Fioriera",
               glm::vec3(0.0f, 0.40f, 0.0f), glm::vec3(1.25f, 0.80f, 1.25f),
               glm::vec3(0.82f, 0.83f, 0.85f), glm::vec3(0.30f), 28.0f);
    addShapePart(scene, id, g.cylinder, "Fusto Pianta",
                 glm::vec3(0.0f, 1.05f, 0.0f), glm::vec3(0.0f), glm::vec3(0.08f, 0.35f, 0.08f),
                 glm::vec3(0.42f, 0.28f, 0.14f), glm::vec3(0.10f), 12.0f);
    addShapePart(scene, id, g.sphere, "Chioma Pianta 1",
                 glm::vec3(0.0f, 1.65f, 0.0f), glm::vec3(0.0f), glm::vec3(0.62f, 0.55f, 0.62f),
                 glm::vec3(0.16f, 0.52f, 0.22f), glm::vec3(0.18f), 18.0f);
    addShapePart(scene, id, g.sphere, "Chioma Pianta 2",
                 glm::vec3(0.28f, 1.45f, 0.20f), glm::vec3(0.0f), glm::vec3(0.42f),
                 glm::vec3(0.22f, 0.60f, 0.26f), glm::vec3(0.18f), 18.0f);

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);
}

void buildLuggageCluster(Scene& scene, const AirportGeometries& g,
                         const std::string& name, const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    const glm::vec3 metal(0.70f, 0.74f, 0.78f);
    addBoxPart(scene, id, g.cube, "Trolley Grande",
               glm::vec3(-0.35f, 0.44f, 0.0f), glm::vec3(0.55f, 0.82f, 0.32f),
               glm::vec3(0.14f, 0.34f, 0.68f), glm::vec3(0.70f), 64.0f);
    addBoxPart(scene, id, g.cube, "Maniglia Trolley",
               glm::vec3(-0.35f, 1.02f, 0.0f), glm::vec3(0.28f, 0.34f, 0.05f),
               metal, glm::vec3(0.90f), 96.0f);
    addBoxPart(scene, id, g.cube, "Valigia Cabina",
               glm::vec3(0.32f, 0.32f, 0.14f), glm::vec3(0.44f, 0.60f, 0.26f),
               glm::vec3(0.84f, 0.22f, 0.18f), glm::vec3(0.65f), 56.0f,
               nullptr, glm::vec2(1.0f), true, glm::vec3(0.0f, -22.0f, 0.0f));

    obj.setTRS(worldPos, glm::vec3(0.0f, rotY, 0.0f));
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
        // Plafoniere industriali appese alle capriate dell'Hangar.
        for (float lz : { -24.0f, -10.0f }) {
            Instance& lamp = addBoxPart(scene, id, g.cube, "Faro Soffitto Hangar",
                                        glm::vec3(bx, 11.42f, lz), glm::vec3(0.65f, 0.16f, 2.2f),
                                        glm::vec3(0.96f, 0.98f, 1.0f), glm::vec3(0.0f), 1.0f,
                                        nullptr, glm::vec2(1.0f), false);
            lamp.material.lighting = false;
        }
    }

    scene.centerObjectPivot(id);
}

// =============================================================================
// 5b. ATTREZZATURE INTERNE HANGAR (SCAFFALI, SCALA MANUTENZIONE, GENERATORE GPU)
// =============================================================================
void buildIndustrialRack(Scene& scene, const AirportGeometries& g,
                         const std::string& name, const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    const glm::vec3 steel(0.24f, 0.28f, 0.34f);
    const glm::vec3 shelfOrange(0.86f, 0.42f, 0.10f);

    // 4 montanti verticali in acciaio.
    for (float mx : { -2.3f, 2.3f }) {
        for (float mz : { -0.52f, 0.52f }) {
            addBoxPart(scene, id, g.cube, "Montante Scaffale",
                       glm::vec3(mx, 1.85f, mz), glm::vec3(0.10f, 3.70f, 0.10f),
                       steel, glm::vec3(0.70f), 64.0f);
        }
    }
    // 4 ripiani metallici caricati con casse ricambi e taniche.
    const float shelfY[4] = { 0.45f, 1.35f, 2.25f, 3.15f };
    for (int s = 0; s < 4; ++s) {
        addBoxPart(scene, id, g.cube, "Ripiano " + std::to_string(s + 1),
                   glm::vec3(0.0f, shelfY[s], 0.0f), glm::vec3(4.7f, 0.08f, 1.10f),
                   shelfOrange, glm::vec3(0.45f), 40.0f);
    }
    // Cassette e ricambi sui ripiani (varieta' cromatica e materiale).
    addBoxPart(scene, id, g.cube, "Cassa Ricambi Blu",
               glm::vec3(-1.35f, 0.78f, 0.0f), glm::vec3(1.1f, 0.58f, 0.80f),
               glm::vec3(0.14f, 0.36f, 0.68f), glm::vec3(0.45f), 36.0f);
    addBoxPart(scene, id, g.cube, "Cassa Ricambi Grigia",
               glm::vec3(0.25f, 0.74f, 0.0f), glm::vec3(1.2f, 0.50f, 0.78f),
               glm::vec3(0.56f, 0.60f, 0.64f), glm::vec3(0.65f), 56.0f);
    addShapePart(scene, id, g.cylinder, "Tanica Olio Gialla",
                 glm::vec3(1.65f, 0.82f, 0.0f), glm::vec3(0.0f), glm::vec3(0.28f, 0.34f, 0.28f),
                 glm::vec3(0.94f, 0.74f, 0.10f), glm::vec3(0.75f), 48.0f);
    addBoxPart(scene, id, g.cube, "Cassetta Rossa Ripiano",
               glm::vec3(-1.10f, 1.66f, 0.0f), glm::vec3(0.95f, 0.52f, 0.72f),
               glm::vec3(0.82f, 0.16f, 0.16f), glm::vec3(0.80f), 64.0f);
    addBoxPart(scene, id, g.cube, "Scatola Cartone Ricambi",
               glm::vec3(0.85f, 1.70f, 0.0f), glm::vec3(1.35f, 0.62f, 0.82f),
               glm::vec3(0.68f, 0.52f, 0.32f), glm::vec3(0.10f), 10.0f);
    addShapePart(scene, id, g.cylinder, "Cilindro Idraulico Acciaio",
                 glm::vec3(-0.45f, 2.58f, 0.0f), glm::vec3(0.0f, 0.0f, 90.0f),
                 glm::vec3(0.24f, 0.85f, 0.24f),
                 glm::vec3(0.78f, 0.82f, 0.86f), glm::vec3(0.95f), 110.0f);
    addBoxPart(scene, id, g.cube, "Cassa Alta Sicurezza",
               glm::vec3(1.25f, 2.60f, 0.0f), glm::vec3(1.1f, 0.62f, 0.78f),
               glm::vec3(0.18f, 0.48f, 0.32f), glm::vec3(0.35f), 28.0f);

    obj.setTRS(worldPos, glm::vec3(0.0f, rotY, 0.0f));
    scene.centerObjectPivot(id);
}

void buildMaintenanceStairs(Scene& scene, const AirportGeometries& g,
                            const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject("Scala Manutenzione Jet");
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    const glm::vec3 steel(0.34f, 0.38f, 0.44f);
    const glm::vec3 safetyYellow(0.95f, 0.76f, 0.12f);

    // Base su ruote + 6 gradini metallici + pianerottolo superiore + ringhiere gialle.
    addBoxPart(scene, id, g.cube, "Telaio Base Scala",
               glm::vec3(0.0f, 0.22f, 0.0f), glm::vec3(1.55f, 0.12f, 3.2f),
               steel, glm::vec3(0.65f), 56.0f);
    for (int step = 0; step < 6; ++step) {
        const float sy = 0.45f + step * 0.28f;
        const float sz = 1.15f - step * 0.34f;
        addBoxPart(scene, id, g.cube, "Gradino " + std::to_string(step + 1),
                   glm::vec3(0.0f, sy, sz), glm::vec3(1.42f, 0.07f, 0.34f),
                   steel, glm::vec3(0.70f), 64.0f);
    }
    // Pianerottolo superiore (Y = 2.15m) + gambe di supporto posteriori.
    addBoxPart(scene, id, g.cube, "Pianerottolo Scala",
               glm::vec3(0.0f, 2.15f, -1.05f), glm::vec3(1.55f, 0.10f, 1.15f),
               steel, glm::vec3(0.70f), 64.0f);
    for (float lx : { -0.70f, 0.70f }) {
        addBoxPart(scene, id, g.cube, "Montante Posteriore Scala",
                   glm::vec3(lx, 1.18f, -1.52f), glm::vec3(0.08f, 1.98f, 0.08f),
                   steel, glm::vec3(0.70f), 64.0f);
        // Corrimano laterali gialli di sicurezza.
        addBoxPart(scene, id, g.cube, "Corrimano Giallo Scala",
                   glm::vec3(lx, 2.05f, 0.10f), glm::vec3(0.06f, 0.06f, 2.65f),
                   safetyYellow, glm::vec3(0.50f), 48.0f,
                   nullptr, glm::vec2(1.0f), false, glm::vec3(38.0f, 0.0f, 0.0f));
        addBoxPart(scene, id, g.cube, "Parapetto Pianerottolo",
                   glm::vec3(lx, 2.95f, -1.05f), glm::vec3(0.06f, 0.06f, 1.15f),
                   safetyYellow, glm::vec3(0.50f), 48.0f);
    }

    obj.setTRS(worldPos, glm::vec3(0.0f, rotY, 0.0f));
    scene.centerObjectPivot(id);
}

void buildGroundPowerUnit(Scene& scene, const AirportGeometries& g,
                          std::shared_ptr<Texture2D> hazardTex,
                          const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject("Generatore GPU Hangar");
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    const glm::vec3 gpuYellow(0.95f, 0.72f, 0.10f);
    const glm::vec3 darkSteel(0.18f, 0.20f, 0.24f);

    // Telaio + carrozzeria gialla generatore aeroportuale + 4 ruote + tubo scarico.
    addBoxPart(scene, id, g.cube, "Carrozzeria GPU",
               glm::vec3(0.0f, 0.85f, 0.0f), glm::vec3(2.4f, 1.15f, 1.35f),
               gpuYellow, glm::vec3(0.65f), 56.0f);
    addBoxPart(scene, id, g.cube, "Fascia Sicurezza GPU",
               glm::vec3(0.0f, 0.36f, 0.69f), glm::vec3(2.35f, 0.22f, 0.04f),
               hazardTex ? glm::vec3(1.0f) : darkSteel,
               glm::vec3(0.15f), 16.0f, hazardTex, glm::vec2(4.0f, 0.5f));
    addBoxPart(scene, id, g.cube, "Quadro Comandi GPU",
               glm::vec3(1.22f, 0.92f, 0.0f), glm::vec3(0.06f, 0.55f, 0.85f),
               darkSteel, glm::vec3(0.75f), 80.0f);
    addShapePart(scene, id, g.cylinder, "Scarico GPU",
                 glm::vec3(-0.85f, 1.68f, -0.35f), glm::vec3(0.0f), glm::vec3(0.07f, 0.32f, 0.07f),
                 glm::vec3(0.62f, 0.65f, 0.68f), glm::vec3(0.90f), 110.0f);
    for (float wx : { -0.82f, 0.82f }) {
        for (float wz : { -0.68f, 0.68f }) {
            addShapePart(scene, id, g.cylinder, "Ruota GPU",
                         glm::vec3(wx, 0.26f, wz), glm::vec3(90.0f, 0.0f, 0.0f),
                         glm::vec3(0.26f, 0.11f, 0.26f),
                         glm::vec3(0.10f, 0.10f, 0.12f), glm::vec3(0.15f), 14.0f);
        }
    }

    obj.setTRS(worldPos, glm::vec3(0.0f, rotY, 0.0f));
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
// 8. NUOVA TORRE DI CONTROLLO ATC ARCHITETTONICA (~33m) + RADAR ROTANTE
// =============================================================================
void buildControlTower(Scene& scene, const AirportGeometries& g,
                       std::shared_ptr<Texture2D> wallTex,
                       std::shared_ptr<Texture2D> corrugatedTex,
                       const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject("Torre di Controllo ATC");
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = true; // Solo il basamento a terra blocca la camminata; la cabina alta no!

    const glm::vec3 white(1.0f);
    const glm::vec3 lightConcrete(0.88f, 0.90f, 0.93f);
    const glm::vec3 darkSteel(0.18f, 0.22f, 0.28f);
    const glm::vec3 midSteel(0.34f, 0.40f, 0.48f);
    const glm::vec3 accentBlue(0.08f, 0.36f, 0.72f);
    const glm::vec3 glassCab(0.12f, 0.34f, 0.56f);
    const glm::vec3 beaconRed(0.95f, 0.14f, 0.12f);

    // A. Basamento tecnico moderno a 2 livelli con ingresso vetrato lato Piazzale (-X).
    addBoxPart(scene, id, g.cube, "Basamento Inferiore ATC",
               glm::vec3(0.0f, 1.8f, 0.0f), glm::vec3(11.0f, 3.6f, 11.0f),
               wallTex ? white : lightConcrete,
               glm::vec3(0.22f), 24.0f, wallTex, glm::vec2(3.5f, 1.2f), true);
    addBoxPart(scene, id, g.cube, "Fascia Blu Basamento",
               glm::vec3(0.0f, 3.65f, 0.0f), glm::vec3(11.3f, 0.35f, 11.3f),
               accentBlue, glm::vec3(0.65f), 72.0f, nullptr, glm::vec2(1.0f), false);
    addBoxPart(scene, id, g.cube, "Ingresso Vetrato ATC",
               glm::vec3(-5.55f, 1.45f, 0.0f), glm::vec3(0.12f, 2.7f, 4.4f),
               glassCab, glm::vec3(0.95f), 128.0f, nullptr, glm::vec2(1.0f), false);
    addBoxPart(scene, id, g.cube, "Pensilina Ingresso ATC",
               glm::vec3(-6.45f, 3.05f, 0.0f), glm::vec3(2.2f, 0.22f, 5.2f),
               darkSteel, glm::vec3(0.70f), 72.0f, nullptr, glm::vec2(1.0f), false);

    // Secondo livello tecnico del basamento (sopra altezza umana).
    addBoxPart(scene, id, g.cube, "Podio Tecnico ATC",
               glm::vec3(0.0f, 5.1f, 0.0f), glm::vec3(7.6f, 2.6f, 7.6f),
               corrugatedTex ? glm::vec3(0.84f, 0.88f, 0.92f) : midSteel,
               glm::vec3(0.45f), 48.0f, corrugatedTex, glm::vec2(3.0f, 1.0f), false);

    // B. Fusto slanciato con 4 costolature d'acciaio e vano ascensore panoramico vetrato (-X).
    addBoxPart(scene, id, g.cube, "Fusto Centrale ATC",
               glm::vec3(0.0f, 14.4f, 0.0f), glm::vec3(4.2f, 16.2f, 4.2f),
               wallTex ? white : lightConcrete,
               glm::vec3(0.28f), 28.0f, wallTex, glm::vec2(1.6f, 5.5f), false);

    // 4 costolature verticali metalliche agli spigoli del fusto.
    const float ribOff = 2.15f;
    for (int sx : {-1, 1}) {
        for (int sz : {-1, 1}) {
            addBoxPart(scene, id, g.cube, "Costolatura Acciaio",
                       glm::vec3(sx * ribOff, 14.4f, sz * ribOff), glm::vec3(0.58f, 16.4f, 0.58f),
                       darkSteel, glm::vec3(0.75f), 84.0f, nullptr, glm::vec2(1.0f), false);
        }
    }
    // Vano ascensore vetrato sul lato Piazzale (-X) + anelli strutturali orizzontali.
    addBoxPart(scene, id, g.cube, "Vano Ascensore Vetrato",
               glm::vec3(-2.22f, 14.4f, 0.0f), glm::vec3(0.32f, 15.2f, 1.9f),
               glassCab, glm::vec3(1.0f), 140.0f, nullptr, glm::vec2(1.0f), false);
    for (float ry : { 9.5f, 14.5f, 19.5f }) {
        addBoxPart(scene, id, g.cube, "Anello Strutturale Fusto",
                   glm::vec3(0.0f, ry, 0.0f), glm::vec3(4.9f, 0.35f, 4.9f),
                   midSteel, glm::vec3(0.65f), 64.0f, nullptr, glm::vec2(1.0f), false);
    }

    // C. Collo svasato di transizione + 4 puntoni diagonali di supporto cabina.
    addShapePart(scene, id, g.cylinder, "Collo Inferiore Cabina",
                 glm::vec3(0.0f, 22.8f, 0.0f), glm::vec3(0.0f), glm::vec3(3.6f, 0.65f, 3.6f),
                 midSteel, glm::vec3(0.65f), 64.0f, nullptr, glm::vec2(1.0f), false);
    addShapePart(scene, id, g.cylinder, "Piattaforma Ballatoio",
                 glm::vec3(0.0f, 23.75f, 0.0f), glm::vec3(0.0f), glm::vec3(5.6f, 0.42f, 5.6f),
                 darkSteel, glm::vec3(0.75f), 80.0f, nullptr, glm::vec2(1.0f), false);

    // 4 puntoni inclinati che sostengono il ballatoio dal fusto.
    const float strutAngles[4] = { 0.0f, 90.0f, 180.0f, 270.0f };
    for (int s = 0; s < 4; ++s) {
        const float rad = glm::radians(strutAngles[s]);
        const float sx = std::cos(rad) * 3.2f;
        const float sz = std::sin(rad) * 3.2f;
        const glm::vec3 rot(std::sin(rad) * -32.0f, 0.0f, std::cos(rad) * 32.0f);
        addBoxPart(scene, id, g.cube, "Puntone Cabina",
                   glm::vec3(sx, 22.0f, sz), glm::vec3(0.42f, 4.2f, 0.42f),
                   darkSteel, glm::vec3(0.72f), 80.0f, nullptr, glm::vec2(1.0f), false, rot);
    }

    // Ringhiera perimetrale del ballatoio (anello corrimano + 12 montanti).
    addShapePart(scene, id, g.torus, "Corrimano Ballatoio",
                 glm::vec3(0.0f, 25.05f, 0.0f), glm::vec3(0.0f), glm::vec3(5.45f, 0.35f, 5.45f),
                 glm::vec3(0.76f, 0.80f, 0.85f), glm::vec3(0.90f), 96.0f,
                 nullptr, glm::vec2(1.0f), false);
    for (int p = 0; p < 12; ++p) {
        const float ang = glm::radians(p * 30.0f);
        addShapePart(scene, id, g.cylinder, "Montante Ringhiera",
                     glm::vec3(std::cos(ang) * 5.42f, 24.55f, std::sin(ang) * 5.42f),
                     glm::vec3(0.0f), glm::vec3(0.06f, 0.55f, 0.06f),
                     darkSteel, glm::vec3(0.70f), 64.0f, nullptr, glm::vec2(1.0f), false);
    }

    // D. Cabina di Controllo panoramica vetrata (360°) con 8 montanti inclinati e console interna.
    addShapePart(scene, id, g.cylinder, "Console Interna ATC",
                 glm::vec3(0.0f, 24.85f, 0.0f), glm::vec3(0.0f), glm::vec3(3.1f, 0.65f, 3.1f),
                 glm::vec3(0.22f, 0.25f, 0.30f), glm::vec3(0.45f), 32.0f,
                 nullptr, glm::vec2(1.0f), false);
    addShapePart(scene, id, g.cylinder, "Vetrata Panoramica ATC",
                 glm::vec3(0.0f, 26.05f, 0.0f), glm::vec3(0.0f), glm::vec3(4.35f, 1.95f, 4.35f),
                 glassCab, glm::vec3(1.0f), 140.0f, nullptr, glm::vec2(1.0f), false);

    // 8 montanti metallici verticali lungo il perimetro della vetrata.
    for (int m = 0; m < 8; ++m) {
        const float ang = glm::radians(m * 45.0f + 22.5f);
        addBoxPart(scene, id, g.cube, "Montante Cabina ATC",
                   glm::vec3(std::cos(ang) * 4.42f, 26.05f, std::sin(ang) * 4.42f),
                   glm::vec3(0.24f, 3.95f, 0.24f),
                   darkSteel, glm::vec3(0.80f), 96.0f, nullptr, glm::vec2(1.0f), false);
    }

    // E. Tetto aggettante a doppio disco + fascia blu + radome bianco + antenna con faro rosso.
    addShapePart(scene, id, g.cylinder, "Cornice Tetto ATC",
                 glm::vec3(0.0f, 28.25f, 0.0f), glm::vec3(0.0f), glm::vec3(5.85f, 0.32f, 5.85f),
                 accentBlue, glm::vec3(0.75f), 80.0f, nullptr, glm::vec2(1.0f), false);
    addShapePart(scene, id, g.cylinder, "Tetto Superiore ATC",
                 glm::vec3(0.0f, 28.75f, 0.0f), glm::vec3(0.0f), glm::vec3(5.25f, 0.28f, 5.25f),
                 lightConcrete, glm::vec3(0.40f), 36.0f, nullptr, glm::vec2(1.0f), false);

    // Cupola radome bianca lucida + palo antenna con faro rosso (ben distanziati dal radar centrale).
    addShapePart(scene, id, g.sphere, "Cupola Radome",
                 glm::vec3(-3.4f, 29.8f, -2.0f), glm::vec3(0.0f), glm::vec3(1.05f),
                 glm::vec3(0.96f, 0.97f, 0.99f), glm::vec3(0.90f), 64.0f,
                 nullptr, glm::vec2(1.0f), false);
    addShapePart(scene, id, g.cylinder, "Palo Antenna ATC",
                 glm::vec3(3.5f, 31.2f, 2.2f), glm::vec3(0.0f), glm::vec3(0.10f, 2.2f, 0.10f),
                 glm::vec3(0.85f, 0.87f, 0.90f), glm::vec3(0.85f), 96.0f,
                 nullptr, glm::vec2(1.0f), false);
    addShapePart(scene, id, g.sphere, "Faro Segnalazione Rosso",
                 glm::vec3(3.5f, 33.55f, 2.2f), glm::vec3(0.0f), glm::vec3(0.32f),
                 beaconRed, glm::vec3(0.95f), 80.0f, nullptr, glm::vec2(1.0f), false);

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);

    // F. Oggetto separato per l'antenna radar rotante centrata sul tetto (nessuna collisione a 360°).
    const std::size_t radarId = scene.addObject("Radar Torre ATC");
    Object& radarObj = scene.object(radarId);
    radarObj.collidable = false;

    addShapePart(scene, radarId, g.cylinder, "Base Rotante Radar",
                 glm::vec3(0.0f, 1.15f, 0.0f), glm::vec3(0.0f), glm::vec3(0.32f, 1.15f, 0.32f),
                 darkSteel, glm::vec3(0.80f), 80.0f, nullptr, glm::vec2(1.0f), false);
    addBoxPart(scene, radarId, g.cube, "Barra Scanner Radar",
               glm::vec3(0.0f, 2.55f, 0.0f), glm::vec3(4.1f, 0.60f, 0.30f),
               glm::vec3(0.94f, 0.95f, 0.97f), glm::vec3(0.85f), 72.0f,
               nullptr, glm::vec2(1.0f), false);
    addBoxPart(scene, radarId, g.cube, "Banda Arancio Radar",
               glm::vec3(0.0f, 2.55f, 0.17f), glm::vec3(3.9f, 0.20f, 0.06f),
               glm::vec3(0.96f, 0.38f, 0.06f), glm::vec3(0.60f), 48.0f,
               nullptr, glm::vec2(1.0f), false);
    addBoxPart(scene, radarId, g.cube, "Contrappeso Radar",
               glm::vec3(0.0f, 2.35f, -0.42f), glm::vec3(1.0f, 0.32f, 0.50f),
               darkSteel, glm::vec3(0.75f), 64.0f, nullptr, glm::vec2(1.0f), false);

    radarObj.setTRS(worldPos + glm::vec3(0.0f, 29.0f, 0.0f));
}

// =============================================================================
// 8b. PAESAGGIO ESTERNO (COLLINE, BOSCHETTI ALBERI, STRADA ACCESSO, SERBATOI)
//     Tutti esclusi dall'auto-fit F5 per mantenere lo zoom Editor sull'aeroporto.
// =============================================================================
void buildOuterLandscape(Scene& scene, TextureLibrary& textures,
                         CollisionSystem& collisions,
                         const AirportGeometries& g,
                         std::shared_ptr<Texture2D> wallTex,
                         std::shared_ptr<Texture2D> hazardTex) {
    // 1. Anello montuoso continuo a 360° (28 montagne OBJ sovrapposte ai piedi, zero spazi vuoti).
    //    Caricato UNA sola volta in GPU e replicato con duplicateObject(); tutte le montagne sono
    //    selezionabili in modalita' Editor e ben oltre i boschetti (alberi max X=+-156, Nord Z=-158, Sud Z=+94).
    {
        struct MountainSpec { glm::vec3 pos; float rotY; float span; };
        const MountainSpec mountains[] = {
            // Lato Nord (9 montagne ravvicinate, passo ~62m, span 140-165m -> catena continua!)
            { { -255.0f, -0.1f, -242.0f },  15.0f, 145.0f },
            { { -195.0f, -0.1f, -252.0f },  72.0f, 152.0f },
            { { -130.0f, -0.1f, -258.0f }, 128.0f, 158.0f },
            { {  -65.0f, -0.1f, -262.0f }, 190.0f, 162.0f },
            { {    0.0f, -0.1f, -265.0f }, 255.0f, 165.0f },
            { {   65.0f, -0.1f, -262.0f }, 312.0f, 162.0f },
            { {  130.0f, -0.1f, -258.0f },  44.0f, 158.0f },
            { {  195.0f, -0.1f, -252.0f }, 108.0f, 152.0f },
            { {  255.0f, -0.1f, -242.0f }, 175.0f, 145.0f },

            // Lato Ovest (6 montagne continue da Nord-Ovest a Sud-Ovest, piedi <= X=-176)
            { { -260.0f, -0.1f, -175.0f },  38.0f, 145.0f },
            { { -256.0f, -0.1f, -108.0f }, 112.0f, 148.0f },
            { { -258.0f, -0.1f,  -40.0f }, 188.0f, 150.0f },
            { { -256.0f, -0.1f,   28.0f }, 262.0f, 148.0f },
            { { -254.0f, -0.1f,   96.0f }, 325.0f, 142.0f },
            { { -242.0f, -0.1f,  162.0f },  55.0f, 138.0f },

            // Lato Est (6 montagne continue da Nord-Est a Sud-Est, piedi >= X=+176)
            { {  260.0f, -0.1f, -175.0f }, 295.0f, 145.0f },
            { {  256.0f, -0.1f, -108.0f }, 215.0f, 148.0f },
            { {  258.0f, -0.1f,  -40.0f }, 140.0f, 150.0f },
            { {  256.0f, -0.1f,   28.0f },  68.0f, 148.0f },
            { {  254.0f, -0.1f,   96.0f }, 350.0f, 142.0f },
            { {  242.0f, -0.1f,  162.0f }, 248.0f, 138.0f },

            // Lato Sud (7 montagne continue dietro la strada di accesso, piedi >= Z=+120)
            { { -185.0f, -0.1f,  190.0f },  85.0f, 138.0f },
            { { -122.0f, -0.1f,  196.0f }, 150.0f, 142.0f },
            { {  -60.0f, -0.1f,  200.0f }, 218.0f, 145.0f },
            { {    0.0f, -0.1f,  202.0f }, 284.0f, 146.0f },
            { {   60.0f, -0.1f,  200.0f },  24.0f, 145.0f },
            { {  122.0f, -0.1f,  196.0f },  98.0f, 142.0f },
            { {  185.0f, -0.1f,  190.0f }, 168.0f, 138.0f }
        };

        constexpr std::size_t kInvalid = static_cast<std::size_t>(-1);
        const std::string mountainPath = std::filesystem::exists("models/montagna/montagna.obj")
            ? "models/montagna/montagna.obj"
            : (std::filesystem::exists("models/montagne/montagna.obj") ? "models/montagne/montagna.obj" : "");

        if (!mountainPath.empty()) {
            const std::size_t baseMtnId = AirportBuilder::loadObjSlotOnGround(
                scene, textures, mountainPath,
                mountains[0].pos, glm::vec3(0.0f, mountains[0].rotY, 0.0f),
                mountains[0].span, "Montagna Orizzonte 1 (OBJ)");

            if (baseMtnId != kInvalid) {
                Object& m0 = scene.object(baseMtnId);
                m0.collidable = false;
                m0.selectable = true;
                m0.excludeFromAutoFit = true;

                const std::size_t mtnCount = sizeof(mountains) / sizeof(mountains[0]);
                for (std::size_t i = 1; i < mtnCount; ++i) {
                    const std::size_t copyId = scene.duplicateObject(baseMtnId);
                    Object& mc = scene.object(copyId);
                    mc.name = "Montagna Orizzonte " + std::to_string(i + 1) + " (OBJ)";
                    mc.collidable = false;
                    mc.selectable = true;
                    mc.excludeFromAutoFit = true;
                    AirportBuilder::placeObjectOnGround(
                        scene, copyId,
                        mountains[i].pos, glm::vec3(0.0f, mountains[i].rotY, 0.0f),
                        mountains[i].span * 0.5f);
                }
            }
        }
    }

    // 2. Boschetti e filari di alberi 3D OBJ sparsi attorno all'aeroporto:
    //    3 specie distinte (0 = Quercia, 1 = Melo, 2 = Pino), ciascuna caricata UNA sola
    //    volta in GPU e istanziata con Scene::duplicateObject() con scale e rotazioni variate.
    {
        struct TreeSpec { float x; float z; float scale; int species; }; // 0=Oak, 1=Apple, 2=Pine
        const TreeSpec trees[] = {
            // Bosco Ovest (oltre l'Hangar, X in [-165, -102], evita deposito carburante Z in [-82,-56])
            { -104.0f, -44.0f, 1.25f, 2 }, { -114.0f, -38.0f, 1.15f, 0 }, { -126.0f, -45.0f, 1.40f, 2 },
            { -105.0f, -24.0f, 1.30f, 1 }, { -118.0f, -18.0f, 1.35f, 2 }, { -134.0f, -26.0f, 1.20f, 0 },
            { -104.0f,  -4.0f, 1.20f, 0 }, { -116.0f,   4.0f, 1.25f, 1 }, { -130.0f,  -2.0f, 1.45f, 2 },
            { -106.0f,  16.0f, 1.30f, 2 }, { -120.0f,  22.0f, 1.15f, 0 }, { -138.0f,  18.0f, 1.35f, 1 },
            { -104.0f,  36.0f, 1.20f, 1 }, { -118.0f,  40.0f, 1.40f, 2 }, { -146.0f, -10.0f, 1.50f, 2 },
            { -152.0f,  32.0f, 1.35f, 0 }, { -156.0f, -36.0f, 1.45f, 1 },

            // Bosco Est (oltre Torre ATC ed Eliporto, X in [+102, +168])
            {  106.0f, -66.0f, 1.40f, 2 }, {  118.0f, -58.0f, 1.25f, 0 }, {  132.0f, -68.0f, 1.45f, 2 },
            {  105.0f, -44.0f, 1.25f, 1 }, {  116.0f, -34.0f, 1.35f, 2 }, {  134.0f, -40.0f, 1.20f, 0 },
            {  106.0f, -18.0f, 1.30f, 0 }, {  120.0f, -12.0f, 1.25f, 1 }, {  136.0f, -16.0f, 1.45f, 2 },
            {  107.0f,   4.0f, 1.35f, 2 }, {  118.0f,  12.0f, 1.20f, 0 }, {  134.0f,   8.0f, 1.30f, 1 },
            {  106.0f,  26.0f, 1.25f, 1 }, {  122.0f,  32.0f, 1.40f, 2 }, {  140.0f,  28.0f, 1.30f, 0 },
            {  108.0f,  42.0f, 1.30f, 0 }, {  152.0f, -26.0f, 1.50f, 2 }, {  156.0f,  14.0f, 1.40f, 2 },

            // Fascia boschiva Nord oltre la pista di decollo (Z in [-172, -152])
            { -168.0f, -154.0f, 1.50f, 2 }, { -146.0f, -160.0f, 1.35f, 0 }, { -124.0f, -152.0f, 1.40f, 1 },
            { -102.0f, -162.0f, 1.55f, 2 }, {  -80.0f, -154.0f, 1.30f, 0 }, {  -56.0f, -160.0f, 1.45f, 2 },
            {  -32.0f, -152.0f, 1.35f, 1 }, {   -8.0f, -162.0f, 1.50f, 2 }, {   18.0f, -154.0f, 1.30f, 0 },
            {   42.0f, -160.0f, 1.45f, 2 }, {   66.0f, -152.0f, 1.35f, 1 }, {   90.0f, -162.0f, 1.50f, 2 },
            {  114.0f, -154.0f, 1.35f, 0 }, {  138.0f, -160.0f, 1.45f, 1 }, {  164.0f, -156.0f, 1.55f, 2 },
            {  -90.0f, -172.0f, 1.60f, 2 }, {  -20.0f, -172.0f, 1.50f, 0 }, {   54.0f, -172.0f, 1.60f, 2 },
            {  126.0f, -171.0f, 1.50f, 2 },

            // Viale alberato e boschetti Sud attorno alla strada di accesso (Z = +50 e Z in [+74, +96])
            {  -82.0f,  50.5f, 1.15f, 0 }, {  -56.0f,  50.5f, 1.15f, 1 }, {  -30.0f,  50.5f, 1.15f, 0 },
            {   30.0f,  50.5f, 1.15f, 0 }, {   56.0f,  50.5f, 1.15f, 1 }, {   82.0f,  50.5f, 1.20f, 0 },
            {  -96.0f,  76.0f, 1.35f, 2 }, {  -64.0f,  75.0f, 1.25f, 1 }, {  -34.0f,  78.0f, 1.35f, 2 },
            {   -4.0f,  76.0f, 1.25f, 0 }, {   28.0f,  78.0f, 1.35f, 2 }, {   62.0f,  75.0f, 1.25f, 1 },
            {   96.0f,  76.0f, 1.40f, 2 }, {  -48.0f,  94.0f, 1.45f, 2 }, {   48.0f,  94.0f, 1.45f, 2 }
        };

        constexpr std::size_t kInvalid = static_cast<std::size_t>(-1);
        const char* speciesPaths[3] = {
            "models/alberi/AlberoOAK.obj",
            "models/alberi/RedDeliciousApple.obj",
            "models/alberi/pine.obj"
        };
        const char* speciesLabels[3] = {
            "Quercia Paesaggio",
            "Albero Melo Paesaggio",
            "Pino Paesaggio"
        };
        const float speciesBaseHeight[3] = { 10.5f, 10.2f, 12.8f };

        std::size_t baseIds[3] = { kInvalid, kInvalid, kInvalid };
        bool attempted[3] = { false, false, false };

        int treeIdx = 0;
        for (const TreeSpec& t : trees) {
            ++treeIdx;
            const int sp = std::clamp(t.species, 0, 2);
            const float yawDeg = static_cast<float>((treeIdx * 73) % 360);
            const float treeHeight = speciesBaseHeight[sp] * t.scale;

            if (!attempted[sp]) {
                attempted[sp] = true;
                baseIds[sp] = AirportBuilder::loadObjSlotOnGround(
                    scene, textures, speciesPaths[sp],
                    glm::vec3(t.x, 0.0f, t.z), glm::vec3(0.0f, yawDeg, 0.0f),
                    treeHeight, std::string(speciesLabels[sp]) + " (OBJ)");
                if (baseIds[sp] != kInvalid) {
                    Object& treeObj = scene.object(baseIds[sp]);
                    treeObj.collidable = false;
                    treeObj.selectable = true;
                    treeObj.excludeFromAutoFit = true;
                    for (Instance& part : treeObj.instances) {
                        part.material.specularColor = glm::vec3(0.08f);
                        part.material.shininess = 10.0f;
                    }
                }
            } else if (baseIds[sp] != kInvalid) {
                const std::size_t copyId = scene.duplicateObject(baseIds[sp]);
                Object& copyObj = scene.object(copyId);
                copyObj.name = std::string(speciesLabels[sp]) + " " + std::to_string(treeIdx) + " (OBJ)";
                copyObj.collidable = false;
                copyObj.selectable = true;
                copyObj.excludeFromAutoFit = true;
                AirportBuilder::placeObjectOnGround(
                    scene, copyId,
                    glm::vec3(t.x, 0.0f, t.z), glm::vec3(0.0f, yawDeg, 0.0f),
                    treeHeight * 0.5f);
            }

            // Hitbox compatta sul tronco di ogni albero (permette di avvicinarsi alla chioma ma non attraversare il tronco).
            const float trunkW = 1.35f * t.scale;
            collisions.addStaticBox(
                glm::vec3(t.x - trunkW * 0.5f, 0.0f, t.z - trunkW * 0.5f),
                glm::vec3(t.x + trunkW * 0.5f, 4.5f, t.z + trunkW * 0.5f),
                std::string(speciesLabels[sp]) + " (Tronco)");
        }
    }

    // 3. Strada di accesso aeroportuale esterna (Sud, dietro il Terminal, Z = +61).
    {
        const std::size_t id = scene.addObject("Strada Accesso Aeroporto");
        Object& obj = scene.object(id);
        obj.collidable = false;
        obj.selectable = false;
        obj.excludeFromAutoFit = true;

        addBoxPart(scene, id, g.cube, "Carreggiata Asfalto",
                   glm::vec3(0.0f, 0.01f, 61.5f), glm::vec3(320.0f, 0.04f, 12.0f),
                   glm::vec3(0.18f, 0.19f, 0.21f), glm::vec3(0.10f), 14.0f,
                   nullptr, glm::vec2(1.0f), false);
        for (int x = -145; x <= 145; x += 12) {
            addBoxPart(scene, id, g.cube, "Linea Stradale",
                       glm::vec3(static_cast<float>(x), 0.035f, 61.5f), glm::vec3(5.5f, 0.02f, 0.28f),
                       glm::vec3(0.94f, 0.95f, 0.96f), glm::vec3(0.12f), 16.0f,
                       nullptr, glm::vec2(1.0f), false);
        }
    }

    // 4. Deposito Carburante Avio (fuori perimetro Ovest, ben distante dalla taxiway Sud).
    {
        const std::size_t id = scene.addObject("Deposito Carburante Esterno");
        Object& obj = scene.object(id);
        obj.collidable = false;
        obj.selectable = false;
        obj.excludeFromAutoFit = true;

        const glm::vec3 tankWhite(0.92f, 0.94f, 0.96f);
        const glm::vec3 stripeRed(0.84f, 0.16f, 0.16f);
        for (int k = 0; k < 3; ++k) {
            const float tx = -134.0f + k * 11.5f;
            addShapePart(scene, id, g.cylinder, "Serbatoio Avio " + std::to_string(k + 1),
                         glm::vec3(tx, 3.8f, -62.0f), glm::vec3(0.0f), glm::vec3(4.2f, 3.8f, 4.2f),
                         tankWhite, glm::vec3(0.65f), 64.0f, nullptr, glm::vec2(1.0f), false);
            addShapePart(scene, id, g.cylinder, "Fascia Serbatoio",
                         glm::vec3(tx, 5.6f, -62.0f), glm::vec3(0.0f), glm::vec3(4.26f, 0.45f, 4.26f),
                         stripeRed, glm::vec3(0.50f), 48.0f, nullptr, glm::vec2(1.0f), false);
        }
        addBoxPart(scene, id, g.cube, "Cabina Pompe Carburante",
                   glm::vec3(-122.5f, 2.2f, -50.0f), glm::vec3(11.0f, 4.4f, 6.5f),
                   wallTex ? glm::vec3(1.0f) : glm::vec3(0.82f, 0.84f, 0.86f),
                   glm::vec3(0.25f), 24.0f, wallTex, glm::vec2(2.5f, 1.2f), false);
        addBoxPart(scene, id, g.cube, "Fascia Sicurezza Deposito",
                   glm::vec3(-122.5f, 0.55f, -46.7f), glm::vec3(10.8f, 0.9f, 0.08f),
                   hazardTex ? glm::vec3(1.0f) : glm::vec3(0.95f, 0.76f, 0.12f),
                   glm::vec3(0.15f), 16.0f, hazardTex, glm::vec2(6.0f, 0.6f), false);
    }
}

// Applica una texture livrea personalizzata (e il colore accento sui motori/winglets Material.038)
// a una copia dell'Airbus A330-300 senza duplicare alcuna geometria GPU.
void applyAirplaneLivery(Object& obj,
                         std::shared_ptr<Texture2D> liveryTex,
                         const glm::vec3& accentColor,
                         bool changeAccent) {
    for (Instance& part : obj.instances) {
        if (liveryTex && part.material.useTexture) {
            part.material.diffuseTexture = liveryTex;
            part.importedMaterial.diffuseTexture = liveryTex;
        }
        if (changeAccent && part.materialName == "Material.038") {
            part.material.diffuseColor = accentColor;
            part.importedMaterial.diffuseColor = accentColor;
        }
    }
}

// =============================================================================
// 9. TORRI FARO, MANICA A VENTO, BANDIERA, CARRELLI BAGAGLI, RECINZIONI, CONI
// =============================================================================
void buildFloodlightTower(Scene& scene, const AirportGeometries& g,
                          const std::string& name, const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = true; // Solo plinto e palo bloccano a terra; i proiettori a 12m no.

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
    obj.colliderPerPart = true; // Solo base e asta collidono a terra; la manica e' a 6.8m.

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
    obj.colliderPerPart = true; // Solo basamento e pennone collidono; il drappo e' a 8m.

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
    // Lato Nord (Z = -78) diviso in 3 tratti per lasciare 2 ampi varchi taxiway (30m ciascuno)
    // centrati a X = -40 ([-55, -25]) e X = +40 ([+25, +55]) per il passaggio degli aerei in pista!
    struct FenceSeg { const char* name; float xMin; float xMax; };
    const FenceSeg northFences[3] = {
        { "Barriera Nord Ovest",   -92.0f, -55.0f },
        { "Barriera Nord Centro",  -25.0f,  25.0f },
        { "Barriera Nord Est",      55.0f,  92.0f }
    };
    for (const FenceSeg& seg : northFences) {
        const float w = seg.xMax - seg.xMin;
        const float cx = 0.5f * (seg.xMin + seg.xMax);
        addBoxPart(scene, id, g.cube, std::string(seg.name) + " Sup",
                   glm::vec3(cx, 1.35f, -78.0f), glm::vec3(w, 0.14f, 0.16f),
                   railCol, glm::vec3(0.60f), 48.0f, nullptr, glm::vec2(1.0f), true);
        addBoxPart(scene, id, g.cube, std::string(seg.name) + " Inf",
                   glm::vec3(cx, 0.65f, -78.0f), glm::vec3(w, 0.14f, 0.16f),
                   railCol, glm::vec3(0.60f), 48.0f, nullptr, glm::vec2(1.0f), false);
        for (float x = seg.xMin; x <= seg.xMax + 0.1f; x += 7.5f) {
            const float px = std::min(x, seg.xMax);
            addBoxPart(scene, id, g.cube, "Paletto Nord",
                       glm::vec3(px, 0.85f, -78.0f), glm::vec3(0.16f, 1.7f, 0.16f),
                       postCol, glm::vec3(0.65f), 64.0f, nullptr, glm::vec2(1.0f), false);
        }
    }

    addBoxPart(scene, id, g.cube, "Barriera Sud",
               glm::vec3(0.0f, 1.15f, 46.0f), glm::vec3(184.2f, 1.8f, 0.22f),
               postCol, glm::vec3(0.25f), 20.0f, nullptr, glm::vec2(1.0f), true);

    addBoxPart(scene, id, g.cube, "Barriera Ovest",
               glm::vec3(-92.0f, 1.15f, -16.0f), glm::vec3(0.22f, 1.8f, 124.2f),
               postCol, glm::vec3(0.25f), 20.0f, nullptr, glm::vec2(1.0f), true);
    addBoxPart(scene, id, g.cube, "Barriera Est",
               glm::vec3(92.0f, 1.15f, -16.0f), glm::vec3(0.22f, 1.8f, 124.2f),
               postCol, glm::vec3(0.25f), 20.0f, nullptr, glm::vec2(1.0f), true);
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
// 10. COLLIDER AABB COMPORDATI ALLA FORMA REALE DEI VELIVOLI (FUSOLIERA / MOTORI)
//     Evita un unico mega-box rettangolare pieno d'aria vuota sotto ali e rotore!
// =============================================================================
void addGroundBoxCollider(CollisionSystem& collisions,
                          const glm::vec3& baseCenter,
                          const glm::vec3& fullSize,
                          const std::string& label) {
    const glm::vec3 halfXZ(fullSize.x * 0.5f, 0.0f, fullSize.z * 0.5f);
    collisions.addStaticBox(
        glm::vec3(baseCenter.x - halfXZ.x, baseCenter.y, baseCenter.z - halfXZ.z),
        glm::vec3(baseCenter.x + halfXZ.x, baseCenter.y + fullSize.y, baseCenter.z + halfXZ.z),
        label);
}

// Registra i volumi AABB aderenti alla fusoliera e ai due motori di un aereo di linea.
// Le ali alte (> 2.2m) restano percorribili sotto senza blocchi invisibili.
void addAirlinerColliders(CollisionSystem& collisions,
                          const glm::vec3& pos,
                          float rotYDeg,
                          float length,
                          const std::string& name) {
    // aereo.obj ha il muso lungo -X: ruotato di rotY -> forward = (-cos, 0, sin), right = (sin, 0, cos).
    const float rad = glm::radians(rotYDeg);
    const glm::vec3 forward(-std::cos(rad), 0.0f, std::sin(rad));
    const glm::vec3 right(std::sin(rad), 0.0f, std::cos(rad));
    const bool alongZ = std::abs(std::sin(rad)) > 0.707f;

    const float fuseLen = length * 0.92f;
    const float fuseWid = length * 0.125f;
    // Posizione esatta delle gondole motori misurata su aereo.obj: +10.5% verso il muso, +-14.2% laterale.
    const float engFwd = length * 0.105f;
    const float engLat = length * 0.142f;
    const glm::vec3 engLeft  = pos + forward * engFwd - right * engLat;
    const glm::vec3 engRight = pos + forward * engFwd + right * engLat;

    if (alongZ) {
        addGroundBoxCollider(collisions, pos, glm::vec3(fuseWid, 5.2f, fuseLen), name + " (Fusoliera)");
        addGroundBoxCollider(collisions, engLeft,  glm::vec3(2.6f, 2.8f, 4.8f), name + " (Motore Sx)");
        addGroundBoxCollider(collisions, engRight, glm::vec3(2.6f, 2.8f, 4.8f), name + " (Motore Dx)");
    } else {
        addGroundBoxCollider(collisions, pos, glm::vec3(fuseLen, 5.2f, fuseWid), name + " (Fusoliera)");
        addGroundBoxCollider(collisions, engLeft,  glm::vec3(4.8f, 2.8f, 2.6f), name + " (Motore Sx)");
        addGroundBoxCollider(collisions, engRight, glm::vec3(4.8f, 2.8f, 2.6f), name + " (Motore Dx)");
    }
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

    // Nuovi arredi interni Terminal: banchi Gate, varchi sicurezza percorribili, Caffe', Info, piante e valigie.
    buildGateDesk(scene, g, "Banco Gate A1", glm::vec3(-17.2f, 0.0f, 25.8f));
    buildGateDesk(scene, g, "Banco Gate A2", glm::vec3( -4.8f, 0.0f, 25.8f));
    buildGateDesk(scene, g, "Banco Gate A3", glm::vec3( 17.2f, 0.0f, 25.8f));

    buildSecurityGate(scene, g, hazardTex, "Varco Sicurezza 1", glm::vec3(-3.8f, 0.0f, 31.8f));
    buildSecurityGate(scene, g, hazardTex, "Varco Sicurezza 2", glm::vec3( 2.8f, 0.0f, 31.8f));

    buildAirportCafe(scene, g, glm::vec3(-29.2f, 0.0f, 29.8f), 90.0f);
    buildInfoKiosk(scene, g, glm::vec3(27.8f, 0.0f, 38.8f), -35.0f);

    buildPlanter(scene, g, "Fioriera Terminal 1", glm::vec3(-28.8f, 0.0f, 25.5f));
    buildPlanter(scene, g, "Fioriera Terminal 2", glm::vec3( 28.8f, 0.0f, 25.5f));
    buildPlanter(scene, g, "Fioriera Terminal 3", glm::vec3( -8.5f, 0.0f, 34.6f));
    buildPlanter(scene, g, "Fioriera Terminal 4", glm::vec3(  7.2f, 0.0f, 34.6f));

    buildLuggageCluster(scene, g, "Valigie Check-in 1", glm::vec3(-22.2f, 0.0f, 35.4f),  15.0f);
    buildLuggageCluster(scene, g, "Valigie Check-in 2", glm::vec3(-13.8f, 0.0f, 35.6f), -25.0f);
    buildLuggageCluster(scene, g, "Valigie Attesa",     glm::vec3( 14.2f, 0.0f, 32.3f),  40.0f);

    // 3. Grande Hangar Aeronautico (Ovest), Vetrina Speculare, Banco, Scaffali, Scala, GPU e Cassetta OBJ.
    buildHangar(scene, g, hangarFlrTex, corrugatedTex, hazardTex);
    buildSpecularShowcase(scene, g, hazardTex, glm::vec3(-61.5f, 0.0f, -7.0f));
    buildMaintenanceBench(scene, g, glm::vec3(-82.0f, 0.0f, -5.5f));
    buildIndustrialRack(scene, g, "Scaffale Ricambi Ovest", glm::vec3(-86.5f, 0.0f, -11.0f), 90.0f);
    buildIndustrialRack(scene, g, "Scaffale Ricambi Nord",  glm::vec3(-64.5f, 0.0f, -30.5f),  0.0f);
    buildMaintenanceStairs(scene, g, glm::vec3(-67.8f, 0.0f, -15.6f), 0.0f);
    buildGroundPowerUnit(scene, g, hazardTex, glm::vec3(-72.0f, 0.0f, -6.2f), 15.0f);

    // Modello 3D OBJ Cassetta degli Attrezzi (caricato 1 volta e istanziato sul banco e vicino al Jet).
    const std::string toolboxPath = findFirstExisting({
        "models/CassettaAttrezzi/cassetta.obj",
        "models/cassetta/cassetta.obj"
    });
    if (!toolboxPath.empty()) {
        constexpr std::size_t kInvalidIdx = static_cast<std::size_t>(-1);
        const std::size_t tb1 = loadObjSlotOnGround(
            scene, textures, toolboxPath,
            glm::vec3(-81.2f, 1.02f, -5.45f), glm::vec3(0.0f, 18.0f, 0.0f),
            0.85f, "Cassetta Attrezzi Banco (OBJ)");
        if (tb1 != kInvalidIdx) {
            scene.object(tb1).collidable = false; // Gia' sopra il Banco Manutenzione collidibile.
            const std::size_t tb2 = scene.duplicateObject(tb1);
            Object& tb2Obj = scene.object(tb2);
            tb2Obj.name = "Cassetta Attrezzi Jet (OBJ)";
            tb2Obj.collidable = true;
            tb2Obj.colliderPerPart = false;
            placeObjectOnGround(scene, tb2,
                                glm::vec3(-65.6f, 0.05f, -13.8f),
                                glm::vec3(0.0f, -32.0f, 0.0f),
                                0.48f); // ~0.96m lunghezza a terra vicino alla scala manutenzione
        }
    }

    // 4. Nuova Torre di Controllo ATC architettonica (~33m + radar rotante).
    buildControlTower(scene, g, termWallTex, corrugatedTex, glm::vec3(68.0f, 0.0f, -48.0f));

    // 4b. Paesaggio esterno (montagne, alberi OBJ con hitbox tronco, strada, deposito carburante).
    buildOuterLandscape(scene, textures, collisions, g, termWallTex, hazardTex);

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

    // 6. Recinzioni fisiche perimetrali + limiti mondo ampliati per permettere al player
    //    di uscire dai 2 varchi taxiway e percorrere tutto il circuito pista smussato!
    buildPerimeterFences(scene, g);
    collisions.setWorldBounds(-180.0f, 180.0f, -144.0f, 45.2f);

    // 7. Modelli 3D OBJ (4 Aerei A330 con 3 livree/compagnie diverse, Business Jet, Elicottero EC135).
    //    - Gate A1 & Gate A3: Compagnia 1 (Airbus Blu Navy originale - 2 aerei stessa compagnia)
    //    - Gate A2:           Compagnia 2 (Livrea Rosso Cremisi & Oro)
    //    - Pista Decollo:     Compagnia 3 (Livrea Verde Smeraldo & Rosso, pronto al decollo sul lato Nord!)
    struct PlaneStand {
        const char* name;
        glm::vec3 pos;
        float rotY;
        float span;
        int liveryId;       // 0 = Blu originale, 1 = Rosso/Oro, 2 = Verde/Rosso
        bool onRunway;      // true = escluso da auto-fit F5 ma comunque visitabile e collidibile!
    };
    const PlaneStand stands[4] = {
        { "Aereo Gate A1 - Compagnia Blu (OBJ)",     glm::vec3(-34.0f, 0.0f,   -6.0f),  86.0f, 34.0f, 0, false },
        { "Aereo Gate A2 - Compagnia Rossa (OBJ)",   glm::vec3(  0.0f, 0.0f,   -7.0f),  90.0f, 35.0f, 1, false },
        { "Aereo Gate A3 - Compagnia Blu (OBJ)",     glm::vec3( 34.0f, 0.0f,   -6.0f),  94.0f, 34.0f, 0, false },
        { "Aereo Pista Decollo - Compagnia Verde",   glm::vec3( 98.0f, 0.0f, -130.0f),   0.0f, 35.0f, 2, true  }
    };

    auto redLiveryTex   = loadTextureSafe(textures, "models/aereo/livery_rossa.png");
    auto greenLiveryTex = loadTextureSafe(textures, "models/aereo/livery_verde.png");

    constexpr std::size_t kInvalid = static_cast<std::size_t>(-1);
    const std::string mainAirplanePath = findFirstExisting({
        "models/aereo/aereo.obj",
        "models/aereo.obj"
    });

    if (!mainAirplanePath.empty()) {
        const std::size_t basePlaneId = loadObjSlotOnGround(
            scene, textures, mainAirplanePath,
            stands[0].pos, glm::vec3(0.0f, stands[0].rotY, 0.0f),
            stands[0].span, stands[0].name);

        if (basePlaneId != kInvalid) {
            scene.object(basePlaneId).collidable = false;
            addAirlinerColliders(collisions, stands[0].pos, stands[0].rotY, stands[0].span, stands[0].name);

            // Riutilizzo della stessa geometria GPU per gli altri 3 aerei, applicando le 3 livree.
            for (int i = 1; i < 4; ++i) {
                const std::size_t copyId = scene.duplicateObject(basePlaneId);
                Object& copyObj = scene.object(copyId);
                copyObj.name = stands[i].name;
                copyObj.collidable = false;
                copyObj.excludeFromAutoFit = stands[i].onRunway;
                placeObjectOnGround(scene, copyId, stands[i].pos,
                                    glm::vec3(0.0f, stands[i].rotY, 0.0f),
                                    stands[i].span * 0.5f);

                if (stands[i].liveryId == 1) {
                    applyAirplaneLivery(copyObj, redLiveryTex, glm::vec3(0.55f, 0.05f, 0.08f), true);
                } else if (stands[i].liveryId == 2) {
                    applyAirplaneLivery(copyObj, greenLiveryTex, glm::vec3(0.04f, 0.34f, 0.16f), true);
                }

                // Anche l'aereo in pista ha le sue hitbox sagomate perche' ora il player puo' raggiungerlo!
                addAirlinerColliders(collisions, stands[i].pos, stands[i].rotY, stands[i].span, stands[i].name);
            }
        }
    }

    // Slot 5: Business Jet dentro il Grande Hangar (muso di jet.obj su -X -> rotY = 180° punta Est/+X
    // verso il portellone aperto; centrato in (-74, -20) con ampio passaggio attorno a Vetrina e Banco).
    const std::string jetPath = findFirstExisting({
        "models/jet/jet.obj",
        "models/jet.obj"
    });
    if (!jetPath.empty()) {
        const glm::vec3 hangarJetPos(-74.0f, 0.05f, -20.0f);
        const std::size_t jetId = loadObjSlotOnGround(
            scene, textures, jetPath,
            hangarJetPos, glm::vec3(0.0f, 180.0f, 0.0f),
            21.0f, "Jet Hangar (OBJ)");
        if (jetId != kInvalid) {
            scene.object(jetId).collidable = false;
            // Collider sagomati: fusoliera centrale + fascia ali basse (lascia libero l'ingresso Hangar).
            addGroundBoxCollider(collisions, hangarJetPos,
                                 glm::vec3(19.6f, 3.8f, 3.0f), "Jet Hangar (Fusoliera)");
            addGroundBoxCollider(collisions, hangarJetPos + glm::vec3(-0.6f, 0.0f, 0.0f),
                                 glm::vec3(4.2f, 2.1f, 18.0f), "Jet Hangar (Ali)");
        }
    }

    // Slot 6: Elicottero EC135 sulla piazzola Eliporto dedicata (Est, ~19.5m).
    // Nel file chopper.obj il muso punta verso -Z e la coda verso +Z.
    const std::string heliPath = findFirstExisting({
        "models/elicottero/chopper.obj",
        "models/elicottero/elicottero.obj",
        "models/elicottero.obj"
    });
    if (!heliPath.empty()) {
        const glm::vec3 heliPos(68.0f, 0.0f, -6.0f);
        const std::size_t heliId = loadObjSlotOnGround(
            scene, textures, heliPath,
            heliPos, glm::vec3(0.0f, 55.0f, 0.0f),
            19.5f, "Elicottero EC135 (OBJ)");
        if (heliId != kInvalid) {
            scene.object(heliId).collidable = false;
            // Collider compatti per cabina/pattini e trave di coda (esclude il rotore alto a ~5.5m).
            addGroundBoxCollider(collisions, glm::vec3(67.0f, 0.0f, -6.7f),
                                 glm::vec3(5.2f, 3.8f, 5.2f), "Elicottero EC135 (Cabina)");
            addGroundBoxCollider(collisions, glm::vec3(71.5f, 0.0f, -3.5f),
                                 glm::vec3(4.2f, 3.2f, 3.8f), "Elicottero EC135 (Coda)");
        }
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
            camera.position = glm::vec3(44.0f, eyeHeight, 8.0f);
            camera.target   = glm::vec3(68.0f, 11.5f, -34.0f);
            break;
        case 0: // Ingresso Grande Terminal (stato iniziale della visita)
        default:
            camera.position = glm::vec3(0.0f, eyeHeight, 37.5f);
            camera.target   = glm::vec3(0.0f, eyeHeight + 0.4f, 10.0f);
            break;
    }
}

void AirportBuilder::updateAnimations(Scene& scene, float dt) {
    for (std::size_t i = 0; i < scene.objectCount(); ++i) {
        Object& obj = scene.object(i);
        if (obj.name == "Radar Torre ATC") {
            obj.rotation.y = std::fmod(obj.rotation.y + 52.0f * dt, 360.0f);
            obj.updateModelMatrix();
            break;
        }
    }
}
