#include "AirportBuilder.h"
#include "Scene.h"
#include "TextureLibrary.h"
#include "CollisionSystem.h"
#include "Camera.h"
#include "ObjLoader.h"

#include <filesystem>
#include <iostream>
#include <memory>

namespace {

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

// =============================================================================
// 1. SUOLO, PIAZZALE (TILING UV), PISTA E PRATO
// =============================================================================
void buildGroundAndRunway(Scene& scene, const AirportGeometries& g,
                          std::shared_ptr<Texture2D> grassTex,
                          std::shared_ptr<Texture2D> apronTex,
                          std::shared_ptr<Texture2D> runwayTex) {
    // Prato circostante (escluso dall'auto-fit F5 per mantenere lo zoom sul complesso).
    {
        const std::size_t id = scene.addObject("Prato Aeroportuale");
        Object& obj = scene.object(id);
        obj.collidable = false;
        obj.selectable = false;
        obj.excludeFromAutoFit = true;

        Instance& p = addShapePart(
            scene, id, g.plane, "Erba",
            glm::vec3(0.0f, -0.05f, -20.0f), glm::vec3(0.0f), glm::vec3(240.0f, 1.0f, 190.0f),
            grassTex ? glm::vec3(1.0f) : glm::vec3(0.30f, 0.52f, 0.24f),
            glm::vec3(0.05f), 8.0f, grassTex, glm::vec2(26.0f, 20.0f), false);
        p.selectable = false;
    }

    // Piazzale asfaltato principale (esempio evidente di tiling UV: 14 x 11).
    {
        const std::size_t id = scene.addObject("Piazzale Apron");
        Object& obj = scene.object(id);
        obj.collidable = false;
        obj.selectable = false;
        obj.excludeFromAutoFit = true;

        Instance& p = addShapePart(
            scene, id, g.plane, "Asfalto Piazzale",
            glm::vec3(0.0f, 0.0f, -2.0f), glm::vec3(0.0f), glm::vec3(70.0f, 1.0f, 54.0f),
            apronTex ? glm::vec3(1.0f) : glm::vec3(0.24f, 0.25f, 0.27f),
            glm::vec3(0.14f), 18.0f, apronTex, glm::vec2(14.0f, 11.0f), false);
        p.selectable = false;

        // Strisce gialle di guida sul piazzale (taxiway / parcheggio).
        const glm::vec3 yellow(0.95f, 0.76f, 0.12f);
        addBoxPart(scene, id, g.cube, "Linea Guida Centrale",
                   glm::vec3(0.0f, 0.012f, -9.0f), glm::vec3(0.28f, 0.02f, 34.0f),
                   yellow, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);
        addBoxPart(scene, id, g.cube, "Linea Guida Hangar",
                   glm::vec3(-6.0f, 0.012f, -10.5f), glm::vec3(12.0f, 0.02f, 0.28f),
                   yellow, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);
        addBoxPart(scene, id, g.cube, "Area Parcheggio Aereo",
                   glm::vec3(3.5f, 0.012f, -8.5f), glm::vec3(0.24f, 0.02f, 11.0f),
                   yellow, glm::vec3(0.15f), 16.0f, nullptr, glm::vec2(1.0f), false);
    }

    // Pista di decollo/atterraggio sullo sfondo (oltre la recinzione Nord).
    {
        const std::size_t id = scene.addObject("Pista Decollo");
        Object& obj = scene.object(id);
        obj.collidable = false;
        obj.selectable = false;
        obj.excludeFromAutoFit = true;

        // Ruotata di 90 gradi cosi' la linea tratteggiata corre lungo Est-Ovest (X).
        Instance& p = addShapePart(
            scene, id, g.plane, "Pista Asfalto",
            glm::vec3(0.0f, 0.01f, -38.5f), glm::vec3(0.0f, 90.0f, 0.0f),
            glm::vec3(14.0f, 1.0f, 190.0f),
            runwayTex ? glm::vec3(1.0f) : glm::vec3(0.20f, 0.20f, 0.22f),
            glm::vec3(0.16f), 20.0f, runwayTex, glm::vec2(1.0f, 14.0f), false);
        p.selectable = false;
    }
}

// =============================================================================
// 2. TERMINAL PASSEGGERI (PERCORRIBILE, PARETI COLLIDIBILI, TABELLONE VOLI)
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
    obj.colliderPerPart = true; // Ogni parete/pilastro genera il proprio AABB; interno percorribile!

    const glm::vec3 white(1.0f);
    const glm::vec3 darkSteel(0.22f, 0.27f, 0.34f);
    const glm::vec3 glassBlue(0.45f, 0.72f, 0.88f);

    // Pavimento ceramico interno (tiling 5 x 3, non collidibile).
    addBoxPart(scene, id, g.cube, "Pavimento Terminal",
               glm::vec3(0.0f, 0.02f, 15.5f), glm::vec3(20.0f, 0.04f, 11.0f),
               floorTex ? white : glm::vec3(0.80f, 0.82f, 0.85f),
               glm::vec3(0.35f), 48.0f, floorTex, glm::vec2(5.0f, 3.0f), false);

    // Parete Sud (fondo ingresso, Z = +21).
    addBoxPart(scene, id, g.cube, "Parete Sud",
               glm::vec3(0.0f, 2.5f, 21.0f), glm::vec3(20.4f, 5.0f, 0.45f),
               wallTex ? white : glm::vec3(0.86f, 0.87f, 0.89f),
               glm::vec3(0.20f), 20.0f, wallTex, glm::vec2(4.0f, 1.5f), true);

    // Parete Ovest (X = -10, mattoni per varieta' texture!).
    addBoxPart(scene, id, g.cube, "Parete Ovest",
               glm::vec3(-10.0f, 2.5f, 15.5f), glm::vec3(0.45f, 5.0f, 11.0f),
               brickTex ? white : glm::vec3(0.68f, 0.45f, 0.36f),
               glm::vec3(0.12f), 12.0f, brickTex, glm::vec2(3.0f, 1.5f), true);

    // Parete Est (X = +10).
    addBoxPart(scene, id, g.cube, "Parete Est",
               glm::vec3(10.0f, 2.5f, 15.5f), glm::vec3(0.45f, 5.0f, 11.0f),
               wallTex ? white : glm::vec3(0.86f, 0.87f, 0.89f),
               glm::vec3(0.20f), 20.0f, wallTex, glm::vec2(3.0f, 1.5f), true);

