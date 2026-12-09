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
#include <vector>

namespace {

// Limite prudenziale per evitare blocchi/freeze in Debug su file OBJ enormi (> 50 MB).
constexpr std::uintmax_t kMaxSafeObjBytes = 50ull * 1024ull * 1024ull;

struct ObjPlacement {
    glm::vec3 pos;
    float rotY = 0.0f;
    float span = 1.0f;
    bool collidable = true;
    bool excludeFromAutoFit = false;
    std::string customName; // se vuoto usa "<baseName> <indice> (OBJ)"
};

// Carica un modello OBJ UNA sola volta in GPU e lo replica su tutte le posizioni richieste.
std::vector<std::size_t> spawnObjInstances(Scene& scene, TextureLibrary& textures,
                                           const std::string& path,
                                           const std::string& baseName,
                                           const std::vector<ObjPlacement>& placements) {
    std::vector<std::size_t> ids;
    if (path.empty() || placements.empty() || !std::filesystem::exists(path)) return ids;

    constexpr std::size_t kInvalid = static_cast<std::size_t>(-1);
    const auto makeName = [&](std::size_t idx) {
        return placements[idx].customName.empty()
            ? (baseName + " " + std::to_string(idx + 1) + " (OBJ)")
            : placements[idx].customName;
    };

    const std::size_t baseId = AirportBuilder::loadObjSlotOnGround(
        scene, textures, path, placements[0].pos,
        glm::vec3(0.0f, placements[0].rotY, 0.0f), placements[0].span, makeName(0));
    if (baseId == kInvalid) return ids;

    auto configure = [&](std::size_t id, std::size_t idx) {
        Object& obj = scene.object(id);
        obj.name = makeName(idx);
        obj.collidable = placements[idx].collidable;
        obj.colliderPerPart = false;
        obj.selectable = true;
        obj.excludeFromAutoFit = placements[idx].excludeFromAutoFit;
    };
    configure(baseId, 0);
    ids.push_back(baseId);

    for (std::size_t i = 1; i < placements.size(); ++i) {
        const std::size_t copyId = scene.duplicateObject(baseId);
        configure(copyId, i);
        AirportBuilder::placeObjectOnGround(
            scene, copyId, placements[i].pos,
            glm::vec3(0.0f, placements[i].rotY, 0.0f),
            placements[i].span * 0.5f);
        ids.push_back(copyId);
    }
    return ids;
}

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

// Helper compatto per aggiungere parti sullo stesso Object senza ripetere scene, id e geometrie.
struct PartBuilder {
    Scene& scene;
    std::size_t objId;
    const AirportGeometries& g;

    Instance& box(const std::string& name, const glm::vec3& pos, const glm::vec3& size,
                  const glm::vec3& diff, float spec = 0.25f, float shin = 24.0f,
                  bool col = true, const glm::vec3& rot = glm::vec3(0.0f)) const {
        return addBoxPart(scene, objId, g.cube, name, pos, size, diff, glm::vec3(spec), shin, nullptr, glm::vec2(1.0f), col, rot);
    }
    Instance& texBox(const std::string& name, const glm::vec3& pos, const glm::vec3& size,
                     std::shared_ptr<Texture2D> tex, const glm::vec2& uv,
                     const glm::vec3& fallbackDiff = glm::vec3(1.0f),
                     float spec = 0.22f, float shin = 24.0f, bool col = true,
                     const glm::vec3& rot = glm::vec3(0.0f)) const {
        return addBoxPart(scene, objId, g.cube, name, pos, size, tex ? glm::vec3(1.0f) : fallbackDiff,
                          glm::vec3(spec), shin, std::move(tex), uv, col, rot);
    }
    Instance& tintedTexBox(const std::string& name, const glm::vec3& pos, const glm::vec3& size,
                           std::shared_ptr<Texture2D> tex, const glm::vec2& uv,
                           const glm::vec3& tint, const glm::vec3& fallbackDiff,
                           float spec = 0.22f, float shin = 24.0f, bool col = true,
                           const glm::vec3& rot = glm::vec3(0.0f)) const {
        return addBoxPart(scene, objId, g.cube, name, pos, size, tex ? tint : fallbackDiff,
                          glm::vec3(spec), shin, std::move(tex), uv, col, rot);
    }
    Instance& shape(std::size_t geom, const std::string& name, const glm::vec3& pos,
                    const glm::vec3& scale, const glm::vec3& diff,
                    float spec = 0.45f, float shin = 32.0f, bool col = true,
                    const glm::vec3& rot = glm::vec3(0.0f),
                    std::shared_ptr<Texture2D> tex = nullptr,
                    const glm::vec2& uv = glm::vec2(1.0f)) const {
        return addShapePart(scene, objId, geom, name, pos, rot, scale, diff, glm::vec3(spec), shin, std::move(tex), uv, col);
    }
    Instance& lamp(const std::string& name, const glm::vec3& pos, const glm::vec3& size,
                   const glm::vec3& color = glm::vec3(1.0f, 0.97f, 0.90f)) const {
        Instance& inst = addBoxPart(scene, objId, g.cube, name, pos, size, color, glm::vec3(0.0f), 1.0f, nullptr, glm::vec2(1.0f), false);
        inst.material.lighting = false;
        return inst;
    }
};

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
void addStandMarkings(const PartBuilder& b, const std::string& label, const glm::vec3& c, float w, float d) {
    const glm::vec3 yellow(0.95f, 0.76f, 0.12f), red(0.85f, 0.20f, 0.16f);
    const float y = 0.012f;
    b.box(label + " Linea Guida", {c.x, y, c.z - 2.0f},     {0.34f, 0.02f, d + 6.0f}, yellow, 0.15f, 16, false);
    b.box(label + " Barra Stop",  {c.x, y, c.z + d * 0.38f},{4.8f,  0.02f, 0.38f},    yellow, 0.15f, 16, false);
    b.box(label + " Bordo Ovest", {c.x - w * 0.5f, y, c.z}, {0.22f, 0.02f, d},        red,    0.12f, 16, false);
    b.box(label + " Bordo Est",   {c.x + w * 0.5f, y, c.z}, {0.22f, 0.02f, d},        red,    0.12f, 16, false);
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
        obj.collidable = false; obj.selectable = false; obj.excludeFromAutoFit = true;
        PartBuilder b{scene, id, g};
        b.shape(g.plane, "Erba", {0, -0.06f, -30}, {760, 1, 660},
                grassTex ? glm::vec3(1.0f) : glm::vec3(0.30f, 0.52f, 0.24f), 0.05f, 8, false, {}, grassTex, {76, 66}).selectable = false;
    }

    // Grande Piazzale Apron asfaltato (184m x 124m: X in [-92, +92], Z in [-78, +46]).
    {
        const std::size_t id = scene.addObject("Piazzale Apron");
        Object& obj = scene.object(id);
        obj.collidable = false; obj.selectable = false; obj.excludeFromAutoFit = true;
        PartBuilder b{scene, id, g};

        b.shape(g.plane, "Asfalto Piazzale", {0, 0, -16}, {184, 1, 124},
                apronTex ? glm::vec3(1.0f) : glm::vec3(0.24f, 0.25f, 0.27f), 0.14f, 18, false, {}, apronTex, {32, 22}).selectable = false;

        const glm::vec3 yellow(0.95f, 0.76f, 0.12f), whitePaint(0.94f, 0.95f, 0.96f);
        b.box("Taxiway Principale Est-Ovest", {  0, 0.012f, -52},   {168, 0.02f, 0.42f}, yellow, 0.15f, 16, false);
        b.box("Raccordo Pista Ovest",         {-40, 0.015f, -71},   {0.42f, 0.02f, 38},  yellow, 0.15f, 16, false);
        b.box("Raccordo Pista Est",           { 40, 0.015f, -71},   {0.42f, 0.02f, 38},  yellow, 0.15f, 16, false);
        b.box("Linea Guida Hangar",           {-50, 0.012f, -19},   {22, 0.02f, 0.36f},  yellow, 0.15f, 16, false);
        b.box("Linea Sicurezza Terminal",     {  0, 0.012f,  16.5f},{84, 0.02f, 0.32f},  whitePaint, 0.15f, 16, false);

        // 3 Grandi Stand in scala reale davanti ai 3 Gate del Terminal (spaziatura 34m!).
        addStandMarkings(b, "Stand Gate A1", {-34, 0, -6}, 30, 34);
        addStandMarkings(b, "Stand Gate A2", {  0, 0, -7}, 30, 34);
        addStandMarkings(b, "Stand Gate A3", { 34, 0, -6}, 30, 34);

        // Piazzola Eliporto dedicata sul lato Est (X = +68, Z = -6) 24m x 24m con 'H' bianca.
        const glm::vec3 hc(68.0f, 0.012f, -6.0f);
        b.box("Eliporto Bordo Nord",  hc + glm::vec3(  0, 0, -12),    {24.4f, 0.02f, 0.44f}, yellow, 0.15f, 16, false);
        b.box("Eliporto Bordo Sud",   hc + glm::vec3(  0, 0,  12),    {24.4f, 0.02f, 0.44f}, yellow, 0.15f, 16, false);
        b.box("Eliporto Bordo Ovest", hc + glm::vec3(-12, 0,   0),    {0.44f, 0.02f, 24.4f}, yellow, 0.15f, 16, false);
        b.box("Eliporto Bordo Est",   hc + glm::vec3( 12, 0,   0),    {0.44f, 0.02f, 24.4f}, yellow, 0.15f, 16, false);
        b.box("Eliporto H Sinistra",  hc + glm::vec3(-2.8f, 0.002f, 0),{0.95f, 0.02f, 10.2f}, whitePaint, 0.15f, 16, false);
        b.box("Eliporto H Destra",    hc + glm::vec3( 2.8f, 0.002f, 0),{0.95f, 0.02f, 10.2f}, whitePaint, 0.15f, 16, false);
        b.box("Eliporto H Traversa",  hc + glm::vec3( 0.0f, 0.002f, 0),{6.4f,  0.02f, 0.95f}, whitePaint, 0.15f, 16, false);
    }

    // Circuito Pista a rettangolo smussato (anello simmetrico a larghezza uniforme 24m):
    //   Lato Sud (Z=-90) rullaggio, Lato Nord (Z=-130) decollo, curve semicircolari a X=+-148.
    {
        const std::size_t id = scene.addObject("Pista Decollo");
        Object& obj = scene.object(id);
        obj.collidable = false; obj.selectable = false; obj.excludeFromAutoFit = true;
        PartBuilder b{scene, id, g};

        const glm::vec3 runwayWhite(0.94f, 0.95f, 0.96f), taxiYellow(0.95f, 0.76f, 0.12f);
        constexpr float kHalfLen = 148.0f, kWidth = 24.0f, kSouthZ = -90.0f, kNorthZ = -130.0f;
        constexpr float kLoopZ = 0.5f * (kSouthZ + kNorthZ), kRadius = 0.5f * (kSouthZ - kNorthZ);

        b.shape(g.plane, "Pista Asfalto Nord", {0, 0.010f, kNorthZ}, {kWidth, 1, kHalfLen * 2},
                runwayTex ? glm::vec3(1.0f) : glm::vec3(0.20f, 0.20f, 0.22f), 0.16f, 20, false, {0, 90, 0}, runwayTex, {1, 18}).selectable = false;
        b.shape(g.plane, "Corsia Rullaggio Sud", {0, 0.005f, kSouthZ}, {kHalfLen * 2, 1, kWidth},
                apronTex ? glm::vec3(1.0f) : glm::vec3(0.24f, 0.25f, 0.27f), 0.14f, 18, false, {}, apronTex, {48, 4}).selectable = false;
        b.box("Linea Guida Corsia Sud", {0, 0.016f, kSouthZ}, {kHalfLen * 2, 0.02f, 0.42f}, taxiYellow, 0.15f, 16, false);

        // Curve semicircolari lisce (12 segmenti da 15° per lato, larghezza uniforme 24m).
        constexpr int kSteps = 12;
        constexpr float kStepDeg = 180.0f / kSteps;
        for (int side = 0; side < 2; ++side) {
            const float cx = (side == 0 ? 1.0f : -1.0f) * kHalfLen;
            for (int k = 0; k < kSteps; ++k) {
                const float midDeg = (side == 0) ? (90.0f - (k + 0.5f) * kStepDeg) : (90.0f + (k + 0.5f) * kStepDeg);
                const float rad = glm::radians(midDeg);
                const float px = cx + std::cos(rad) * kRadius, pz = kLoopZ + std::sin(rad) * kRadius;
                const float segTan = 2.0f * (kRadius + kWidth * 0.5f) * std::tan(glm::radians(kStepDeg * 0.5f)) + 0.8f;
                const float yellowLen = 2.0f * kRadius * std::tan(glm::radians(kStepDeg * 0.5f)) + 0.45f;
                b.shape(g.plane, "Curva Pista", {px, 0.004f + (k % 2) * 0.0008f, pz}, {kWidth, 1, segTan},
                        apronTex ? glm::vec3(1.0f) : glm::vec3(0.24f, 0.25f, 0.27f), 0.14f, 18, false, {0, -midDeg, 0}, apronTex, {4, 1.4f}).selectable = false;
                b.box("Linea Guida Curva", {px, 0.017f, pz}, {0.42f, 0.02f, yellowLen}, taxiYellow, 0.15f, 16, false, {0, -midDeg, 0});
            }
        }

        // Segnaletica pista Nord (soglie, zone touchdown, luci bordo pista).
        for (float tx : { -136.0f, 136.0f })
            for (int k = -3; k <= 3; ++k) if (k != 0)
                b.box("Soglia Pista", {tx, 0.022f, kNorthZ + k * 2.9f}, {14.0f, 0.02f, 1.35f}, runwayWhite, 0.12f, 16, false);
        for (float ax : { -88.0f, 88.0f }) {
            b.box("Zona Touchdown Sud",  {ax, 0.022f, kNorthZ + 5.2f}, {18.0f, 0.02f, 2.6f}, runwayWhite, 0.12f, 16, false);
            b.box("Zona Touchdown Nord", {ax, 0.022f, kNorthZ - 5.2f}, {18.0f, 0.02f, 2.6f}, runwayWhite, 0.12f, 16, false);
        }
        for (int x = -140; x <= 140; x += 28) {
            b.shape(g.sphere, "Luce Pista Sud",  {static_cast<float>(x), 0.40f, kNorthZ + 12.4f}, glm::vec3(0.30f), {1.0f, 0.94f, 0.68f}, 1.0f, 96, false);
            b.shape(g.sphere, "Luce Pista Nord", {static_cast<float>(x), 0.40f, kNorthZ - 12.4f}, glm::vec3(0.30f), {1.0f, 0.94f, 0.68f}, 1.0f, 96, false);
        }
    }
}

// =============================================================================
// 2. GRANDE TERMINAL PASSEGGERI (64m x 18m x 8.0m, 3 GATE + INGRESSO SUD)
// =============================================================================
void buildTerminal(Scene& scene, const AirportGeometries& g,
                   std::shared_ptr<Texture2D> floorTex,
                   std::shared_ptr<Texture2D> wallTex,
                   std::shared_ptr<Texture2D> westWallTex,
                   std::shared_ptr<Texture2D> hazardTex,
                   std::shared_ptr<Texture2D> departuresTex,
                   std::shared_ptr<Texture2D> carpetTex,
                   std::shared_ptr<Texture2D> marbleTex,
                   std::shared_ptr<Texture2D> entranceSignTex) {
    const std::size_t id = scene.addObject("Terminal Passeggeri");
    Object& obj = scene.object(id);
    obj.collidable = true; obj.colliderPerPart = true;
    PartBuilder b{scene, id, g};

    const glm::vec3 darkSteel(0.22f, 0.27f, 0.34f), glassBlue(0.45f, 0.72f, 0.88f), signBlue(0.08f, 0.36f, 0.72f);
    const glm::vec3 wallFb(0.86f, 0.87f, 0.89f);

    // Pavimento, parete Sud aperta al centro (Ingresso Principale), pareti Ovest/Est.
    b.texBox("Pavimento Terminal", {0, 0.025f, 33}, {64, 0.05f, 18}, floorTex, {16, 5}, {0.80f, 0.82f, 0.85f}, 0.35f, 48, false);
    b.texBox("Parete Sud Ovest",   {-17.6f, 4, 42}, {28.8f, 8, 0.55f}, wallTex, {5.4f, 2.5f}, wallFb, 0.20f, 20, true);
    b.texBox("Parete Sud Est",     { 17.6f, 4, 42}, {28.8f, 8, 0.55f}, wallTex, {5.4f, 2.5f}, wallFb, 0.20f, 20, true);
    for (float sx : { -17.6f, 17.6f })
        b.box("Vetrata Facciata Sud", {sx, 4.3f, 42.32f}, {22.0f, 3.6f, 0.08f}, glassBlue, 0.95f, 128, false);

    // Portale Ingresso Principale + ante scorrevoli + Pensilina Sud con 4 colonne, LED e Insegna.
    b.box("Architrave Ingresso Principale", { 0.0f, 6.2f, 42}, {6.6f, 3.6f, 0.68f}, darkSteel, 0.55f, 64, false);
    b.box("Stipite Sx Ingresso Principale", {-3.2f, 2.2f, 42}, {0.28f, 4.4f, 0.72f}, darkSteel, 0.65f, 72, true);
    b.box("Stipite Dx Ingresso Principale", { 3.2f, 2.2f, 42}, {0.28f, 4.4f, 0.72f}, darkSteel, 0.65f, 72, true);
    for (float dx : { -4.45f, 4.45f })
        b.box("Anta Vetro Ingresso", {dx, 2.1f, 42.38f}, {2.2f, 4.0f, 0.08f}, glassBlue, 0.95f, 140, false);
    b.box("Pensilina Ingresso Sud", {0, 4.85f, 45.8f}, {16.8f, 0.44f, 7.6f}, darkSteel, 0.55f, 64, false);
    for (float cx : { -7.4f, -3.9f, 3.9f, 7.4f })
        b.shape(g.cylinder, "Colonna Pensilina Ingresso", {cx, 2.38f, 49.0f}, {0.20f, 2.38f, 0.20f}, {0.76f, 0.79f, 0.84f}, 0.85f, 96, true);
    for (float lx : { -4.2f, 0.0f, 4.2f })
        b.lamp("LED Pensilina Ingresso", {lx, 4.61f, 45.8f}, {2.6f, 0.05f, 0.45f});
    b.box("Cornice Insegna Ingresso", {0, 5.15f, 49.64f}, {12.4f, 2.05f, 0.14f}, darkSteel, 0.50f, 56, false);
    b.texBox("Insegna Ingresso Aeroporto", {0, 5.15f, 49.73f}, {12.0f, 1.85f, 0.04f}, entranceSignTex, {1, 1}, signBlue, 0.25f, 32, false).material.lighting = false;

    b.texBox("Parete Ovest", {-32, 4, 33}, {0.55f, 8, 18}, westWallTex, {7.0f, 3.0f}, {0.68f, 0.52f, 0.36f}, 0.18f, 20, true);
    b.texBox("Parete Est",   { 32, 4, 33}, {0.55f, 8, 18}, wallTex,     {4.5f, 2.5f}, wallFb,                 0.20f, 20, true);

    // Parete Nord lato Piazzale (Z = +24) con 3 ampi Gate aperti (A1=-22, A2=0, A3=+22).
    struct WallSeg { const char* name; float xMin, xMax; };
    const WallSeg northSegments[] = {
        { "Parete Nord Estrema Ovest", -32.0f, -25.2f }, { "Parete Nord Tra A1 e A2", -18.8f, -3.2f },
        { "Parete Nord Tra A2 e A3",     3.2f,  18.8f }, { "Parete Nord Estrema Est",  25.2f, 32.0f }
    };
    for (const WallSeg& seg : northSegments) {
        const float w = seg.xMax - seg.xMin, cx = 0.5f * (seg.xMin + seg.xMax);
        b.texBox(seg.name, {cx, 4, 24}, {w, 8, 0.55f}, wallTex, {w * 0.28f, 2.5f}, wallFb, 0.22f, 24, true);
        b.box(std::string("Vetrata ") + seg.name, {cx, 4, 23.68f}, {w - 1.2f, 4.4f, 0.08f}, glassBlue, 0.95f, 128, false);
    }

    const std::pair<const char*, float> gates[3] = { {"Gate A1", -22.0f}, {"Gate A2", 0.0f}, {"Gate A3", 22.0f} };
    for (const auto& [gn, gx] : gates) {
        const std::string s(gn);
        b.box("Architrave " + s,      {gx, 6.2f, 24},     {6.6f, 3.6f, 0.68f}, darkSteel, 0.55f, 64, false);
        b.box("Insegna " + s,         {gx, 5.15f, 24.38f},{4.0f, 0.78f, 0.10f}, signBlue, 0.75f, 80, false);
        b.box("Insegna Esterna " + s, {gx, 5.15f, 23.62f},{4.0f, 0.78f, 0.10f}, signBlue, 0.75f, 80, false);
        b.box("Stipite Sx " + s,      {gx - 3.2f, 2.2f, 24}, {0.28f, 4.4f, 0.72f}, darkSteel, 0.65f, 72, true);
        b.box("Stipite Dx " + s,      {gx + 3.2f, 2.2f, 24}, {0.28f, 4.4f, 0.72f}, darkSteel, 0.65f, 72, true);
        b.texBox("Soglia " + s,       {gx, 0.035f, 24}, {6.1f, 0.03f, 0.70f}, hazardTex, {6, 0.6f}, {0.95f, 0.76f, 0.12f}, 0.15f, 16, false);
    }

    // 8 Colonne portanti interne + 2 Tabelloni Partenze + Tetto/Pensilina + Travi/Plafoniere + Tappeto guida.
    const glm::vec2 colPos[8] = { {-22,31}, {-11,31}, {11,31}, {22,31}, {-16.5f,37.5f}, {-5.5f,37.5f}, {5.5f,37.5f}, {16.5f,37.5f} };
    for (int c = 0; c < 8; ++c)
        b.shape(g.cylinder, "Colonna Terminal " + std::to_string(c + 1), {colPos[c].x, 4, colPos[c].y}, {0.50f, 4, 0.50f},
                marbleTex ? glm::vec3(0.95f, 0.96f, 0.98f) : glm::vec3(0.76f, 0.79f, 0.84f), 0.60f, 64, true, {}, marbleTex, {2, 3});

    const float boardX[2] = { -11.0f, 11.0f };
    for (int i = 0; i < 2; ++i) {
        b.box("Cornice Tabellone Voli " + std::to_string(i + 1), {boardX[i], 3.45f, 24.34f}, {5.6f, 2.7f, 0.12f}, darkSteel, 0.50f, 48, false);
        b.texBox("Display Partenze " + std::to_string(i + 1),    {boardX[i], 3.45f, 24.42f}, {5.3f, 2.45f, 0.04f}, departuresTex, {1, 1}, {0.10f, 0.20f, 0.40f}, 0.35f, 64, false);
    }

    b.box("Tetto e Pensilina Terminal", {0, 8.25f, 31.8f},  {66.5f, 0.55f, 22.0f}, {0.30f, 0.35f, 0.42f}, 0.35f, 32, false);
    b.box("Insegna Blu Terminal",       {0, 8.42f, 20.82f}, {66.5f, 0.85f, 0.24f}, signBlue, 0.65f, 80, false);
    for (int x = -28; x <= 28; x += 8) {
        b.box("Trave Soffitto Terminal", {static_cast<float>(x), 7.72f, 33}, {0.36f, 0.52f, 17.6f}, darkSteel, 0.55f, 64, false);
        for (float lz : { 28.5f, 37.5f })
            b.lamp("Plafoniera Terminal", {static_cast<float>(x), 7.42f, lz}, {0.45f, 0.10f, 3.6f}, {1.0f, 0.98f, 0.92f});
    }
    b.texBox("Corsia Guida Terminal", {0, 0.055f, 33.4f}, {3.4f, 0.015f, 16.8f}, carpetTex, {2, 9.5f}, {0.12f, 0.28f, 0.54f}, 0.12f, 14, false);

    scene.centerObjectPivot(id);
}