    // Parete Nord lato Piazzale (Z = +10) con ampio portale Gate A1 aperto (X in [-3.2, +3.2]).
    addBoxPart(scene, id, g.cube, "Parete Nord Sinistra",
               glm::vec3(-6.6f, 2.5f, 10.0f), glm::vec3(6.8f, 5.0f, 0.45f),
               wallTex ? white : glm::vec3(0.86f, 0.87f, 0.89f),
               glm::vec3(0.22f), 24.0f, wallTex, glm::vec2(2.0f, 1.5f), true);
    addBoxPart(scene, id, g.cube, "Parete Nord Destra",
               glm::vec3(6.6f, 2.5f, 10.0f), glm::vec3(6.8f, 5.0f, 0.45f),
               wallTex ? white : glm::vec3(0.86f, 0.87f, 0.89f),
               glm::vec3(0.22f), 24.0f, wallTex, glm::vec2(2.0f, 1.5f), true);

    // Architrave sopra il varco del Gate (Y in [3.7, 5.0]: il visitatore passa sotto liberamente).
    addBoxPart(scene, id, g.cube, "Architrave Gate",
               glm::vec3(0.0f, 4.35f, 10.0f), glm::vec3(6.8f, 1.3f, 0.55f),
               darkSteel, glm::vec3(0.55f), 64.0f, nullptr, glm::vec2(1.0f), false);

    // Cornici laterali metalliche del varco Gate + striscia di sicurezza.
    addBoxPart(scene, id, g.cube, "Stipite Gate Sinistro",
               glm::vec3(-3.2f, 1.85f, 10.0f), glm::vec3(0.25f, 3.7f, 0.62f),
               darkSteel, glm::vec3(0.65f), 72.0f, nullptr, glm::vec2(1.0f), true);
    addBoxPart(scene, id, g.cube, "Stipite Gate Destro",
               glm::vec3(3.2f, 1.85f, 10.0f), glm::vec3(0.25f, 3.7f, 0.62f),
               darkSteel, glm::vec3(0.65f), 72.0f, nullptr, glm::vec2(1.0f), true);
    addBoxPart(scene, id, g.cube, "Soglia Sicurezza Gate",
               glm::vec3(0.0f, 0.035f, 10.0f), glm::vec3(6.1f, 0.03f, 0.55f),
               hazardTex ? white : glm::vec3(0.95f, 0.76f, 0.12f),
               glm::vec3(0.15f), 16.0f, hazardTex, glm::vec2(6.0f, 0.6f), false);

    // Due colonne cilindriche portanti interne (ottime per testare collisioni da 360 gradi!).
    addShapePart(scene, id, g.cylinder, "Colonna Interna Sinistra",
                 glm::vec3(-3.6f, 2.5f, 14.5f), glm::vec3(0.0f), glm::vec3(0.42f, 2.5f, 0.42f),
                 glm::vec3(0.76f, 0.79f, 0.84f), glm::vec3(0.70f), 64.0f, nullptr, glm::vec2(1.0f), true);
    addShapePart(scene, id, g.cylinder, "Colonna Interna Destra",
                 glm::vec3(3.6f, 2.5f, 14.5f), glm::vec3(0.0f), glm::vec3(0.42f, 2.5f, 0.42f),
                 glm::vec3(0.76f, 0.79f, 0.84f), glm::vec3(0.70f), 64.0f, nullptr, glm::vec2(1.0f), true);

    // Vetrate decorative esterne sul lato piazzale (alta shininess per riflessi solari).
    addBoxPart(scene, id, g.cube, "Vetrata Esterna Sinistra",
               glm::vec3(-6.6f, 2.6f, 9.72f), glm::vec3(5.2f, 2.5f, 0.08f),
               glassBlue, glm::vec3(0.95f), 128.0f, nullptr, glm::vec2(1.0f), false);
    addBoxPart(scene, id, g.cube, "Vetrata Esterna Destra",
               glm::vec3(6.6f, 2.6f, 9.72f), glm::vec3(5.2f, 2.5f, 0.08f),
               glassBlue, glm::vec3(0.95f), 128.0f, nullptr, glm::vec2(1.0f), false);

    // Tabellone Partenze (departures_board.png) appeso sulla parete interna Nord-Destra!
    addBoxPart(scene, id, g.cube, "Cornice Tabellone Voli",
               glm::vec3(6.5f, 2.65f, 10.28f), glm::vec3(3.8f, 2.0f, 0.10f),
               darkSteel, glm::vec3(0.50f), 48.0f, nullptr, glm::vec2(1.0f), false);
    addBoxPart(scene, id, g.cube, "Display Partenze",
               glm::vec3(6.5f, 2.65f, 10.35f), glm::vec3(3.6f, 1.8f, 0.04f),
               departuresTex ? white : glm::vec3(0.10f, 0.20f, 0.40f),
               glm::vec3(0.35f), 64.0f, departuresTex, glm::vec2(1.0f), false);

    // Tetto moderno con pensilina esterna sul lato piazzale (Y = 5.2, non collidibile).
    addBoxPart(scene, id, g.cube, "Tetto e Pensilina Terminal",
               glm::vec3(0.0f, 5.2f, 14.7f), glm::vec3(21.4f, 0.42f, 13.4f),
               glm::vec3(0.30f, 0.35f, 0.42f), glm::vec3(0.35f), 32.0f,
               nullptr, glm::vec2(1.0f), false);

    // Fascia azzurra aeronautica sul bordo anteriore della pensilina.
    addBoxPart(scene, id, g.cube, "Insegna Blu Terminal",
               glm::vec3(0.0f, 5.35f, 8.05f), glm::vec3(21.4f, 0.55f, 0.18f),
               glm::vec3(0.08f, 0.36f, 0.72f), glm::vec3(0.65f), 80.0f,
               nullptr, glm::vec2(1.0f), false);

    scene.centerObjectPivot(id);
}