// =============================================================================
// 2b. ARREDI INTERNI TERMINAL (BANCHI GATE, VARCHI SICUREZZA, CAFFE', VALIGIE)
// =============================================================================
void buildGateDesk(Scene& scene, const AirportGeometries& g,
                   std::shared_ptr<Texture2D> marbleTex,
                   const std::string& name, const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true; obj.colliderPerPart = false;
    PartBuilder b{scene, id, g};

    const glm::vec3 steel(0.68f, 0.72f, 0.76f);
    b.box("Corpo Podio Gate", {0, 0.56f, 0}, {1.8f, 1.12f, 0.85f}, {0.09f, 0.26f, 0.52f}, 0.28f, 28);
    b.texBox("Piano Podio Gate", {0, 1.15f, 0}, {1.92f, 0.08f, 0.96f}, marbleTex, {2, 1}, {0.92f, 0.94f, 0.96f}, 0.75f, 88);
    b.shape(g.cylinder, "Supporto Monitor Gate", {-0.35f, 1.28f, -0.08f}, {0.045f, 0.14f, 0.045f}, {0.20f, 0.22f, 0.25f}, 0.80f, 96);
    b.box("Monitor Imbarco",    {-0.35f, 1.48f, -0.08f}, {0.56f, 0.38f, 0.06f}, {0.10f, 0.52f, 0.78f}, 0.90f, 128);
    b.box("Schermo Vetro Gate", { 0.35f, 1.45f,  0.22f}, {0.78f, 0.52f, 0.04f}, {0.62f, 0.84f, 0.96f}, 0.95f, 140);
    for (float sx : { -1.45f, 1.45f }) {
        b.shape(g.cylinder, "Base Colonnina", {sx, 0.04f, 0.95f}, {0.20f, 0.04f, 0.20f}, steel, 0.85f, 96);
        b.shape(g.cylinder, "Asta Colonnina", {sx, 0.52f, 0.95f}, {0.035f, 0.48f, 0.035f}, steel, 0.90f, 110);
    }
    b.box("Nastro Tendinastro", {0, 0.88f, 0.95f}, {2.85f, 0.06f, 0.03f}, {0.82f, 0.14f, 0.16f}, 0.20f, 18);

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);
}

void buildSecurityGate(Scene& scene, const AirportGeometries& g,
                       std::shared_ptr<Texture2D> hazardTex,
                       const std::string& name, const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true; obj.colliderPerPart = true; // Montanti e scanner collidibili; arco percorribile!
    PartBuilder b{scene, id, g};

    const glm::vec3 archGrey(0.78f, 0.81f, 0.85f), darkSteel(0.20f, 0.24f, 0.30f);
    b.box("Montante Metal Detector Sx", {-0.82f, 1.20f, 0}, {0.22f, 2.40f, 0.65f}, archGrey, 0.45f, 42, true);
    b.box("Montante Metal Detector Dx", { 0.82f, 1.20f, 0}, {0.22f, 2.40f, 0.65f}, archGrey, 0.45f, 42, true);
    b.box("Architrave Metal Detector",  { 0.0f,  2.52f, 0}, {1.88f, 0.28f, 0.68f}, darkSteel, 0.65f, 64, false);
    b.box("LED Stato Varco",            { 0.0f,  2.52f, 0.36f}, {0.45f, 0.10f, 0.04f}, {0.18f, 0.90f, 0.32f}, 0.80f, 80, false);
    b.box("Nastro Scanner Bagagli",     { 1.85f, 0.42f, 0}, {0.95f, 0.84f, 2.8f}, darkSteel, 0.35f, 32, true);
    b.box("Tunnel Raggi X",             { 1.85f, 1.22f, 0}, {1.05f, 0.85f, 1.25f}, archGrey, 0.55f, 56, true);
    b.texBox("Bordo Sicurezza Scanner", { 1.85f, 0.84f, 0.66f}, {0.98f, 0.14f, 0.06f}, hazardTex, {3, 0.5f}, {0.95f, 0.76f, 0.12f}, 0.15f, 16, false);

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);
}

void buildAirportCafe(Scene& scene, const AirportGeometries& g,
                      std::shared_ptr<Texture2D> woodTex,
                      std::shared_ptr<Texture2D> marbleTex,
                      std::shared_ptr<Texture2D> cafeMenuTex,
                      const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject("Caffe' Terminal");
    Object& obj = scene.object(id);
    obj.collidable = true; obj.colliderPerPart = false;
    PartBuilder b{scene, id, g};

    const glm::vec3 woodFb(0.54f, 0.34f, 0.18f), marbleFb(0.94f, 0.93f, 0.90f);
    const glm::vec3 darkSteel(0.18f, 0.21f, 0.25f), chrome(0.84f, 0.86f, 0.90f);

    b.texBox("Bancone Legno Caffe'", {0, 0.55f, 0},     {5.4f, 1.10f, 1.15f}, woodTex,   {3.0f, 1}, woodFb,   0.22f, 22);
    b.texBox("Piano Marmo Caffe'",   {0, 1.14f, 0.05f}, {5.6f, 0.09f, 1.32f}, marbleTex, {3.5f, 1}, marbleFb, 0.80f, 96);
    b.box("Vetrina Pasticceria",     {-1.35f, 1.52f,  0.08f}, {1.8f, 0.68f, 0.78f}, {0.68f, 0.88f, 0.96f}, 1.0f, 140);
    b.box("Macchina Caffe' Cromata", { 1.35f, 1.48f, -0.10f}, {0.95f, 0.62f, 0.55f}, chrome, 1.0f, 128);
    // Retro-bancone e lavagna menu fissati a filo sulla parete Ovest (zero fluttuazione).
    b.texBox("Mobile Retro-Bar",     {0, 0.48f, -2.18f}, {5.2f, 0.96f, 0.64f}, woodTex,   {3.0f, 1},    woodFb,   0.22f, 22);
    b.texBox("Piano Retro-Bar",      {0, 0.99f, -2.16f}, {5.3f, 0.07f, 0.70f}, marbleTex, {3.2f, 0.8f}, marbleFb, 0.75f, 88);
    b.box("Cornice Menu Caffe'",     {0, 2.70f, -2.47f}, {4.05f, 2.28f, 0.08f}, darkSteel, 0.45f, 48);
    b.texBox("Display Menu Caffe'",  {0, 2.70f, -2.41f}, {3.84f, 2.16f, 0.04f}, cafeMenuTex, {1, 1}, darkSteel, 0.25f, 32);
    for (int s = -1; s <= 1; ++s) {
        const float sx = s * 1.55f;
        b.shape(g.cylinder, "Base Sgabello",   {sx, 0.03f, 1.12f}, {0.22f, 0.03f, 0.22f}, chrome, 0.90f, 110);
        b.shape(g.cylinder, "Gamba Sgabello",  {sx, 0.36f, 1.12f}, {0.055f, 0.36f, 0.055f}, chrome, 0.90f, 110);
        b.shape(g.cylinder, "Seduta Sgabello", {sx, 0.74f, 1.12f}, {0.24f, 0.06f, 0.24f}, {0.76f, 0.20f, 0.18f}, 0.45f, 40);
    }

    obj.setTRS(worldPos, {0, rotY, 0});
    scene.centerObjectPivot(id);
}

void buildLuggageCluster(Scene& scene, const AirportGeometries& g,
                         const std::string& name, const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true; obj.colliderPerPart = false;
    PartBuilder b{scene, id, g};

    b.box("Trolley Grande",  {-0.35f, 0.44f, 0},     {0.55f, 0.82f, 0.32f}, {0.14f, 0.34f, 0.68f}, 0.70f, 64);
    b.box("Maniglia Trolley",{-0.35f, 1.02f, 0},     {0.28f, 0.34f, 0.05f}, {0.70f, 0.74f, 0.78f}, 0.90f, 96);
    b.box("Valigia Cabina",  { 0.32f, 0.32f, 0.14f}, {0.44f, 0.60f, 0.26f}, {0.84f, 0.22f, 0.18f}, 0.65f, 56, true, {0, -22, 0});

    obj.setTRS(worldPos, {0, rotY, 0});
    scene.centerObjectPivot(id);
}

// =============================================================================
// 3. OGGETTO COMPOSTO: BANCO CHECK-IN (TRASFORMAZIONE COMUNE + MATERIALI DIVERSI)
// =============================================================================
void buildCheckInDesk(Scene& scene, const AirportGeometries& g,
                      std::shared_ptr<Texture2D> hazardTex,
                      std::shared_ptr<Texture2D> marbleTex,
                      const std::string& name, const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true; obj.colliderPerPart = false;
    PartBuilder b{scene, id, g};

    b.box("Corpo Banco",        { 0.0f,  0.55f,  0.0f},  {3.6f, 1.1f, 1.1f},   {0.14f, 0.24f, 0.38f}, 0.20f, 18);
    b.texBox("Piano Superiore", { 0.0f,  1.14f,  0.05f}, {3.75f, 0.08f, 1.25f}, marbleTex, {2.8f, 1}, {0.92f, 0.93f, 0.95f}, 0.75f, 96);
    b.texBox("Nastro Bagagli",  { 2.35f, 0.18f,  0.0f},  {1.1f, 0.36f, 1.0f},  hazardTex, {2.0f, 1}, {0.9f, 0.7f, 0.1f}, 0.15f, 16);
    b.shape(g.cylinder, "Supporto Monitor", {-0.6f, 1.32f, -0.15f}, {0.05f, 0.16f, 0.05f}, {0.20f, 0.22f, 0.25f}, 0.80f, 96);
    b.box("Monitor Check-in",   {-0.6f,  1.56f, -0.15f}, {0.68f, 0.42f, 0.06f}, {0.12f, 0.55f, 0.78f}, 0.90f, 128);
    b.box("Divisorio Vetro",    { 0.95f, 1.48f,  0.38f}, {1.3f, 0.62f, 0.04f},  {0.65f, 0.85f, 0.96f}, 0.95f, 140);

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);
}