// =============================================================================
// 3. OGGETTO COMPOSTO: BANCO CHECK-IN (TRASFORMAZIONE COMUNE + MATERIALI DIVERSI)
// =============================================================================
void buildCheckInDesk(Scene& scene, const AirportGeometries& g,
                      std::shared_ptr<Texture2D> hazardTex,
                      const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject("Banco Check-in");
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    // Struttura principale blu ardesia opaca.
    addBoxPart(scene, id, g.cube, "Corpo Banco",
               glm::vec3(0.0f, 0.55f, 0.0f), glm::vec3(3.6f, 1.1f, 1.1f),
               glm::vec3(0.14f, 0.24f, 0.38f), glm::vec3(0.20f), 18.0f);
    // Piano d'appoggio superiore lucido.
    addBoxPart(scene, id, g.cube, "Piano Superiore",
               glm::vec3(0.0f, 1.14f, 0.05f), glm::vec3(3.75f, 0.08f, 1.25f),
               glm::vec3(0.92f, 0.93f, 0.95f), glm::vec3(0.75f), 96.0f);
    // Pedana pesa-bagagli laterale con texture sicurezza.
    addBoxPart(scene, id, g.cube, "Nastro Bagagli",
               glm::vec3(2.35f, 0.18f, 0.0f), glm::vec3(1.1f, 0.36f, 1.0f),
               hazardTex ? glm::vec3(1.0f) : glm::vec3(0.9f, 0.7f, 0.1f),
               glm::vec3(0.15f), 16.0f, hazardTex, glm::vec2(2.0f, 1.0f));
    // Monitor operatore (supporto metallico + schermo lucido).
    addShapePart(scene, id, g.cylinder, "Supporto Monitor",
                 glm::vec3(-0.6f, 1.32f, -0.15f), glm::vec3(0.0f), glm::vec3(0.05f, 0.16f, 0.05f),
                 glm::vec3(0.20f, 0.22f, 0.25f), glm::vec3(0.80f), 96.0f);
    addBoxPart(scene, id, g.cube, "Monitor Check-in",
               glm::vec3(-0.6f, 1.56f, -0.15f), glm::vec3(0.68f, 0.42f, 0.06f),
               glm::vec3(0.12f, 0.55f, 0.78f), glm::vec3(0.90f), 128.0f);
    // Pannello divisorio vetrato laterale.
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

    // Barra centrale e due gambe in acciaio lucido.
    addBoxPart(scene, id, g.cube, "Telaio Acciaio",
               glm::vec3(0.0f, 0.36f, 0.0f), glm::vec3(2.4f, 0.08f, 0.12f),
               steel, glm::vec3(0.85f), 96.0f);
    addBoxPart(scene, id, g.cube, "Gamba Sinistra",
               glm::vec3(-0.95f, 0.20f, 0.0f), glm::vec3(0.08f, 0.40f, 0.58f),
               steel, glm::vec3(0.85f), 96.0f);
    addBoxPart(scene, id, g.cube, "Gamba Destra",
               glm::vec3(0.95f, 0.20f, 0.0f), glm::vec3(0.08f, 0.40f, 0.58f),
               steel, glm::vec3(0.85f), 96.0f);

    // Tre sedute con schienali imbottiti.
    for (int i = -1; i <= 1; ++i) {
        const float ox = i * 0.78f;
        addBoxPart(scene, id, g.cube, "Seduta " + std::to_string(i + 2),
                   glm::vec3(ox, 0.46f, 0.04f), glm::vec3(0.68f, 0.10f, 0.54f),
                   seatBlue, glm::vec3(0.32f), 28.0f);
        addBoxPart(scene, id, g.cube, "Schienale " + std::to_string(i + 2),
                   glm::vec3(ox, 0.78f, -0.22f), glm::vec3(0.68f, 0.56f, 0.09f),
                   seatBlue, glm::vec3(0.32f), 28.0f);
    }

    obj.setTRS(worldPos, glm::vec3(0.0f, rotY, 0.0f));
    scene.centerObjectPivot(id);
}