// =============================================================================
// 4. OGGETTO COMPOSTO: PANCHINA ATTESA TERMINAL
// =============================================================================
void buildWaitingBench(Scene& scene, const AirportGeometries& g,
                       std::shared_ptr<Texture2D> fabricTex,
                       const std::string& name, const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true; obj.colliderPerPart = false;
    PartBuilder b{scene, id, g};

    const glm::vec3 steel(0.62f, 0.66f, 0.70f), seatBlue(0.14f, 0.32f, 0.58f);
    b.box("Telaio Acciaio", { 0.0f,  0.36f, 0}, {3.2f, 0.08f, 0.12f}, steel, 0.85f, 96);
    b.box("Gamba Sinistra", {-1.32f, 0.20f, 0}, {0.08f, 0.40f, 0.58f}, steel, 0.85f, 96);
    b.box("Gamba Destra",   { 1.32f, 0.20f, 0}, {0.08f, 0.40f, 0.58f}, steel, 0.85f, 96);
    for (int i = 0; i < 4; ++i) {
        const float ox = -1.17f + i * 0.78f;
        b.texBox("Seduta " + std::to_string(i + 1),    {ox, 0.46f,  0.04f}, {0.68f, 0.10f, 0.54f}, fabricTex, {1, 1}, seatBlue, 0.22f, 22);
        b.texBox("Schienale " + std::to_string(i + 1), {ox, 0.78f, -0.22f}, {0.68f, 0.56f, 0.09f}, fabricTex, {1, 1}, seatBlue, 0.22f, 22);
    }

    obj.setTRS(worldPos, {0, rotY, 0});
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
    obj.collidable = true; obj.colliderPerPart = true;
    PartBuilder b{scene, id, g};

    const glm::vec3 steelBeam(0.24f, 0.29f, 0.36f), doorBlue(0.20f, 0.34f, 0.52f), wallFb(0.58f, 0.64f, 0.70f);
    b.texBox("Pavimento Cemento Hangar", {-72, 0.025f, -17}, {32, 0.05f, 30}, hangarFloorTex, {9, 9}, {0.58f, 0.60f, 0.62f}, 0.28f, 32, false);
    b.texBox("Parete Fondo Hangar",      {-88, 6.25f,  -17}, {0.55f, 12.5f, 30.5f}, corrugatedTex, {8, 3}, wallFb, 0.45f, 42, true);
    b.texBox("Parete Nord Hangar",       {-72, 6.25f,  -32}, {32.5f, 12.5f, 0.55f}, corrugatedTex, {8, 3}, wallFb, 0.45f, 42, true);
    b.texBox("Parete Sud Hangar",        {-72, 6.25f,   -2}, {32.5f, 12.5f, 0.55f}, corrugatedTex, {8, 3}, wallFb, 0.45f, 42, true);

    // Portelloni scorrevoli a Est (varco centrale aperto di 20m) + fasce sicurezza giallo/nere.
    for (float pz : { -29.5f, -4.5f }) {
        const std::string side = (pz < -17.0f) ? "Nord" : "Sud";
        b.tintedTexBox("Portellone " + side + " Hangar",      {-56, 5.1f, pz},    {0.50f, 10.2f, 5.0f}, corrugatedTex, {1.8f, 2.5f}, doorBlue, doorBlue, 0.55f, 56, true);
        b.texBox("Bordo Sicurezza Portellone " + side,        {-55.70f, 0.5f, pz},{0.08f, 1.0f, 4.95f}, hazardTex, {5, 1}, {0.95f, 0.75f, 0.1f}, 0.15f, 16, false);
    }

    b.box("Architrave Hangar", {-56, 11.35f, -17}, {0.80f, 2.3f, 30.8f}, steelBeam, 0.60f, 64, false);
    b.box("Copertura Hangar",  {-72, 12.75f, -17}, {33.4f, 0.45f, 31.4f}, {0.32f, 0.37f, 0.44f}, 0.45f, 40, false);
    for (int k = 0; k < 5; ++k) {
        const float bx = -84.0f + k * 6.0f;
        b.box("Capriata " + std::to_string(k + 1), {bx, 11.95f, -17}, {0.42f, 0.75f, 29.5f}, steelBeam, 0.65f, 72, false);
        for (float lz : { -24.0f, -10.0f })
            b.lamp("Faro Soffitto Hangar", {bx, 11.42f, lz}, {0.65f, 0.16f, 2.2f}, {0.96f, 0.98f, 1.0f});
    }

    scene.centerObjectPivot(id);
}

// =============================================================================
// 5b. ATTREZZATURE INTERNE HANGAR (SCAFFALI, GENERATORE GPU)
// =============================================================================
void buildIndustrialRack(Scene& scene, const AirportGeometries& g,
                         std::shared_ptr<Texture2D> woodTex,
                         const std::string& name, const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true; obj.colliderPerPart = false;
    PartBuilder b{scene, id, g};

    for (float mx : { -2.3f, 2.3f })
        for (float mz : { -0.52f, 0.52f })
            b.box("Montante Scaffale", {mx, 1.85f, mz}, {0.10f, 3.70f, 0.10f}, {0.24f, 0.28f, 0.34f}, 0.70f, 64);

    const float shelfY[4] = { 0.45f, 1.35f, 2.25f, 3.15f };
    for (int s = 0; s < 4; ++s)
        b.box("Ripiano " + std::to_string(s + 1), {0, shelfY[s], 0}, {4.7f, 0.08f, 1.10f}, {0.86f, 0.42f, 0.10f}, 0.45f, 40);

    b.box("Cassa Ricambi Blu",      {-1.35f, 0.78f, 0}, {1.1f,  0.58f, 0.80f}, {0.14f, 0.36f, 0.68f}, 0.45f, 36);
    b.box("Cassa Ricambi Grigia",   { 0.25f, 0.74f, 0}, {1.2f,  0.50f, 0.78f}, {0.56f, 0.60f, 0.64f}, 0.65f, 56);
    b.shape(g.cylinder, "Tanica Olio Gialla", {1.65f, 0.82f, 0}, {0.28f, 0.34f, 0.28f}, {0.94f, 0.74f, 0.10f}, 0.75f, 48);
    b.box("Cassetta Rossa Ripiano", {-1.10f, 1.66f, 0}, {0.95f, 0.52f, 0.72f}, {0.82f, 0.16f, 0.16f}, 0.80f, 64);
    b.tintedTexBox("Scatola Legno Ricambi", {0.85f, 1.70f, 0}, {1.35f, 0.62f, 0.82f}, woodTex, {1.5f, 1}, {0.92f, 0.88f, 0.82f}, {0.68f, 0.52f, 0.32f}, 0.15f, 14);
    b.shape(g.cylinder, "Cilindro Idraulico Acciaio", {-0.45f, 2.53f, 0}, {0.24f, 0.85f, 0.24f}, {0.78f, 0.82f, 0.86f}, 0.95f, 110, true, {0, 0, 90});
    b.box("Cassa Alta Sicurezza",   { 1.25f, 2.60f, 0}, {1.1f,  0.62f, 0.78f}, {0.18f, 0.48f, 0.32f}, 0.35f, 28);

    obj.setTRS(worldPos, {0, rotY, 0});
    scene.centerObjectPivot(id);
}

void buildGroundPowerUnit(Scene& scene, const AirportGeometries& g,
                          std::shared_ptr<Texture2D> hazardTex,
                          const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject("Generatore GPU Hangar");
    Object& obj = scene.object(id);
    obj.collidable = true; obj.colliderPerPart = false;
    PartBuilder b{scene, id, g};

    const glm::vec3 darkSteel(0.18f, 0.20f, 0.24f);
    b.box("Carrozzeria GPU",       { 0.0f,  0.85f, 0.0f},  {2.4f, 1.15f, 1.35f}, {0.95f, 0.72f, 0.10f}, 0.65f, 56);
    b.texBox("Fascia Sicurezza GPU",{ 0.0f, 0.36f, 0.69f}, {2.35f, 0.22f, 0.04f}, hazardTex, {4, 0.5f}, darkSteel, 0.15f, 16);
    b.box("Quadro Comandi GPU",    { 1.22f, 0.92f, 0.0f},  {0.06f, 0.55f, 0.85f}, darkSteel, 0.75f, 80);
    b.shape(g.cylinder, "Scarico GPU", {-0.85f, 1.68f, -0.35f}, {0.07f, 0.32f, 0.07f}, {0.62f, 0.65f, 0.68f}, 0.90f, 110);
    for (float wx : { -0.82f, 0.82f })
        for (float wz : { -0.68f, 0.68f })
            b.shape(g.cylinder, "Ruota GPU", {wx, 0.26f, wz}, {0.26f, 0.11f, 0.26f}, {0.10f, 0.10f, 0.12f}, 0.15f, 14, true, {90, 0, 0});

    obj.setTRS(worldPos, {0, rotY, 0});
    scene.centerObjectPivot(id);
}

// =============================================================================
// 6. VETRINA SPECULARE NELL'HANGAR (CONFRONTO FLAT/GOURAUD/PHONG & BLINN-PHONG)
// =============================================================================
void buildSpecularShowcase(Scene& scene, const AirportGeometries& g,
                           std::shared_ptr<Texture2D> hazardTex, const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject("Vetrina Turbina Speculare");
    Object& obj = scene.object(id);
    obj.collidable = true; obj.colliderPerPart = false;
    PartBuilder b{scene, id, g};

    b.texBox("Basamento Sicurezza", {0, 0.22f, 0}, {2.4f, 0.44f, 2.4f}, hazardTex, {3, 0.6f}, {0.9f, 0.72f, 0.1f}, 0.15f, 14);
    b.shape(g.cylinder, "Colonna Supporto", {0, 0.85f, 0}, {0.48f, 0.45f, 0.48f}, {0.24f, 0.27f, 0.32f}, 0.55f, 32);
    b.shape(g.sphere,   "Cupola Turbina (Confronto Shading)", {0, 2.05f, 0}, glm::vec3(0.95f), {0.16f, 0.46f, 0.78f}, 1.0f, 32);
    b.shape(g.torus,    "Anello Turbina Acciaio", {0, 2.05f, 0}, {1.18f, 0.85f, 1.18f}, {0.76f, 0.80f, 0.85f}, 1.0f, 64, true, {68, 20, 0});
    addShapePart(scene, id, g.torus, "Anello Rame Sensore", {0, 1.32f, 0}, {0, 0, 0}, {0.72f, 0.45f, 0.72f},
                 {0.84f, 0.56f, 0.20f}, {1.0f, 0.88f, 0.62f}, 48.0f);

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);
}