// =============================================================================
// 5. HANGAR AERONAUTICO APERTO (PERCORRIBILE, LAMIERA ONDULATA, CEMENTO TILED)
// =============================================================================
void buildHangar(Scene& scene, const AirportGeometries& g,
                 std::shared_ptr<Texture2D> hangarFloorTex,
                 std::shared_ptr<Texture2D> corrugatedTex,
                 std::shared_ptr<Texture2D> hazardTex) {
    const std::size_t id = scene.addObject("Hangar Aeronautico");
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = true; // Pareti e portoni collidibili, interno e varco di 8m percorribili!

    const glm::vec3 white(1.0f);
    const glm::vec3 steelBeam(0.24f, 0.29f, 0.36f);
    const glm::vec3 doorBlue(0.20f, 0.34f, 0.52f);

    // Pavimento industriale in lastroni di cemento (tiling 6 x 5, non collidibile).
    addBoxPart(scene, id, g.cube, "Pavimento Cemento Hangar",
               glm::vec3(-19.0f, 0.025f, -10.0f), glm::vec3(18.0f, 0.05f, 16.0f),
               hangarFloorTex ? white : glm::vec3(0.58f, 0.60f, 0.62f),
               glm::vec3(0.28f), 32.0f, hangarFloorTex, glm::vec2(6.0f, 5.0f), false);

    // Parete Ovest (fondo hangar, X = -28).
    addBoxPart(scene, id, g.cube, "Parete Fondo Hangar",
               glm::vec3(-28.0f, 4.25f, -10.0f), glm::vec3(0.45f, 8.5f, 16.4f),
               corrugatedTex ? white : glm::vec3(0.58f, 0.64f, 0.70f),
               glm::vec3(0.45f), 42.0f, corrugatedTex, glm::vec2(5.0f, 2.0f), true);

    // Parete Nord (Z = -18).
    addBoxPart(scene, id, g.cube, "Parete Nord Hangar",
               glm::vec3(-19.0f, 4.25f, -18.0f), glm::vec3(18.4f, 8.5f, 0.45f),
               corrugatedTex ? white : glm::vec3(0.58f, 0.64f, 0.70f),
               glm::vec3(0.45f), 42.0f, corrugatedTex, glm::vec2(5.0f, 2.0f), true);

    // Parete Sud (Z = -2).
    addBoxPart(scene, id, g.cube, "Parete Sud Hangar",
               glm::vec3(-19.0f, 4.25f, -2.0f), glm::vec3(18.4f, 8.5f, 0.45f),
               corrugatedTex ? white : glm::vec3(0.58f, 0.64f, 0.70f),
               glm::vec3(0.45f), 42.0f, corrugatedTex, glm::vec2(5.0f, 2.0f), true);

    // Grandi portelloni scorrevoli a Est (X = -10), parzialmente aperti (varco centrale Z in [-14, -6]).
    addBoxPart(scene, id, g.cube, "Portellone Nord Hangar",
               glm::vec3(-10.0f, 3.6f, -16.0f), glm::vec3(0.42f, 7.2f, 4.0f),
               doorBlue, glm::vec3(0.55f), 56.0f, corrugatedTex, glm::vec2(1.5f, 2.0f), true);
    addBoxPart(scene, id, g.cube, "Portellone Sud Hangar",
               glm::vec3(-10.0f, 3.6f, -4.0f), glm::vec3(0.42f, 7.2f, 4.0f),
               doorBlue, glm::vec3(0.55f), 56.0f, corrugatedTex, glm::vec2(1.5f, 2.0f), true);

    // Fasce di sicurezza giallo/nere ai bordi dei portelloni.
    addBoxPart(scene, id, g.cube, "Bordo Sicurezza Portellone Nord",
               glm::vec3(-9.75f, 0.45f, -16.0f), glm::vec3(0.08f, 0.9f, 3.95f),
               hazardTex ? white : glm::vec3(0.95f, 0.75f, 0.1f),
               glm::vec3(0.15f), 16.0f, hazardTex, glm::vec2(4.0f, 1.0f), false);
    addBoxPart(scene, id, g.cube, "Bordo Sicurezza Portellone Sud",
               glm::vec3(-9.75f, 0.45f, -4.0f), glm::vec3(0.08f, 0.9f, 3.95f),
               hazardTex ? white : glm::vec3(0.95f, 0.75f, 0.1f),
               glm::vec3(0.15f), 16.0f, hazardTex, glm::vec2(4.0f, 1.0f), false);

    // Trave superiore porta + copertura + capriate metalliche (alte, non ostacolano il passaggio).
    addBoxPart(scene, id, g.cube, "Architrave Hangar",
               glm::vec3(-10.0f, 7.85f, -10.0f), glm::vec3(0.65f, 1.3f, 16.5f),
               steelBeam, glm::vec3(0.60f), 64.0f, nullptr, glm::vec2(1.0f), false);
    addBoxPart(scene, id, g.cube, "Copertura Hangar",
               glm::vec3(-19.0f, 8.65f, -10.0f), glm::vec3(19.0f, 0.35f, 17.0f),
               glm::vec3(0.32f, 0.37f, 0.44f), glm::vec3(0.45f), 40.0f,
               nullptr, glm::vec2(1.0f), false);

    // 3 capriate metalliche interne sul soffitto.
    for (int k = 0; k < 3; ++k) {
        const float bx = -24.5f + k * 5.5f;
        addBoxPart(scene, id, g.cube, "Capriata " + std::to_string(k + 1),
                   glm::vec3(bx, 8.1f, -10.0f), glm::vec3(0.35f, 0.55f, 15.6f),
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

    // Piedistallo industriale con bordura giallo/nera.
    addBoxPart(scene, id, g.cube, "Basamento Sicurezza",
               glm::vec3(0.0f, 0.22f, 0.0f), glm::vec3(2.4f, 0.44f, 2.4f),
               hazardTex ? glm::vec3(1.0f) : glm::vec3(0.9f, 0.72f, 0.1f),
               glm::vec3(0.15f), 14.0f, hazardTex, glm::vec2(3.0f, 0.6f));
    addShapePart(scene, id, g.cylinder, "Colonna Supporto",
                 glm::vec3(0.0f, 0.85f, 0.0f), glm::vec3(0.0f), glm::vec3(0.48f, 0.45f, 0.48f),
                 glm::vec3(0.24f, 0.27f, 0.32f), glm::vec3(0.55f), 32.0f);

    // Sfera metallica lucida (shininess = 32: punto ideale per confrontare Phong vs Blinn-Phong
    // e Flat vs Gouraud vs Phong grazie alla curvatura uniforme!).
    addShapePart(scene, id, g.sphere, "Cupola Turbina (Confronto Shading)",
                 glm::vec3(0.0f, 2.05f, 0.0f), glm::vec3(0.0f), glm::vec3(0.95f),
                 glm::vec3(0.16f, 0.46f, 0.78f), glm::vec3(1.0f, 1.0f, 1.0f), 32.0f);

    // Anello toroidale in acciaio lucido inclinato intorno alla cupola.
    addShapePart(scene, id, g.torus, "Anello Turbina Acciaio",
                 glm::vec3(0.0f, 2.05f, 0.0f), glm::vec3(68.0f, 20.0f, 0.0f),
                 glm::vec3(1.18f, 0.85f, 1.18f),
                 glm::vec3(0.76f, 0.80f, 0.85f), glm::vec3(1.0f, 1.0f, 1.0f), 64.0f);

    // Secondo anello in rame/oro per contrasto cromatico speculare.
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
    // 4 gambe + piano da lavoro in legno.
    addBoxPart(scene, id, g.cube, "Piano Legno",
               glm::vec3(0.0f, 0.96f, 0.0f), glm::vec3(3.4f, 0.12f, 1.1f),
               glm::vec3(0.62f, 0.42f, 0.22f), glm::vec3(0.20f), 16.0f);
    const float lx[2] = {-1.55f, 1.55f};
    const float lz[2] = {-0.44f, 0.44f};
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 2; ++j)
            addBoxPart(scene, id, g.cube, "Gamba Banco",
                       glm::vec3(lx[i], 0.45f, lz[j]), glm::vec3(0.10f, 0.90f, 0.10f),
                       steel, glm::vec3(0.65f), 64.0f);

    // Cassettiera rossa porta-attrezzi lucida.
    addBoxPart(scene, id, g.cube, "Cassettiera Attrezzi",
               glm::vec3(-0.75f, 0.48f, 0.0f), glm::vec3(1.1f, 0.84f, 0.86f),
               glm::vec3(0.78f, 0.14f, 0.14f), glm::vec3(0.85f), 64.0f);

    // Fusto olio giallo lucido accanto al banco.
    addShapePart(scene, id, g.cylinder, "Fusto Lubrificante",
                 glm::vec3(2.35f, 0.56f, 0.0f), glm::vec3(0.0f), glm::vec3(0.38f, 0.56f, 0.38f),
                 glm::vec3(0.92f, 0.72f, 0.10f), glm::vec3(0.75f), 48.0f);

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);
}

// =============================================================================
// 8. TORRE DI CONTROLLO ATC (GRANDE OGGETTO COMPOSTO CON MATERIALI DIVERSI)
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
    // Basamento tecnico.
    addBoxPart(scene, id, g.cube, "Basamento Torre",
               glm::vec3(0.0f, 1.6f, 0.0f), glm::vec3(6.6f, 3.2f, 6.6f),
               brickTex ? white : glm::vec3(0.65f, 0.44f, 0.35f),
               glm::vec3(0.15f), 14.0f, brickTex, glm::vec2(2.5f, 1.2f));
    // Fusto verticale centrale.
    addBoxPart(scene, id, g.cube, "Fusto Torre",
               glm::vec3(0.0f, 7.6f, 0.0f), glm::vec3(3.4f, 9.2f, 3.4f),
               wallTex ? white : glm::vec3(0.86f, 0.87f, 0.89f),
               glm::vec3(0.25f), 24.0f, wallTex, glm::vec2(1.5f, 3.5f));
    // Ballatoio metallico di osservazione.
    addShapePart(scene, id, g.cylinder, "Ballatoio Acciaio",
                 glm::vec3(0.0f, 12.2f, 0.0f), glm::vec3(0.0f), glm::vec3(3.2f, 0.35f, 3.2f),
                 glm::vec3(0.28f, 0.33f, 0.40f), glm::vec3(0.75f), 72.0f);
    // Cabina panoramica vetrata (alta shininess per riflessi evidenti).
    addShapePart(scene, id, g.cylinder, "Cabina Vetrata ATC",
                 glm::vec3(0.0f, 13.7f, 0.0f), glm::vec3(0.0f), glm::vec3(2.85f, 1.25f, 2.85f),
                 glm::vec3(0.18f, 0.46f, 0.68f), glm::vec3(1.0f), 128.0f);
    // Tetto della cabina.
    addShapePart(scene, id, g.cylinder, "Tetto Cabina ATC",
                 glm::vec3(0.0f, 15.15f, 0.0f), glm::vec3(0.0f), glm::vec3(3.35f, 0.25f, 3.35f),
                 glm::vec3(0.88f, 0.90f, 0.92f), glm::vec3(0.40f), 32.0f);
    // Cupola radar (radome bianco lucido) + antenna rossa di segnalazione.
    addShapePart(scene, id, g.sphere, "Cupola Radar",
                 glm::vec3(-0.9f, 16.25f, 0.0f), glm::vec3(0.0f), glm::vec3(1.05f),
                 glm::vec3(0.95f, 0.96f, 0.98f), glm::vec3(0.90f), 48.0f);
    addShapePart(scene, id, g.cylinder, "Palo Antenna",
                 glm::vec3(1.1f, 16.7f, 0.5f), glm::vec3(0.0f), glm::vec3(0.08f, 1.5f, 0.08f),
                 glm::vec3(0.75f, 0.78f, 0.82f), glm::vec3(0.85f), 96.0f);
    addShapePart(scene, id, g.sphere, "Faro Segnalazione Rosso",
                 glm::vec3(1.1f, 18.3f, 0.5f), glm::vec3(0.0f), glm::vec3(0.22f),
                 glm::vec3(0.95f, 0.14f, 0.12f), glm::vec3(0.90f), 64.0f);

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);
}

// =============================================================================
// 9. TORRE FARO, MANICA A VENTO, BANDIERA, CARRELLO BAGAGLI, RECINZIONI
// =============================================================================
void buildFloodlightTower(Scene& scene, const AirportGeometries& g,
                          const std::string& name, const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject(name);
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    addBoxPart(scene, id, g.cube, "Plinto Cemento",
               glm::vec3(0.0f, 0.35f, 0.0f), glm::vec3(0.95f, 0.70f, 0.95f),
               glm::vec3(0.55f, 0.57f, 0.60f), glm::vec3(0.15f), 14.0f);
    addShapePart(scene, id, g.cylinder, "Palo Metallico",
                 glm::vec3(0.0f, 4.4f, 0.0f), glm::vec3(0.0f), glm::vec3(0.14f, 4.0f, 0.14f),
                 glm::vec3(0.70f, 0.74f, 0.78f), glm::vec3(0.85f), 96.0f);
    addBoxPart(scene, id, g.cube, "Traversa Proiettori",
               glm::vec3(0.0f, 8.3f, 0.35f), glm::vec3(2.0f, 0.18f, 0.85f),
               glm::vec3(0.24f, 0.28f, 0.34f), glm::vec3(0.70f), 64.0f);
    addBoxPart(scene, id, g.cube, "Proiettore Sinistro",
               glm::vec3(-0.65f, 8.22f, 0.75f), glm::vec3(0.55f, 0.38f, 0.18f),
               glm::vec3(0.95f, 0.98f, 1.0f), glm::vec3(1.0f), 128.0f);
    addBoxPart(scene, id, g.cube, "Proiettore Destro",
               glm::vec3(0.65f, 8.22f, 0.75f), glm::vec3(0.55f, 0.38f, 0.18f),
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
                 glm::vec3(0.0f, 0.2f, 0.0f), glm::vec3(0.0f), glm::vec3(0.45f, 0.2f, 0.45f),
                 glm::vec3(0.55f, 0.57f, 0.60f), glm::vec3(0.15f), 16.0f);
    addShapePart(scene, id, g.cylinder, "Asta",
                 glm::vec3(0.0f, 3.1f, 0.0f), glm::vec3(0.0f), glm::vec3(0.07f, 2.9f, 0.07f),
                 glm::vec3(0.88f, 0.90f, 0.92f), glm::vec3(0.75f), 80.0f);
    // Cono arancione inclinato orizzontalmente al vento.
    addShapePart(scene, id, g.cone, "Manica Arancione",
                 glm::vec3(1.25f, 5.85f, 0.0f), glm::vec3(0.0f, 0.0f, -82.0f),
                 glm::vec3(0.42f, 1.35f, 0.42f),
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
               glm::vec3(0.0f, 0.25f, 0.0f), glm::vec3(0.9f, 0.5f, 0.9f),
               glm::vec3(0.72f, 0.74f, 0.76f), glm::vec3(0.20f), 16.0f);
    addShapePart(scene, id, g.cylinder, "Pennone",
                 glm::vec3(0.0f, 3.6f, 0.0f), glm::vec3(0.0f), glm::vec3(0.06f, 3.3f, 0.06f),
                 glm::vec3(0.84f, 0.87f, 0.90f), glm::vec3(0.90f), 110.0f);
    addBoxPart(scene, id, g.cube, "Drappo Bandiera",
               glm::vec3(0.95f, 6.2f, 0.0f), glm::vec3(1.85f, 1.15f, 0.04f),
               flagTex ? glm::vec3(1.0f) : glm::vec3(0.15f, 0.65f, 0.30f),
               glm::vec3(0.15f), 16.0f, flagTex, glm::vec2(1.0f));

    obj.setTRS(worldPos);
    scene.centerObjectPivot(id);
}