// =============================================================================
// 7. BANCO MANUTENZIONE HANGAR (OGGETTO COMPOSTO)
// =============================================================================
void buildMaintenanceBench(Scene& scene, const AirportGeometries& g,
                           std::shared_ptr<Texture2D> woodTex, const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject("Banco Manutenzione");
    Object& obj = scene.object(id);
    obj.collidable = true; obj.colliderPerPart = false;
    PartBuilder b{scene, id, g};

    b.texBox("Piano Legno", {0, 0.96f, 0}, {3.6f, 0.12f, 1.15f}, woodTex, {2.5f, 1}, {0.62f, 0.42f, 0.22f}, 0.22f, 20);
    for (float lx : { -1.65f, 1.65f })
        for (float lz : { -0.46f, 0.46f })
            b.box("Gamba Banco", {lx, 0.45f, lz}, {0.10f, 0.90f, 0.10f}, {0.30f, 0.34f, 0.38f}, 0.65f, 64);
    b.box("Cassettiera Attrezzi", {-0.75f, 0.42f, 0}, {1.1f, 0.84f, 0.86f}, {0.78f, 0.14f, 0.14f}, 0.85f, 64);
    b.shape(g.cylinder, "Fusto Lubrificante", {2.45f, 0.56f, 0}, {0.38f, 0.56f, 0.38f}, {0.92f, 0.72f, 0.10f}, 0.75f, 48);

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
    obj.collidable = true; obj.colliderPerPart = true; // Solo il basamento a terra blocca la camminata!
    PartBuilder b{scene, id, g};

    const glm::vec3 concrete(0.88f, 0.90f, 0.93f), darkSteel(0.18f, 0.22f, 0.28f);
    const glm::vec3 midSteel(0.34f, 0.40f, 0.48f), accentBlue(0.08f, 0.36f, 0.72f);
    const glm::vec3 glassCab(0.12f, 0.34f, 0.56f), beaconRed(0.95f, 0.14f, 0.12f);

    // A. Basamento tecnico a 2 livelli + ingresso vetrato lato Piazzale (-X).
    b.texBox("Basamento Inferiore ATC", {0, 1.8f, 0},  {11.0f, 3.6f, 11.0f}, wallTex, {3.5f, 1.2f}, concrete, 0.22f, 24, true);
    b.box("Fascia Blu Basamento",       {0, 3.65f, 0}, {11.3f, 0.35f, 11.3f}, accentBlue, 0.65f, 72, false);
    b.box("Ingresso Vetrato ATC",       {-5.55f, 1.45f, 0}, {0.12f, 2.7f, 4.4f}, glassCab, 0.95f, 128, false);
    b.box("Pensilina Ingresso ATC",     {-6.45f, 3.05f, 0}, {2.2f, 0.22f, 5.2f}, darkSteel, 0.70f, 72, false);
    b.tintedTexBox("Podio Tecnico ATC", {0, 5.1f, 0}, {7.6f, 2.6f, 7.6f}, corrugatedTex, {3, 1}, {0.84f, 0.88f, 0.92f}, midSteel, 0.45f, 48, false);

    // B. Fusto con 4 costolature, ascensore panoramico vetrato e anelli strutturali.
    b.texBox("Fusto Centrale ATC", {0, 14.4f, 0}, {4.2f, 16.2f, 4.2f}, wallTex, {1.6f, 5.5f}, concrete, 0.28f, 28, false);
    for (int sx : {-1, 1})
        for (int sz : {-1, 1})
            b.box("Costolatura Acciaio", {sx * 2.15f, 14.4f, sz * 2.15f}, {0.58f, 16.4f, 0.58f}, darkSteel, 0.75f, 84, false);
    b.box("Vano Ascensore Vetrato", {-2.22f, 14.4f, 0}, {0.32f, 15.2f, 1.9f}, glassCab, 1.0f, 140, false);
    for (float ry : { 9.5f, 14.5f, 19.5f })
        b.box("Anello Strutturale Fusto", {0, ry, 0}, {4.9f, 0.35f, 4.9f}, midSteel, 0.65f, 64, false);

    // C. Collo, ballatoio, 4 puntoni diagonali e ringhiera perimetrale.
    b.shape(g.cylinder, "Collo Inferiore Cabina", {0, 22.8f,  0}, {3.6f, 0.65f, 3.6f}, midSteel, 0.65f, 64, false);
    b.shape(g.cylinder, "Piattaforma Ballatoio",  {0, 23.75f, 0}, {5.6f, 0.42f, 5.6f}, darkSteel, 0.75f, 80, false);
    for (float deg : { 0.0f, 90.0f, 180.0f, 270.0f }) {
        const float r = glm::radians(deg);
        b.box("Puntone Cabina", {std::cos(r) * 3.2f, 22.0f, std::sin(r) * 3.2f}, {0.42f, 4.2f, 0.42f},
              darkSteel, 0.72f, 80, false, {std::sin(r) * -32.0f, 0, std::cos(r) * 32.0f});
    }
    b.shape(g.torus, "Corrimano Ballatoio", {0, 25.05f, 0}, {5.45f, 0.35f, 5.45f}, {0.76f, 0.80f, 0.85f}, 0.90f, 96, false);
    for (int p = 0; p < 12; ++p) {
        const float a = glm::radians(p * 30.0f);
        b.shape(g.cylinder, "Montante Ringhiera", {std::cos(a) * 5.42f, 24.55f, std::sin(a) * 5.42f}, {0.06f, 0.55f, 0.06f}, darkSteel, 0.70f, 64, false);
    }

    // D. Cabina panoramica 360° + 8 montanti + tetto doppio + radome + antenna con faro rosso.
    b.shape(g.cylinder, "Console Interna ATC",    {0, 24.85f, 0}, {3.1f, 0.65f, 3.1f}, {0.22f, 0.25f, 0.30f}, 0.45f, 32, false);
    b.shape(g.cylinder, "Vetrata Panoramica ATC", {0, 26.05f, 0}, {4.35f, 1.95f, 4.35f}, glassCab, 1.0f, 140, false);
    for (int m = 0; m < 8; ++m) {
        const float a = glm::radians(m * 45.0f + 22.5f);
        b.box("Montante Cabina ATC", {std::cos(a) * 4.42f, 26.05f, std::sin(a) * 4.42f}, {0.24f, 3.95f, 0.24f}, darkSteel, 0.80f, 96, false);
    }
    b.shape(g.cylinder, "Cornice Tetto ATC",    {0, 28.25f, 0}, {5.85f, 0.32f, 5.85f}, accentBlue, 0.75f, 80, false);
    b.shape(g.cylinder, "Tetto Superiore ATC",  {0, 28.75f, 0}, {5.25f, 0.28f, 5.25f}, concrete, 0.40f, 36, false);
    b.shape(g.sphere,   "Cupola Radome",        {-3.4f, 29.8f, -2.0f}, glm::vec3(1.05f), {0.96f, 0.97f, 0.99f}, 0.90f, 64, false);
    b.shape(g.cylinder, "Palo Antenna ATC",     { 3.5f, 31.2f,  2.2f}, {0.10f, 2.2f, 0.10f}, {0.85f, 0.87f, 0.90f}, 0.85f, 96, false);
    b.shape(g.sphere,   "Faro Segnalazione Rosso", {3.5f, 33.55f, 2.2f}, glm::vec3(0.32f), beaconRed, 0.95f, 80, false);

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);

    // F. Oggetto separato per l'antenna radar rotante centrata sul tetto.
    const std::size_t radarId = scene.addObject("Radar Torre ATC");
    Object& radarObj = scene.object(radarId);
    radarObj.collidable = false;
    PartBuilder rb{scene, radarId, g};
    rb.shape(g.cylinder, "Base Rotante Radar", {0, 1.15f, 0}, {0.32f, 1.15f, 0.32f}, darkSteel, 0.80f, 80, false);
    rb.box("Barra Scanner Radar", {0, 2.55f,  0.0f},  {4.1f, 0.60f, 0.30f}, {0.94f, 0.95f, 0.97f}, 0.85f, 72, false);
    rb.box("Banda Arancio Radar", {0, 2.55f,  0.17f}, {3.9f, 0.20f, 0.06f}, {0.96f, 0.38f, 0.06f}, 0.60f, 48, false);
    rb.box("Contrappeso Radar",   {0, 2.35f, -0.42f}, {1.0f, 0.32f, 0.50f}, darkSteel, 0.75f, 64, false);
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
                         std::shared_ptr<Texture2D> hazardTex,
                         std::shared_ptr<Texture2D> apronTex,
                         std::shared_ptr<Texture2D> pavingTex,
                         std::shared_ptr<Texture2D> corrugatedTex,
                         std::shared_ptr<Texture2D> hangarFlrTex) {
    // 1. Anello montuoso continuo a 360° (28 montagne OBJ caricate 1 volta in GPU e duplicate).
    {
        const std::vector<ObjPlacement> mountains = {
            // Nord (9)
            { {-255,-0.1f,-242},  15, 145, false, true }, { {-195,-0.1f,-252},  72, 152, false, true },
            { {-130,-0.1f,-258}, 128, 158, false, true }, { { -65,-0.1f,-262}, 190, 162, false, true },
            { {   0,-0.1f,-265}, 255, 165, false, true }, { {  65,-0.1f,-262}, 312, 162, false, true },
            { { 130,-0.1f,-258},  44, 158, false, true }, { { 195,-0.1f,-252}, 108, 152, false, true },
            { { 255,-0.1f,-242}, 175, 145, false, true },
            // Ovest (6)
            { {-260,-0.1f,-175},  38, 145, false, true }, { {-256,-0.1f,-108}, 112, 148, false, true },
            { {-258,-0.1f, -40}, 188, 150, false, true }, { {-256,-0.1f,  28}, 262, 148, false, true },
            { {-254,-0.1f,  96}, 325, 142, false, true }, { {-242,-0.1f, 162},  55, 138, false, true },
            // Est (6)
            { { 260,-0.1f,-175}, 295, 145, false, true }, { { 256,-0.1f,-108}, 215, 148, false, true },
            { { 258,-0.1f, -40}, 140, 150, false, true }, { { 256,-0.1f,  28},  68, 148, false, true },
            { { 254,-0.1f,  96}, 350, 142, false, true }, { { 242,-0.1f, 162}, 248, 138, false, true },
            // Sud (7)
            { {-185,-0.1f, 190},  85, 138, false, true }, { {-122,-0.1f, 196}, 150, 142, false, true },
            { { -60,-0.1f, 200}, 218, 145, false, true }, { {   0,-0.1f, 202}, 284, 146, false, true },
            { {  60,-0.1f, 200},  24, 145, false, true }, { { 122,-0.1f, 196},  98, 142, false, true },
            { { 185,-0.1f, 190}, 168, 138, false, true }
        };
        const std::string mountainPath = std::filesystem::exists("models/montagna/montagna.obj")
            ? "models/montagna/montagna.obj" : "models/montagne/montagna.obj";
        spawnObjInstances(scene, textures, mountainPath, "Montagna Orizzonte", mountains);
    }

    // 2. Boschetti e filari di alberi 3D OBJ (3 specie, caricate 1 volta per specie + hitbox tronco).
    {
        struct TreeSpec { float x, z, scale; int sp; }; // 0=Oak, 1=Apple, 2=Pine
        const TreeSpec trees[] = {
            // Ovest
            {-104,-44,1.25f,2}, {-114,-38,1.15f,0}, {-134,-36,1.40f,2}, {-105,-24,1.30f,1},
            {-118,-18,1.35f,2}, {-134,-26,1.20f,0}, {-104, -4,1.20f,0}, {-116,  4,1.25f,1},
            {-130, -2,1.45f,2}, {-106, 16,1.30f,2}, {-120, 22,1.15f,0}, {-138, 18,1.35f,1},
            {-104, 36,1.20f,1}, {-118, 40,1.40f,2}, {-146,-10,1.50f,2}, {-152, 32,1.35f,0}, {-156,-36,1.45f,1},
            // Est
            { 106,-66,1.40f,2}, { 118,-58,1.25f,0}, { 132,-68,1.45f,2}, { 105,-44,1.25f,1},
            { 116,-34,1.35f,2}, { 134,-40,1.20f,0}, { 106,-18,1.30f,0}, { 120,-12,1.25f,1},
            { 136,-16,1.45f,2}, { 107,  4,1.35f,2}, { 118, 12,1.20f,0}, { 134,  8,1.30f,1},
            { 106, 26,1.25f,1}, { 122, 32,1.40f,2}, { 140, 28,1.30f,0}, { 108, 42,1.30f,0},
            { 152,-26,1.50f,2}, { 156, 14,1.40f,2},
            // Nord oltre pista
            {-168,-154,1.50f,2}, {-146,-160,1.35f,0}, {-124,-152,1.40f,1}, {-102,-162,1.55f,2},
            { -80,-154,1.30f,0}, { -56,-160,1.45f,2}, { -32,-152,1.35f,1}, {  -8,-162,1.50f,2},
            {  18,-154,1.30f,0}, {  42,-160,1.45f,2}, {  66,-152,1.35f,1}, {  90,-162,1.50f,2},
            { 114,-154,1.35f,0}, { 138,-160,1.45f,1}, { 164,-156,1.55f,2}, { -90,-172,1.60f,2},
            { -20,-172,1.50f,0}, {  54,-172,1.60f,2}, { 126,-171,1.50f,2},
            // Sud attorno al viale d'accesso
            { -82, 50.5f,1.15f,0}, { -56, 50.5f,1.15f,1}, { -34.5f,50.5f,1.15f,0}, {  34.5f,50.5f,1.15f,0},
            {  56, 50.5f,1.15f,1}, {  82, 50.5f,1.20f,0}, { -96, 76,1.35f,2}, { -64, 75,1.25f,1},
            { -34, 78,1.35f,2},    {  -4, 76,1.25f,0},    {  28, 78,1.35f,2}, {  62, 75,1.25f,1},
            {  96, 76,1.40f,2},    { -48, 94,1.45f,2},    {  48, 94,1.45f,2}
        };
        const char* speciesPaths[3]  = { "models/alberi/AlberoOAK.obj", "models/alberi/RedDeliciousApple.obj", "models/alberi/pine.obj" };
        const char* speciesLabels[3] = { "Quercia Paesaggio", "Albero Melo Paesaggio", "Pino Paesaggio" };
        const float speciesHeight[3] = { 10.5f, 10.2f, 12.8f };

        std::vector<ObjPlacement> bySpecies[3];
        int idx = 0;
        for (const TreeSpec& t : trees) {
            ++idx;
            const int sp = std::clamp(t.sp, 0, 2);
            bySpecies[sp].push_back({ { t.x, 0.0f, t.z }, static_cast<float>((idx * 73) % 360),
                                      speciesHeight[sp] * t.scale, false, true, "" });
            const float halfW = 0.675f * t.scale;
            collisions.addStaticBox({ t.x - halfW, 0.0f, t.z - halfW },
                                    { t.x + halfW, 4.5f, t.z + halfW },
                                    std::string(speciesLabels[sp]) + " (Tronco)");
        }
        for (int sp = 0; sp < 3; ++sp) {
            const auto ids = spawnObjInstances(scene, textures, speciesPaths[sp], speciesLabels[sp], bySpecies[sp]);
            for (std::size_t id : ids) {
                for (Instance& part : scene.object(id).instances) {
                    part.material.specularColor = glm::vec3(0.08f);
                    part.material.shininess = 10.0f;
                }
            }
        }
    }

    // 3. Strada di accesso abbellita, Piazzale Pedonale, Drop-Off, Lampioni, Aiuole e Totem (Sud).
    {
        const std::size_t id = scene.addObject("Viale e Piazzale Ingresso Aeroporto");
        Object& obj = scene.object(id);
        obj.collidable = true; obj.colliderPerPart = true; obj.excludeFromAutoFit = true;
        PartBuilder b{scene, id, g};

        const glm::vec3 lineWhite(0.95f, 0.96f, 0.97f), curbGrey(0.76f, 0.78f, 0.80f), poleSteel(0.24f, 0.28f, 0.34f);

        // Piazzale pedonale in granito + corsia Drop-Off + carreggiata principale + segnaletica + marciapiedi.
        b.texBox("Piazzale Pedonale Ingresso", {0, 0.035f, 46.25f}, {60, 0.07f, 8.5f}, pavingTex, {18, 2.8f}, curbGrey, 0.18f, 18, false);
        b.box("Cordolo Piazzale Ingresso",     {0, 0.06f,  50.55f}, {60.2f, 0.12f, 0.24f}, curbGrey, 0.16f, 16, false);
        b.tintedTexBox("Corsia Drop-Off Aeroporto", {0, 0.016f, 53.05f}, {58, 0.03f, 5.2f}, apronTex, {12, 1.2f}, {0.86f, 0.88f, 0.90f}, {0.20f, 0.21f, 0.23f}, 0.10f, 14, false);
        b.box("Linea Gialla Drop-Off",         {0, 0.042f, 50.95f}, {54, 0.016f, 0.20f}, {0.94f, 0.74f, 0.12f}, 0.12f, 16, false);
        b.tintedTexBox("Carreggiata Asfalto",  {0, 0.015f, 61.5f}, {320, 0.03f, 12}, apronTex, {52, 2}, {0.76f, 0.78f, 0.80f}, {0.18f, 0.19f, 0.21f}, 0.10f, 14, false);
        b.box("Linea Bordo Nord Strada",       {0, 0.042f, 55.9f}, {316, 0.016f, 0.22f}, lineWhite, 0.12f, 16, false);
        b.box("Linea Bordo Sud Strada",        {0, 0.042f, 67.1f}, {316, 0.016f, 0.22f}, lineWhite, 0.12f, 16, false);
        for (int x = -148; x <= 148; x += 10) if (x < -6 || x > 6)
            b.box("Linea Stradale", {static_cast<float>(x), 0.042f, 61.5f}, {5.0f, 0.016f, 0.26f}, lineWhite, 0.12f, 16, false);
        for (int s = -3; s <= 3; ++s) {
            const float sx = static_cast<float>(s) * 0.92f;
            b.box("Striscia Pedonale Drop-Off", {sx, 0.043f, 53.1f}, {0.46f, 0.016f, 3.6f}, lineWhite, 0.15f, 18, false);
            b.box("Striscia Pedonale Strada",   {sx, 0.043f, 61.5f}, {0.46f, 0.016f, 9.6f}, lineWhite, 0.15f, 18, false);
        }
        b.texBox("Marciapiede Sud Strada",        {  0.0f, 0.045f, 68.7f}, {320, 0.09f, 2.4f}, pavingTex, {80, 1}, curbGrey, 0.16f, 16, false);
        b.texBox("Marciapiede Nord Ovest Strada", {-94.5f, 0.045f, 54.3f}, {131, 0.09f, 2.4f}, pavingTex, {34, 1}, curbGrey, 0.16f, 16, false);
        b.texBox("Marciapiede Nord Est Strada",   { 94.5f, 0.045f, 54.3f}, {131, 0.09f, 2.4f}, pavingTex, {34, 1}, curbGrey, 0.16f, 16, false);

        // Lampioni stradali moderni, dissuasori, aiuole architettoniche e totem stradale.
        auto addStreetLamp = [&](float lx, float lz, float dirZ) {
            b.shape(g.cylinder, "Palo Lampione Viale", {lx, 3.4f, lz}, {0.11f, 3.4f, 0.11f}, poleSteel, 0.70f, 64, true);
            b.box("Braccio Lampione Viale", {lx, 6.75f, lz + dirZ * 1.1f}, {0.14f, 0.12f, 2.2f}, poleSteel, 0.65f, 64, false);
            b.lamp("Testa LED Lampione",    {lx, 6.66f, lz + dirZ * 2.0f}, {0.45f, 0.08f, 0.75f}, {1.0f, 0.96f, 0.84f});
        };
        for (float lx : { -112.0f, -84.0f, -56.0f, -31.0f, 31.0f, 56.0f, 84.0f, 112.0f }) addStreetLamp(lx, 54.2f, +1.0f);
        for (float lx : { -112.0f, -84.0f, -56.0f, -28.0f, -10.0f, 10.0f, 28.0f, 56.0f, 84.0f, 112.0f }) addStreetLamp(lx, 68.8f, -1.0f);
        for (float bx : { -16.0f, -13.0f, -10.0f, -7.0f, -5.0f, 5.0f, 7.0f, 10.0f, 13.0f, 16.0f })
            b.shape(g.cylinder, "Dissuasore Ingresso", {bx, 0.45f, 50.15f}, {0.11f, 0.45f, 0.11f}, {0.72f, 0.76f, 0.80f}, 0.90f, 110, true);
        for (float px : { -13.0f, 13.0f }) {
            b.tintedTexBox("Vasca Aiuola Ingresso", {px, 0.30f, 45.2f}, {5.2f, 0.60f, 2.2f}, pavingTex, {3, 0.6f}, curbGrey, curbGrey, 0.22f, 20, true);
            b.box("Terra Aiuola Ingresso",          {px, 0.56f, 45.2f}, {4.8f, 0.12f, 1.8f}, {0.24f, 0.18f, 0.12f}, 0.05f, 8, false);
            for (float ox : { -1.55f, 0.0f, 1.55f })
                b.shape(g.sphere, "Cespuglio Aiuola Ingresso", {px + ox, 0.96f, 45.2f}, {0.68f, 0.52f, 0.62f}, {0.16f, 0.42f, 0.18f}, 0.12f, 12, false);
        }
        b.box("Totem Stradale Aeroporto", {22.5f, 2.65f, 49.4f},  {1.55f, 5.3f, 0.48f}, {0.08f, 0.28f, 0.58f}, 0.65f, 72, true);
        b.lamp("Fascia Luminosa Totem",   {22.5f, 4.55f, 49.66f}, {1.30f, 0.55f, 0.04f}, {0.98f, 0.86f, 0.34f});
    }

    // 3b. Navetta Aeroporto e Taxi parcheggiati nella corsia Drop-Off.
    {
        const std::size_t busId = scene.addObject("Navetta Aeroporto");
        Object& bus = scene.object(busId);
        bus.collidable = true; bus.colliderPerPart = false; bus.excludeFromAutoFit = true;
        PartBuilder bb{scene, busId, g};
        bb.box("Carrozzeria Navetta", {0, 1.55f, 0},    {8.6f, 2.35f, 2.45f}, {0.95f, 0.96f, 0.98f}, 0.75f, 72);
        bb.box("Fascia Blu Navetta",  {0, 0.85f, 0},    {8.64f, 0.55f, 2.49f},{0.08f, 0.34f, 0.72f}, 0.65f, 64);
        bb.box("Finestrini Navetta",  {0.2f, 1.92f, 0}, {8.1f, 0.92f, 2.50f}, {0.12f, 0.24f, 0.36f}, 0.95f, 128);
        for (float wx : { -2.65f, 2.65f })
            for (float wz : { -1.20f, 1.20f })
                bb.shape(g.cylinder, "Ruota Navetta", {wx, 0.45f, wz}, {0.45f, 0.16f, 0.45f}, {0.10f, 0.10f, 0.12f}, 0.15f, 14, true, {90, 0, 0});
        bus.setTRS({-12.5f, 0, 53.0f});
        scene.centerObjectPivot(busId);

        const std::size_t taxiId = scene.addObject("Taxi Aeroporto");
        Object& taxi = scene.object(taxiId);
        taxi.collidable = true; taxi.colliderPerPart = false; taxi.excludeFromAutoFit = true;
        PartBuilder tb{scene, taxiId, g};
        tb.box("Scocca Taxi",        { 0.0f,  0.68f, 0}, {4.5f, 0.72f, 1.88f}, {0.96f, 0.96f, 0.94f}, 0.80f, 84);
        tb.box("Abitacolo Taxi",     {-0.20f, 1.24f, 0}, {2.35f, 0.56f, 1.66f},{0.14f, 0.26f, 0.38f}, 0.95f, 128);
        tb.box("Insegna Tetto Taxi", {-0.15f, 1.62f, 0}, {0.32f, 0.20f, 0.68f},{0.98f, 0.80f, 0.10f}, 0.50f, 48);
        for (float wx : { -1.35f, 1.35f })
            for (float wz : { -0.92f, 0.92f })
                tb.shape(g.cylinder, "Ruota Taxi", {wx, 0.32f, wz}, {0.32f, 0.12f, 0.32f}, {0.10f, 0.10f, 0.12f}, 0.15f, 14, true, {90, 0, 0});
        taxi.setTRS({11.5f, 0, 53.0f});
        scene.centerObjectPivot(taxiId);
    }

    // 4. Deposito Carburante Avio (3 Serbatoi 3D OBJ + Stazione Pompe migliorata + platea).
    {
        const std::size_t id = scene.addObject("Stazione Pompe Carburante");
        Object& obj = scene.object(id);
        obj.collidable = true; obj.colliderPerPart = true; obj.excludeFromAutoFit = true;
        PartBuilder b{scene, id, g};

        const glm::vec3 darkSteel(0.20f, 0.24f, 0.30f), pipeSilver(0.76f, 0.80f, 0.84f);
        const float px = -122.5f, pz = -50.0f;

        b.texBox("Platea Contenimento Serbatoi", {px, 0.07f, -63.5f},  {36, 0.14f, 18}, hangarFlrTex, {8, 4}, {0.58f, 0.60f, 0.62f}, 0.20f, 24, false);
        b.texBox("Bordo Sicurezza Platea",       {px, 0.16f, -54.55f}, {36, 0.18f, 0.24f}, hazardTex, {18, 0.5f}, {0.95f, 0.76f, 0.12f}, 0.15f, 16, false);
        b.texBox("Piazzola Stazione Pompe",      {px, 0.05f, pz},      {17.5f, 0.10f, 10.5f}, pavingTex, {6, 3.5f}, {0.68f, 0.70f, 0.72f}, 0.18f, 18, false);

        b.box("Basamento Stazione Pompe",        {px, 0.18f, pz}, {12.2f, 0.26f, 7.6f}, {0.56f, 0.58f, 0.60f}, 0.18f, 18, false);
        b.texBox("Corpo Stazione Pompe",         {px, 2.55f, pz}, {11.6f, 4.5f, 7.0f}, wallTex, {3.5f, 1.4f}, {0.84f, 0.86f, 0.88f}, 0.24f, 28, true);
        b.box("Zoccolo Stazione Pompe",          {px, 0.75f, pz}, {11.72f, 0.90f, 7.12f}, darkSteel, 0.35f, 32, false);
        for (float cx : { px - 5.82f, px + 5.82f })
            for (float cz : { pz - 3.52f, pz + 3.52f })
                b.box("Pilastro Stazione Pompe", {cx, 2.60f, cz}, {0.32f, 4.7f, 0.32f}, darkSteel, 0.60f, 56, false);
        b.tintedTexBox("Tetto Stazione Pompe",       {px, 4.98f, pz}, {13.2f, 0.36f, 8.4f}, corrugatedTex, {4, 2.5f}, {0.82f, 0.85f, 0.88f}, darkSteel, 0.55f, 48, false);
        b.box("Fascia Tetto Stazione Pompe",         {px, 5.18f, pz}, {13.3f, 0.16f, 8.5f}, {0.08f, 0.34f, 0.68f}, 0.65f, 64, false);
        b.tintedTexBox("Unita' HVAC Stazione Pompe", {px - 2.6f, 5.72f, pz - 0.6f}, {2.8f, 1.1f, 1.9f}, corrugatedTex, {1.5f, 1}, {0.75f, 0.78f, 0.82f}, pipeSilver, 0.55f, 48, false);
        b.shape(g.cylinder, "Camino Sfiato Pompe",   {px + 3.2f, 6.15f, pz - 1.2f}, {0.28f, 1.05f, 0.28f}, pipeSilver, 0.85f, 96, false);
        b.box("Porta Industriale Pompe", {px + 5.83f, 1.50f, pz}, {0.12f, 2.45f, 2.1f}, {0.30f, 0.36f, 0.44f}, 0.65f, 64, false);
        b.box("Pensilina Porta Pompe",   {px + 6.45f, 2.90f, pz}, {1.35f, 0.14f, 2.8f}, darkSteel, 0.60f, 56, false);
        b.lamp("Luce Ingresso Pompe",    {px + 6.20f, 2.80f, pz}, {0.24f, 0.08f, 0.90f}, {1.0f, 0.96f, 0.86f});
        for (float wx : { px - 2.6f, px + 2.6f }) {
            b.box("Cornice Finestra Pompe", {wx, 2.85f, pz + 3.53f}, {2.85f, 1.55f, 0.10f}, darkSteel, 0.55f, 56, false);
            b.box("Vetro Finestra Pompe",   {wx, 2.85f, pz + 3.58f}, {2.55f, 1.28f, 0.04f}, {0.16f, 0.36f, 0.56f}, 0.95f, 128, false);
        }
        b.texBox("Fascia Sicurezza Deposito", {px, 0.72f, pz + 3.60f}, {11.4f, 0.45f, 0.06f}, hazardTex, {8, 0.5f}, {0.95f, 0.76f, 0.12f}, 0.15f, 16, false);
        b.box("Cassetta Antincendio Pompe",   {px + 5.86f, 1.65f, pz + 2.15f}, {0.22f, 0.85f, 0.65f}, {0.84f, 0.14f, 0.14f}, 0.75f, 64, false);

        // 3 Istanze del modello 3D OBJ Serbatoio Carburante (caricato 1 volta + hitbox attiva).
        spawnObjInstances(scene, textures, "models/serbatoio/serbatoio.obj", "Serbatoio Carburante", {
            { { -133.5f, 0.14f, -63.5f }, 90.0f, 14.5f, true, true },
            { { -122.5f, 0.14f, -63.5f }, 90.0f, 14.5f, true, true },
            { { -111.5f, 0.14f, -63.5f }, 90.0f, 14.5f, true, true }
        });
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
    obj.collidable = true; obj.colliderPerPart = true;
    PartBuilder b{scene, id, g};

    b.box("Plinto Cemento", {0, 0.40f, 0}, {1.1f, 0.80f, 1.1f}, {0.55f, 0.57f, 0.60f}, 0.15f, 14);
    b.shape(g.cylinder, "Palo Metallico", {0, 6.4f, 0}, {0.18f, 6.0f, 0.18f}, {0.70f, 0.74f, 0.78f}, 0.85f, 96);
    b.box("Traversa Proiettori", { 0.0f,  12.3f, 0.40f}, {2.8f, 0.22f, 0.95f}, {0.24f, 0.28f, 0.34f}, 0.70f, 64);
    b.box("Proiettore Sinistro", {-0.92f, 12.2f, 0.85f}, {0.72f, 0.46f, 0.22f}, {0.95f, 0.98f, 1.0f}, 1.0f, 128);
    b.box("Proiettore Destro",   { 0.92f, 12.2f, 0.85f}, {0.72f, 0.46f, 0.22f}, {0.95f, 0.98f, 1.0f}, 1.0f, 128);

    obj.setTRS(worldPos, {0, rotY, 0});
    scene.centerObjectPivot(id);
}

void buildWindsock(Scene& scene, const AirportGeometries& g, const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject("Manica a Vento");
    Object& obj = scene.object(id);
    obj.collidable = true; obj.colliderPerPart = true;
    PartBuilder b{scene, id, g};

    b.shape(g.cylinder, "Base", {0, 0.22f, 0}, {0.50f, 0.22f, 0.50f}, {0.55f, 0.57f, 0.60f}, 0.15f, 16);
    b.shape(g.cylinder, "Asta", {0, 3.6f,  0}, {0.08f, 3.4f,  0.08f}, {0.88f, 0.90f, 0.92f}, 0.75f, 80);
    b.shape(g.cone, "Manica Arancione", {1.45f, 6.8f, 0}, {0.48f, 1.55f, 0.48f}, {0.98f, 0.42f, 0.06f}, 0.25f, 20, true, {0, 0, -82});

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);
}