void buildBaggageCart(Scene& scene, const AirportGeometries& g, const glm::vec3& worldPos) {
    const std::size_t id = scene.addObject("Carrello Bagagli");
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    addBoxPart(scene, id, g.cube, "Pianale Carrello",
               glm::vec3(0.0f, 0.42f, 0.0f), glm::vec3(2.8f, 0.14f, 1.45f),
               glm::vec3(0.92f, 0.72f, 0.12f), glm::vec3(0.45f), 32.0f);
    // 4 ruote nere opache.
    const float wx[2] = {-1.0f, 1.0f};
    const float wz[2] = {-0.62f, 0.62f};
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 2; ++j)
            addShapePart(scene, id, g.cylinder, "Ruota",
                         glm::vec3(wx[i], 0.22f, wz[j]), glm::vec3(90.0f, 0.0f, 0.0f),
                         glm::vec3(0.22f, 0.10f, 0.22f),
                         glm::vec3(0.10f, 0.10f, 0.12f), glm::vec3(0.12f), 12.0f);

    // Valigie di colori e finiture diverse.
    addBoxPart(scene, id, g.cube, "Valigia Rossa",
               glm::vec3(-0.75f, 0.74f, 0.0f), glm::vec3(0.85f, 0.50f, 0.62f),
               glm::vec3(0.82f, 0.16f, 0.18f), glm::vec3(0.65f), 56.0f);
    addBoxPart(scene, id, g.cube, "Valigia Blu",
               glm::vec3(0.25f, 0.78f, -0.15f), glm::vec3(0.75f, 0.58f, 0.56f),
               glm::vec3(0.14f, 0.34f, 0.72f), glm::vec3(0.70f), 64.0f);
    addBoxPart(scene, id, g.cube, "Valigia Verde",
               glm::vec3(0.95f, 0.68f, 0.18f), glm::vec3(0.55f, 0.38f, 0.48f),
               glm::vec3(0.16f, 0.58f, 0.34f), glm::vec3(0.35f), 24.0f);

    obj.setTRS(worldPos, glm::vec3(0.0f, 18.0f, 0.0f));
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

    // 4 lati del perimetro percorribile: X in [-34, 34], Z in [-28, 24].
    // Lato Nord (affaccio sulla pista, Z = -28).
    addBoxPart(scene, id, g.cube, "Barriera Nord Superiore",
               glm::vec3(0.0f, 1.35f, -28.0f), glm::vec3(68.2f, 0.12f, 0.14f),
               railCol, glm::vec3(0.60f), 48.0f, nullptr, glm::vec2(1.0f), true);
    addBoxPart(scene, id, g.cube, "Barriera Nord Inferiore",
               glm::vec3(0.0f, 0.65f, -28.0f), glm::vec3(68.2f, 0.12f, 0.14f),
               railCol, glm::vec3(0.60f), 48.0f, nullptr, glm::vec2(1.0f), false);

    // Lato Sud (Z = +24).
    addBoxPart(scene, id, g.cube, "Barriera Sud",
               glm::vec3(0.0f, 1.15f, 24.0f), glm::vec3(68.2f, 1.8f, 0.20f),
               postCol, glm::vec3(0.25f), 20.0f, nullptr, glm::vec2(1.0f), true);

    // Lato Ovest (X = -34) e Lato Est (X = +34).
    addBoxPart(scene, id, g.cube, "Barriera Ovest",
               glm::vec3(-34.0f, 1.15f, -2.0f), glm::vec3(0.20f, 1.8f, 52.2f),
               postCol, glm::vec3(0.25f), 20.0f, nullptr, glm::vec2(1.0f), true);
    addBoxPart(scene, id, g.cube, "Barriera Est",
               glm::vec3(34.0f, 1.15f, -2.0f), glm::vec3(0.20f, 1.8f, 52.2f),
               postCol, glm::vec3(0.25f), 20.0f, nullptr, glm::vec2(1.0f), true);

    // Paletti decorativi lungo il lato Nord (riutilizzo della stessa geometria).
    for (int x = -34; x <= 34; x += 4) {
        addBoxPart(scene, id, g.cube, "Paletto Nord",
                   glm::vec3(static_cast<float>(x), 0.85f, -28.0f),
                   glm::vec3(0.14f, 1.7f, 0.14f),
                   postCol, glm::vec3(0.65f), 64.0f, nullptr, glm::vec2(1.0f), false);
    }
}

void buildSafetyCones(Scene& scene, const AirportGeometries& g) {
    // Riutilizza la geometria condivisa del cono per piu' istanze di sicurezza sul piazzale.
    const glm::vec3 positions[] = {
        {-8.6f, 0.0f, -13.6f},
        {-8.6f, 0.0f,  -6.4f},
        {-2.0f, 0.0f,  -3.5f},
        { 9.2f, 0.0f,  -3.5f},
        { 9.2f, 0.0f, -13.5f}
    };
    const std::size_t id = scene.addObject("Coni di Sicurezza");
    Object& obj = scene.object(id);
    obj.collidable = false;
    for (int i = 0; i < 5; ++i) {
        addShapePart(scene, id, g.cone, "Cono " + std::to_string(i + 1),
                     positions[i] + glm::vec3(0.0f, 0.42f, 0.0f),
                     glm::vec3(0.0f), glm::vec3(0.26f, 0.42f, 0.26f),
                     glm::vec3(0.98f, 0.36f, 0.05f), glm::vec3(0.40f), 32.0f,
                     nullptr, glm::vec2(1.0f), false);
    }
}