void buildFlagpole(Scene& scene, const AirportGeometries& g,
                   std::shared_ptr<Texture2D> flagTex, const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject("Bandiera Aeroporto");
    Object& obj = scene.object(id);
    obj.collidable = true; obj.colliderPerPart = true;
    PartBuilder b{scene, id, g};

    b.box("Basamento", {0, 0.28f, 0}, {1.0f, 0.56f, 1.0f}, {0.72f, 0.74f, 0.76f}, 0.20f, 16);
    b.shape(g.cylinder, "Pennone", {0, 4.6f, 0}, {0.07f, 4.3f, 0.07f}, {0.84f, 0.87f, 0.90f}, 0.90f, 110);
    b.texBox("Drappo Bandiera", {1.15f, 8.1f, 0}, {2.25f, 1.38f, 0.05f}, flagTex, {1, 1}, {0.15f, 0.65f, 0.30f}, 0.15f, 16);

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);
}

void buildBaggageCart(Scene& scene, const AirportGeometries& g,
                      const std::string& name, const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true; obj.colliderPerPart = false;
    PartBuilder b{scene, id, g};

    b.box("Pianale Carrello", {0, 0.42f, 0}, {2.8f, 0.14f, 1.45f}, {0.92f, 0.72f, 0.12f}, 0.45f, 32);
    for (float wx : { -1.0f, 1.0f })
        for (float wz : { -0.62f, 0.62f })
            b.shape(g.cylinder, "Ruota", {wx, 0.22f, wz}, {0.22f, 0.10f, 0.22f}, {0.10f, 0.10f, 0.12f}, 0.12f, 12, true, {90, 0, 0});
    b.box("Valigia Rossa", {-0.75f, 0.74f,  0.0f},  {0.85f, 0.50f, 0.62f}, {0.82f, 0.16f, 0.18f}, 0.65f, 56);
    b.box("Valigia Blu",   { 0.25f, 0.78f, -0.15f}, {0.75f, 0.58f, 0.56f}, {0.14f, 0.34f, 0.72f}, 0.70f, 64);
    b.box("Valigia Verde", { 0.95f, 0.68f,  0.18f}, {0.55f, 0.38f, 0.48f}, {0.16f, 0.58f, 0.34f}, 0.35f, 24);

    obj.setTRS(worldPos, {0, rotY, 0});
    scene.centerObjectPivot(id);
}