// =============================================================================
// 10. SEGNAPOSTO PROCEDURALI PER GLI SLOT OBJ (SOSTITUIBILI CON I TUOI .OBJ!)
// =============================================================================
void buildPlaceholderAirplane(Scene& scene, const AirportGeometries& g,
                              const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject("Aereo Regionale (Segnaposto OBJ)");
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    const glm::vec3 fuselageWhite(0.94f, 0.96f, 0.98f);
    const glm::vec3 liveryBlue(0.08f, 0.36f, 0.76f);
    const glm::vec3 metalGrey(0.68f, 0.72f, 0.78f);
    const glm::vec3 darkGlass(0.10f, 0.20f, 0.32f);

    // Fusoliera lucida.
    addShapePart(scene, id, g.cylinder, "Fusoliera",
                 glm::vec3(0.0f, 1.95f, 0.0f), glm::vec3(90.0f, 0.0f, 0.0f),
                 glm::vec3(0.95f, 4.8f, 0.95f),
                 fuselageWhite, glm::vec3(0.95f), 80.0f);
    // Muso aerodinamico.
    addShapePart(scene, id, g.cone, "Muso",
                 glm::vec3(0.0f, 1.95f, -5.85f), glm::vec3(-90.0f, 0.0f, 0.0f),
                 glm::vec3(0.95f, 1.25f, 0.95f),
                 fuselageWhite, glm::vec3(0.95f), 96.0f);
    // Finestrino cabina piloti.
    addShapePart(scene, id, g.sphere, "Vetrata Cockpit",
                 glm::vec3(0.0f, 2.38f, -4.6f), glm::vec3(0.0f),
                 glm::vec3(0.75f, 0.45f, 0.95f),
                 darkGlass, glm::vec3(1.0f), 128.0f);
    // Ali principali.
    addBoxPart(scene, id, g.cube, "Ali Principali",
               glm::vec3(0.0f, 1.75f, -0.3f), glm::vec3(11.6f, 0.24f, 2.1f),
               metalGrey, glm::vec3(0.85f), 72.0f);
    // Impennaggio di coda (verticale blu + stabilizzatori orizzontali).
    addBoxPart(scene, id, g.cube, "Deriva Verticale",
               glm::vec3(0.0f, 3.45f, 4.1f), glm::vec3(0.24f, 2.35f, 1.65f),
               liveryBlue, glm::vec3(0.75f), 64.0f);
    addBoxPart(scene, id, g.cube, "Stabilizzatore Orizzontale",
               glm::vec3(0.0f, 2.35f, 4.35f), glm::vec3(4.2f, 0.16f, 1.1f),
               liveryBlue, glm::vec3(0.75f), 64.0f);
    // Due turbine sotto le ali.
    addShapePart(scene, id, g.cylinder, "Motore Sinistro",
                 glm::vec3(-2.6f, 1.22f, -0.5f), glm::vec3(90.0f, 0.0f, 0.0f),
                 glm::vec3(0.46f, 1.05f, 0.46f),
                 liveryBlue, glm::vec3(0.90f), 96.0f);
    addShapePart(scene, id, g.cylinder, "Motore Destro",
                 glm::vec3(2.6f, 1.22f, -0.5f), glm::vec3(90.0f, 0.0f, 0.0f),
                 glm::vec3(0.46f, 1.05f, 0.46f),
                 liveryBlue, glm::vec3(0.90f), 96.0f);
    // Carrelli d'atterraggio.
    addShapePart(scene, id, g.cylinder, "Carrello Anteriore",
                 glm::vec3(0.0f, 0.55f, -3.6f), glm::vec3(0.0f), glm::vec3(0.10f, 0.55f, 0.10f),
                 glm::vec3(0.20f), glm::vec3(0.50f), 32.0f);
    addShapePart(scene, id, g.cylinder, "Carrello Sinistro",
                 glm::vec3(-1.45f, 0.55f, 0.2f), glm::vec3(0.0f), glm::vec3(0.12f, 0.55f, 0.12f),
                 glm::vec3(0.20f), glm::vec3(0.50f), 32.0f);
    addShapePart(scene, id, g.cylinder, "Carrello Destro",
                 glm::vec3(1.45f, 0.55f, 0.2f), glm::vec3(0.0f), glm::vec3(0.12f, 0.55f, 0.12f),
                 glm::vec3(0.20f), glm::vec3(0.50f), 32.0f);

    obj.setTRS(worldPos, glm::vec3(0.0f, rotY, 0.0f));
    scene.centerObjectPivot(id);
}

void buildPlaceholderHelicopter(Scene& scene, const AirportGeometries& g,
                                const glm::vec3& worldPos, float rotY) {
    const std::size_t id = scene.addObject("Elicottero (Segnaposto OBJ)");
    Object& obj = scene.object(id);
    obj.collidable = true;
    obj.colliderPerPart = false;

    const glm::vec3 rescueRed(0.84f, 0.16f, 0.16f);
    const glm::vec3 darkGlass(0.12f, 0.25f, 0.38f);
    const glm::vec3 metal(0.25f, 0.28f, 0.32f);

    // Cabina arrotondata lucida.
    addShapePart(scene, id, g.sphere, "Cabina Elicottero",
                 glm::vec3(0.0f, 1.45f, 0.0f), glm::vec3(0.0f), glm::vec3(1.15f, 0.95f, 1.95f),
                 rescueRed, glm::vec3(0.95f), 72.0f);
    addShapePart(scene, id, g.sphere, "Cupola Vetro",
                 glm::vec3(0.0f, 1.62f, -0.95f), glm::vec3(0.0f), glm::vec3(0.92f, 0.68f, 1.05f),
                 darkGlass, glm::vec3(1.0f), 128.0f);
    // Trave di coda.
    addShapePart(scene, id, g.cylinder, "Trave di Coda",
                 glm::vec3(0.0f, 1.55f, 2.75f), glm::vec3(90.0f, 0.0f, 0.0f),
                 glm::vec3(0.22f, 1.75f, 0.22f),
                 rescueRed, glm::vec3(0.80f), 64.0f);
    // Albero e pale rotore principale.
    addShapePart(scene, id, g.cylinder, "Albero Rotore",
                 glm::vec3(0.0f, 2.65f, 0.0f), glm::vec3(0.0f), glm::vec3(0.10f, 0.38f, 0.10f),
                 metal, glm::vec3(0.80f), 96.0f);
    addBoxPart(scene, id, g.cube, "Pale Rotore 1",
               glm::vec3(0.0f, 2.98f, 0.0f), glm::vec3(6.4f, 0.06f, 0.28f),
               metal, glm::vec3(0.75f), 64.0f);
    addBoxPart(scene, id, g.cube, "Pale Rotore 2",
               glm::vec3(0.0f, 2.98f, 0.0f), glm::vec3(0.28f, 0.06f, 6.4f),
               metal, glm::vec3(0.75f), 64.0f);
    // Pattini d'atterraggio.
    addBoxPart(scene, id, g.cube, "Pattino Sinistro",
               glm::vec3(-0.92f, 0.14f, 0.0f), glm::vec3(0.14f, 0.14f, 3.2f),
               metal, glm::vec3(0.70f), 48.0f);
    addBoxPart(scene, id, g.cube, "Pattino Destro",
               glm::vec3(0.92f, 0.14f, 0.0f), glm::vec3(0.14f, 0.14f, 3.2f),
               metal, glm::vec3(0.70f), 48.0f);

    obj.setTRS(worldPos, glm::vec3(0.0f, rotY, 0.0f));
    scene.centerObjectPivot(id);
}

} // namespace