void buildPerimeterFences(Scene& scene, const AirportGeometries& g) {
    const std::size_t id = scene.addObject("Recinzione Perimetrale");
    Object& obj = scene.object(id);
    obj.collidable = true; obj.colliderPerPart = true; obj.excludeFromAutoFit = true;
    PartBuilder b{scene, id, g};

    const glm::vec3 railCol(0.55f, 0.60f, 0.66f), postCol(0.32f, 0.36f, 0.42f);
    // Lato Nord (Z=-78) con 2 varchi taxiway da 30m a X=-40 e X=+40.
    struct FenceSeg { const char* name; float xMin, xMax; };
    const FenceSeg northFences[3] = {
        { "Barriera Nord Ovest", -92, -55 }, { "Barriera Nord Centro", -25, 25 }, { "Barriera Nord Est", 55, 92 }
    };
    for (const FenceSeg& seg : northFences) {
        const float w = seg.xMax - seg.xMin, cx = 0.5f * (seg.xMin + seg.xMax);
        b.box(std::string(seg.name) + " Sup", {cx, 1.35f, -78}, {w, 0.14f, 0.16f}, railCol, 0.60f, 48, true);
        b.box(std::string(seg.name) + " Inf", {cx, 0.65f, -78}, {w, 0.14f, 0.16f}, railCol, 0.60f, 48, false);
        for (float x = seg.xMin; x <= seg.xMax + 0.1f; x += 7.5f)
            b.box("Paletto Nord", {std::min(x, seg.xMax), 0.85f, -78}, {0.16f, 1.7f, 0.16f}, postCol, 0.65f, 64, false);
    }

    // Barriera Sud aperta dietro il Terminal (X in [-32, +32]) + barriere Ovest/Est.
    b.box("Barriera Sud Ovest",            {-62, 1.15f,  46}, {60.2f, 1.8f, 0.22f}, postCol, 0.25f, 20, true);
    b.box("Raccordo Recinzione Sud Ovest", {-32, 1.15f,  44}, {0.22f, 1.8f, 4.2f},  postCol, 0.25f, 20, true);
    b.box("Barriera Sud Est",              { 62, 1.15f,  46}, {60.2f, 1.8f, 0.22f}, postCol, 0.25f, 20, true);
    b.box("Raccordo Recinzione Sud Est",   { 32, 1.15f,  44}, {0.22f, 1.8f, 4.2f},  postCol, 0.25f, 20, true);
    b.box("Barriera Ovest",                {-92, 1.15f, -16}, {0.22f, 1.8f, 124.2f},postCol, 0.25f, 20, true);
    b.box("Barriera Est",                  { 92, 1.15f, -16}, {0.22f, 1.8f, 124.2f},postCol, 0.25f, 20, true);
}

void buildSafetyCones(Scene& scene, const AirportGeometries& g) {
    const glm::vec3 pos[8] = {
        {-54,0,-26}, {-54,0,-8}, {-49,0,11.5f}, {-17,0,12}, {17,0,12}, {49,0,11.5f}, {58,0,-15.5f}, {58,0,3.5f}
    };
    const std::size_t id = scene.addObject("Coni di Sicurezza");
    scene.object(id).collidable = false;
    PartBuilder b{scene, id, g};
    for (int i = 0; i < 8; ++i)
        b.shape(g.cone, "Cono " + std::to_string(i + 1), pos[i] + glm::vec3(0, 0.42f, 0), {0.26f, 0.42f, 0.26f}, {0.98f, 0.36f, 0.05f}, 0.40f, 32, false);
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
    auto westWallTex   = loadTextureSafe(textures, "textures/terminal_west_wall.png");
    auto cafeMenuTex   = loadTextureSafe(textures, "textures/cafe_menu.png");
    auto woodTex       = loadTextureSafe(textures, "textures/wood_counter.png");
    auto carpetTex       = loadTextureSafe(textures, "textures/terminal_carpet.png");
    auto marbleTex       = loadTextureSafe(textures, "textures/marble_counter.png");
    auto entranceSignTex = loadTextureSafe(textures, "textures/airport_entrance_sign.png");
    auto pavingTex       = loadTextureSafe(textures, "textures/paving_plaza.png");
    auto flagTex         = loadTextureSafe(textures, "textures/bandiera_italiana.jpg");

    // 1. Terreno, grande piazzale apron (184x124m), stand in scala reale, eliporto e pista.
    buildGroundAndRunway(scene, g, grassTex, apronTex, runwayTex);

    // 2. Grande Terminal Passeggeri (64m x 18m x 8m, 3 Gate + Ingresso Sud) e arredi interni collidibili.
    buildTerminal(scene, g, termFloorTex, termWallTex, westWallTex, hazardTex, departuresTex,
                  carpetTex, marbleTex, entranceSignTex);
    const float checkInX[4] = { -25.0f, -18.5f, -12.0f, -5.5f };
    for (int i = 0; i < 4; ++i)
        buildCheckInDesk(scene, g, hazardTex, marbleTex, "Banco Check-in " + std::to_string(i + 1), { checkInX[i], 0.0f, 39.8f });

    // Zone attesa passeggeri sul lato Est del Terminal (2 file x 3 panchine, distanziate dalle colonne).
    int benchIdx = 0;
    for (float bz : { 34.2f, 29.0f })
        for (float bx : { 11.0f, 17.5f, 24.0f })
            buildWaitingBench(scene, g, carpetTex, "Panchina Attesa " + std::to_string(++benchIdx), { bx, 0.0f, bz }, 180.0f);

    // Banchi Gate, Varchi Sicurezza percorribili, Caffe', 5 Piante OBJ e Valigie.
    const std::pair<const char*, float> gateDesks[3] = { {"Banco Gate A1", -17.2f}, {"Banco Gate A2", -4.8f}, {"Banco Gate A3", 17.2f} };
    for (const auto& gd : gateDesks)
        buildGateDesk(scene, g, marbleTex, gd.first, { gd.second, 0.0f, 25.8f });

    buildSecurityGate(scene, g, hazardTex, "Varco Sicurezza 1", { -4.6f, 0.0f, 31.8f });
    buildSecurityGate(scene, g, hazardTex, "Varco Sicurezza 2", {  3.0f, 0.0f, 31.8f });
    buildAirportCafe(scene, g, woodTex, marbleTex, cafeMenuTex, { -29.2f, 0.0f, 29.8f }, 90.0f);

    spawnObjInstances(scene, textures, "models/piante/pianta1.obj", "Pianta Terminal", {
        { { -8.5f, 0.05f, 34.6f },  15.0f, 1.9f, true, false, "Pianta Terminal 3 (OBJ)" },
        { {  7.2f, 0.05f, 34.6f }, 205.0f, 1.9f, true, false, "Pianta Terminal 4 (OBJ)" }
    });
    spawnObjInstances(scene, textures, "models/piante/pianta2.obj", "Pianta Terminal", {
        { { -28.8f, 0.05f, 25.5f },  25.0f, 2.5f, true, false, "Pianta Terminal 1 (OBJ)" },
        { {  28.8f, 0.05f, 25.5f }, 140.0f, 2.5f, true, false, "Pianta Terminal 2 (OBJ)" },
        { { -28.8f, 0.05f, 38.5f },  75.0f, 2.4f, true, false, "Pianta Terminal 5 (OBJ)" }
    });

    buildLuggageCluster(scene, g, "Valigie Check-in 1", { -22.2f, 0.0f, 36.2f },  15.0f);
    buildLuggageCluster(scene, g, "Valigie Check-in 2", { -13.8f, 0.0f, 36.2f }, -25.0f);
    buildLuggageCluster(scene, g, "Valigie Attesa",     {  14.2f, 0.0f, 31.6f },  40.0f);

    // 3. Grande Hangar Aeronautico (Ovest), Vetrina Speculare, Banco, Scaffali, GPU e Cassette OBJ.
    buildHangar(scene, g, hangarFlrTex, corrugatedTex, hazardTex);
    buildSpecularShowcase(scene, g, hazardTex, { -61.5f, 0.0f, -7.0f });
    buildMaintenanceBench(scene, g, woodTex,   { -82.0f, 0.0f, -5.5f });
    buildIndustrialRack(scene, g, woodTex, "Scaffale Ricambi Ovest", { -86.5f, 0.0f, -11.0f }, 90.0f);
    buildIndustrialRack(scene, g, woodTex, "Scaffale Ricambi Nord",  { -64.5f, 0.0f, -30.5f },  0.0f);
    buildGroundPowerUnit(scene, g, hazardTex,  { -72.0f, 0.0f, -6.2f }, 15.0f);

    spawnObjInstances(scene, textures, findFirstExisting({"models/CassettaAttrezzi/cassetta.obj", "models/cassetta/cassetta.obj"}),
                      "Cassetta Attrezzi", {
        { { -81.2f, 1.02f,  -5.45f },  18.0f, 0.85f, false, false, "Cassetta Attrezzi Banco (OBJ)" },
        { { -65.6f, 0.05f, -13.80f }, -32.0f, 0.96f, true,  false, "Cassetta Attrezzi Jet (OBJ)" }
    });

    // 4. Nuova Torre di Controllo ATC architettonica (~33m + radar rotante) e Paesaggio esterno.
    buildControlTower(scene, g, termWallTex, corrugatedTex, { 68.0f, 0.0f, -48.0f });
    buildOuterLandscape(scene, textures, collisions, g, termWallTex, hazardTex, apronTex, pavingTex,
                        corrugatedTex, hangarFlrTex);

    // 5. Oggetti composti sul piazzale (4 Torri faro, Manica a vento, Bandiera, 2 Carrelli, Coni).
    struct TowerSpec { const char* name; glm::vec3 pos; float rotY; };
    const TowerSpec towers[4] = {
        { "Torre Faro Hangar Sud",   { -52.0f, 0.0f,   8.0f },   45.0f },
        { "Torre Faro Hangar Nord",  { -52.0f, 0.0f, -38.0f },  135.0f },
        { "Torre Faro Terminal Est", {  52.0f, 0.0f,  10.0f }, -135.0f },
        { "Torre Faro Torre ATC",    {  52.0f, 0.0f, -42.0f },  -45.0f }
    };
    for (const auto& t : towers) buildFloodlightTower(scene, g, t.name, t.pos, t.rotY);
    buildWindsock(scene, g, { 80.0f, 0.0f, -66.0f });
    buildFlagpole(scene, g, flagTex, { 39.0f, 0.0f, 20.5f });
    buildBaggageCart(scene, g, "Carrello Bagagli Gate A1", { -18.0f, 0.0f, 14.0f },  18.0f);
    buildBaggageCart(scene, g, "Carrello Bagagli Gate A3", {  18.0f, 0.0f, 13.5f }, -22.0f);
    buildSafetyCones(scene, g);

    // 6. Recinzioni fisiche perimetrali + limiti mondo ampliati (pista Nord + viale Sud).
    buildPerimeterFences(scene, g);
    collisions.setWorldBounds(-180.0f, 180.0f, -144.0f, 74.0f);

    // 7. Flotta Aerei A330 OBJ (4 istanze da 1 mesh GPU, 3 livree) + Business Jet + Elicottero EC135.
    struct PlaneStand { const char* name; glm::vec3 pos; float rotY, span; int liveryId; bool onRunway; };
    const PlaneStand stands[4] = {
        { "Aereo Gate A1 - Compagnia Blu (OBJ)",   { -34.0f, 0.0f,   -6.0f }, 86.0f, 34.0f, 0, false },
        { "Aereo Gate A2 - Compagnia Rossa (OBJ)", {   0.0f, 0.0f,   -7.0f }, 90.0f, 35.0f, 1, false },
        { "Aereo Gate A3 - Compagnia Blu (OBJ)",   {  34.0f, 0.0f,   -6.0f }, 94.0f, 34.0f, 0, false },
        { "Aereo Pista Decollo - Compagnia Verde", {  98.0f, 0.0f, -130.0f },  0.0f, 35.0f, 2, true  }
    };
    auto redLiveryTex   = loadTextureSafe(textures, "models/aereo/livery_rossa.png");
    auto greenLiveryTex = loadTextureSafe(textures, "models/aereo/livery_verde.png");
    std::vector<ObjPlacement> planeSpots;
    for (const auto& s : stands)
        planeSpots.push_back({ s.pos, s.rotY, s.span, false, s.onRunway, s.name });

    const auto planeIds = spawnObjInstances(
        scene, textures, findFirstExisting({"models/aereo/aereo.obj", "models/aereo.obj"}), "Aereo", planeSpots);
    for (std::size_t i = 0; i < planeIds.size(); ++i) {
        if (stands[i].liveryId == 1)
            applyAirplaneLivery(scene.object(planeIds[i]), redLiveryTex, {0.55f, 0.05f, 0.08f}, true);
        else if (stands[i].liveryId == 2)
            applyAirplaneLivery(scene.object(planeIds[i]), greenLiveryTex, {0.04f, 0.34f, 0.16f}, true);
        addAirlinerColliders(collisions, stands[i].pos, stands[i].rotY, stands[i].span, stands[i].name);
    }

    constexpr std::size_t kInvalid = static_cast<std::size_t>(-1);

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