bool AirportBuilder::loadObjSlot(Scene& scene,
                                 TextureLibrary& textures,
                                 const std::string& path,
                                 const glm::vec3& position,
                                 const glm::vec3& rotationDeg,
                                 const glm::vec3& scale,
                                 const std::string& displayName) {
    if (!std::filesystem::exists(path)) return false;
    try {
        const std::size_t before = scene.objectCount();
        ObjLoader::loadInto(scene, textures, path, true);
        if (scene.objectCount() > before) {
            Object& obj = scene.object(before);
            if (!displayName.empty()) obj.name = displayName;
            obj.collidable = true;
            obj.colliderPerPart = false;
            obj.setTRS(position, rotationDeg, scale);
            return true;
        }
    } catch (const std::exception& e) {
        std::cerr << "[OBJ] Impossibile caricare " << path << ": " << e.what() << '\n';
    }
    return false;
}

void AirportBuilder::build(Scene& scene,
                           TextureLibrary& textures,
                           CollisionSystem& collisions,
                           const AirportGeometries& g) {
    // Caricamento sicuro di tutte le texture 2D dell'aeroporto (percorsi relativi).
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

    // 1. Terreno, piazzale, pista.
    buildGroundAndRunway(scene, g, grassTex, apronTex, runwayTex);

    // 2. Terminal Passeggeri (Sud) e arredi interni collidibili.
    buildTerminal(scene, g, termFloorTex, termWallTex, brickTex, hazardTex, departuresTex);
    buildCheckInDesk(scene, g, hazardTex, glm::vec3(-6.4f, 0.0f, 15.6f));
    buildWaitingBench(scene, g, "Panchina Attesa 1", glm::vec3(6.6f, 0.0f, 17.2f), 90.0f);
    buildWaitingBench(scene, g, "Panchina Attesa 2", glm::vec3(6.6f, 0.0f, 13.4f), 90.0f);

    // 3. Hangar Aeronautico (Ovest), Vetrina Speculare e Banco Manutenzione.
    buildHangar(scene, g, hangarFlrTex, corrugatedTex, hazardTex);
    buildSpecularShowcase(scene, g, hazardTex, glm::vec3(-16.0f, 0.0f, -10.5f));
    buildMaintenanceBench(scene, g, glm::vec3(-24.2f, 0.0f, -4.2f));

    // 4. Torre di Controllo ATC (Est).
    buildControlTower(scene, g, termWallTex, brickTex, glm::vec3(21.5f, 0.0f, -12.0f));

    // 5. Oggetti composti sul piazzale (Torri faro, Manica a vento, Bandiera, Carrello, Coni).
    buildFloodlightTower(scene, g, "Torre Faro Hangar", glm::vec3(-7.6f, 0.0f, -1.6f), 45.0f);
    buildFloodlightTower(scene, g, "Torre Faro Terminal", glm::vec3(13.5f, 0.0f, 4.8f), -135.0f);
    buildWindsock(scene, g, glm::vec3(27.0f, 0.0f, -22.5f));
    buildFlagpole(scene, g, flagTex, glm::vec3(8.5f, 0.0f, 6.2f));
    buildBaggageCart(scene, g, glm::vec3(12.2f, 0.0f, -2.2f));
    buildSafetyCones(scene, g);

    // 6. Recinzioni fisiche perimetrali + limiti mondo del CollisionSystem.
    buildPerimeterFences(scene, g);
    collisions.setWorldBounds(-33.8f, 33.8f, -27.8f, 23.8f);

    // 7. Slot modelli OBJ (se presenti in models/, vengono caricati automaticamente;
    //    altrimenti vengono mostrati i segnaposto procedurali composti).
    if (!loadObjSlot(scene, textures, "models/aereo.obj",
                     glm::vec3(3.5f, 2.2f, -8.5f),
                     glm::vec3(0.0f, -25.0f, 0.0f),
                     glm::vec3(5.5f), "Aereo Regionale (OBJ)")) {
        buildPlaceholderAirplane(scene, g, glm::vec3(3.5f, 0.0f, -8.5f), -25.0f);
    }

    if (!loadObjSlot(scene, textures, "models/elicottero.obj",
                     glm::vec3(-22.5f, 1.5f, -12.5f),
                     glm::vec3(0.0f, 75.0f, 0.0f),
                     glm::vec3(3.2f), "Elicottero Hangar (OBJ)")) {
        buildPlaceholderHelicopter(scene, g, glm::vec3(-22.5f, 0.0f, -12.5f), 75.0f);
    }

    // Costruzione iniziale di tutti gli AABB di collisione.
    collisions.rebuildFromScene(scene);
}

void AirportBuilder::applyViewpointPreset(Camera& camera, int presetIndex, float eyeHeight) {
    camera.fovDegrees = 55.0f;
    switch (presetIndex) {
        case 1: // Piazzale / Aereo / Torre
            camera.position = glm::vec3(0.0f, eyeHeight, 4.5f);
            camera.target   = glm::vec3(2.5f, eyeHeight + 0.3f, -8.5f);
            break;
        case 2: // Ingresso Hangar / Vetrina Shading & Blinn-Phong
            camera.position = glm::vec3(-10.8f, eyeHeight, -10.5f);
            camera.target   = glm::vec3(-16.0f, eyeHeight + 0.1f, -10.5f);
            break;
        case 3: // Vista Torre di Controllo ATC
            camera.position = glm::vec3(11.5f, eyeHeight, -5.5f);
            camera.target   = glm::vec3(21.5f, 7.5f, -12.0f);
            break;
        case 0: // Ingresso Terminal (stato iniziale della visita)
        default:
            camera.position = glm::vec3(0.0f, eyeHeight, 17.5f);
            camera.target   = glm::vec3(0.0f, eyeHeight, 5.0f);
            break;
    }
}
