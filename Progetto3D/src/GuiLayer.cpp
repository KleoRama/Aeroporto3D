#include "GuiLayer.h"
#include "Renderer.h"
#include "ObjLoader.h"
#include "Texture2D.h"
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <glm/common.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <exception>
#include <filesystem>
#include <cstdint>
#include <stdexcept>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>
#pragma comment(lib, "Comdlg32.lib")
#endif

namespace {
#ifdef _WIN32
std::filesystem::path findAssetFolder(const std::string& folderName) {
    std::filesystem::path base = std::filesystem::current_path();
    for (int level = 0; level < 6; ++level) {
        const auto candidate = base / folderName;
        if (std::filesystem::is_directory(candidate))
            return std::filesystem::absolute(candidate);
        if (!base.has_parent_path() || base == base.parent_path()) break;
        base = base.parent_path();
    }
    return {};
}

std::string pickFile(const wchar_t* filter, const wchar_t* ext,
                     const std::string& initialFolder) {
    wchar_t fileName[32768] = L"";
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = GetActiveWindow();
    dialog.lpstrFilter = filter;
    dialog.lpstrFile = fileName;
    dialog.nMaxFile = 32768;
    dialog.lpstrDefExt = ext;

    const std::filesystem::path directory = findAssetFolder(initialFolder);
    const std::wstring directoryW = directory.wstring();
    if (!directory.empty()) dialog.lpstrInitialDir = directoryW.c_str();

    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST |
                   OFN_EXPLORER | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog)) return {};

    const int bytes = WideCharToMultiByte(
        CP_UTF8, 0, fileName, -1, nullptr, 0, nullptr, nullptr);
    if (bytes <= 1) return {};

    std::string result(static_cast<std::size_t>(bytes), '\0');
    if (!WideCharToMultiByte(CP_UTF8, 0, fileName, -1,
                             &result[0], bytes, nullptr, nullptr)) return {};
    result.pop_back();
    return result;
}
#endif

bool copyPath(char* dst, std::size_t capacity, const std::string& value) {
    if (value.empty() || value.size() >= capacity) return false;
    std::copy(value.begin(), value.end(), dst);
    dst[value.size()] = '\0';
    return true;
}

const char* shadingModeName(int mode) {
    switch (mode) {
        case 0: return "Flat";
        case 1: return "Gouraud";
        default: return "Phong";
    }
}

const char* specularModelName(int model) {
    return model == 1 ? "Blinn-Phong" : "Phong";
}
} // namespace

GuiLayer::GuiLayer(GLFWwindow* window, Scene& scene,
                   const std::array<std::size_t, 7>& geometryIds, TextureLibrary& textures)
    : scene_(scene), textures_(textures), geometryIds_(geometryIds) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGui::GetStyle().WindowRounding = 6.0f;
    ImGui::GetStyle().FrameRounding = 4.0f;
#ifdef _WIN32
    if (std::filesystem::exists("C:/Windows/Fonts/segoeui.ttf")) {
        ImGui::GetIO().Fonts->AddFontFromFileTTF("C:/Windows/Fonts/segoeui.ttf", 18.0f);
    }
#endif
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330 core");
}

GuiLayer::~GuiLayer() {
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
}

void GuiLayer::beginFrame() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
}

void GuiLayer::render() {
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

bool GuiLayer::editTransform(Transform& t) {
    bool changed = ImGui::DragFloat3("Traslazione (X,Y,Z)", &t.position.x, 0.05f);
    changed |= ImGui::DragFloat3("Rotazione XYZ (gradi)", &t.rotation.x, 0.5f);
    if (ImGui::DragFloat3("Scala (X,Y,Z)", &t.scale.x, 0.02f)) {
        t.scale = glm::max(t.scale, glm::vec3(0.001f));
        changed = true;
    }
    if (changed) t.updateModelMatrix();

    if (ImGui::TreeNode("Matrice di modellazione 4x4")) {
        for (int r = 0; r < 4; ++r)
            ImGui::Text("% .3f  % .3f  % .3f  % .3f",
                        t.modelMatrix[0][r], t.modelMatrix[1][r],
                        t.modelMatrix[2][r], t.modelMatrix[3][r]);
        ImGui::TreePop();
    }
    return changed;
}

void GuiLayer::drawVisitAndRenderingTab(Renderer& renderer,
                                        const VisitHudState& hudState) {
    const float fps = ImGui::GetIO().Framerate;
    const float ms  = (fps > 0.001f) ? (1000.0f / fps) : 0.0f;
    const ImVec4 fpsCol = (fps >= 50.0f) ? ImVec4(0.35f, 0.95f, 0.45f, 1.0f)
                        : (fps >= 30.0f) ? ImVec4(1.00f, 0.85f, 0.30f, 1.0f)
                                         : ImVec4(1.00f, 0.35f, 0.30f, 1.0f);
    ImGui::TextColored(fpsCol, "Framerate: %.1f FPS  (%.2f ms/frame)", fps, ms);

    ImGui::SeparatorText("Modalita' applicazione");
    int modeIdx = visitMode_ ? 0 : 1;
    if (ImGui::RadioButton("Visita 1a Persona (Collisioni)", &modeIdx, 0))
        setVisitMode(true);
    ImGui::SameLine();
    if (ImGui::RadioButton("Editor 3D", &modeIdx, 1))
        setVisitMode(false);

    if (visitMode_) {
        if (ImGui::Button(hudState.mouseCaptured
                              ? "Rilascia cursore (F6 / ESC)"
                              : "Cattura mouse FPS (F6)")) {
            toggleCaptureRequested_ = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Ripristina visita (Home)")) {
            resetRequested_ = true;
        }
        ImGui::TextWrapped("Comandi visita: WASD sposta, Shift corri, Tasto Destro trascina (o F6 / Frecce) per ruotare la vista.");
    } else {
        if (ImGui::Button("Ripristina stato iniziale (Home)")) {
            resetRequested_ = true;
        }
        ImGui::TextWrapped("Modalita' Editor attiva: F5 quattro viste, click seleziona, G sposta, 1/2/3 assi, T/R/H TRS.");
    }

    ImGui::SeparatorText("Punti di vista rapidi (Visita)");
    if (ImGui::Button("Terminal"))     teleportPresetRequested_ = 0;
    ImGui::SameLine();
    if (ImGui::Button("Piazzale"))     teleportPresetRequested_ = 1;
    ImGui::SameLine();
    if (ImGui::Button("Hangar/Vetrina")) teleportPresetRequested_ = 2;
    ImGui::SameLine();
    if (ImGui::Button("Torre"))        teleportPresetRequested_ = 3;

    // -------------------------------------------------------------------------
    // SEPARAZIONE NETTA tra Modalita' di Shading e Modello Speculare (Req. 5.3)
    // -------------------------------------------------------------------------
    ImGui::SeparatorText("1) Modalita' di Shading (Pipeline)");
    bool useGlobal = renderer.useGlobalShading();
    if (ImGui::Checkbox("Applica shading globale a tutta la scena", &useGlobal))
        renderer.setUseGlobalShading(useGlobal);

    int shading = renderer.globalShadingMode();
    if (ImGui::RadioButton("Flat (faccia)", &shading, 0))    renderer.setGlobalShadingMode(0);
    ImGui::SameLine();
    if (ImGui::RadioButton("Gouraud (vertici)", &shading, 1)) renderer.setGlobalShadingMode(1);
    ImGui::SameLine();
    if (ImGui::RadioButton("Phong (frammento)", &shading, 2)) renderer.setGlobalShadingMode(2);

    ImGui::SeparatorText("2) Modello Speculare (Illuminazione)");
    int specModel = renderer.specularModel();
    if (ImGui::RadioButton("Phong (R . V)", &specModel, 0))
        renderer.setSpecularModel(0);
    ImGui::SameLine();
    if (ImGui::RadioButton("Blinn-Phong (N . H)", &specModel, 1))
        renderer.setSpecularModel(1);

    ImGui::SeparatorText("Confronto e Visualizzazione");
    bool lighting = renderer.globalLightingEnabled();
    if (ImGui::Checkbox("Illuminazione", &lighting))
        renderer.setGlobalLightingEnabled(lighting);
    ImGui::SameLine();
    bool texturesOn = renderer.globalTexturesEnabled();
    if (ImGui::Checkbox("Texture 2D", &texturesOn))
        renderer.setGlobalTexturesEnabled(texturesOn);
    ImGui::SameLine();
    ImGui::Checkbox("Skybox", &showCubemap_);

    ImGui::Checkbox("Wireframe", &wireframe_);
    ImGui::SameLine();
    bool showCol = renderer.showColliders();
    if (ImGui::Checkbox("Mostra AABB collisioni", &showCol))
        renderer.setShowColliders(showCol);

    bool showMarkers = renderer.showLightMarker();
    if (ImGui::Checkbox("Marcatori luci", &showMarkers))
        renderer.setShowLightMarker(showMarkers);
    ImGui::SameLine();
    ImGui::Checkbox("HUD a schermo", &showHud_);

    // -------------------------------------------------------------------------
    // SORGENTE LUMINOSA 1 (Sole diurno) - 3 controlli distinti X, Y, Z
    // -------------------------------------------------------------------------
    ImGui::SeparatorText("Sorgente Luminosa 1 (Sole)");
    LightSource& l1 = renderer.light(0);
    ImGui::Checkbox("Attiva Luce 1", &l1.enabled);
    ImGui::SliderFloat("Luce 1 - X", &l1.position.x, -130.0f, 130.0f, "%.1f");
    ImGui::SliderFloat("Luce 1 - Y", &l1.position.y, 2.0f, 130.0f, "%.1f");
    ImGui::SliderFloat("Luce 1 - Z", &l1.position.z, -130.0f, 130.0f, "%.1f");
    if (ImGui::TreeNode("Parametri avanzati Luce 1")) {
        ImGui::ColorEdit3("Colore##L1", &l1.color.x);
        ImGui::SliderFloat("Ambientale##L1", &l1.ambientIntensity, 0.0f, 0.6f);
        ImGui::SliderFloat("Diffusa##L1", &l1.diffuseIntensity, 0.0f, 1.5f);
        ImGui::SliderFloat("Speculare##L1", &l1.specularIntensity, 0.0f, 1.5f);
        ImGui::TreePop();
    }

    // -------------------------------------------------------------------------
    // SORGENTE LUMINOSA 2 (Faro regolabile) - 3 controlli distinti X, Y, Z (Req 7.2)
    // -------------------------------------------------------------------------
    ImGui::SeparatorText("Sorgente Luminosa 2 (Faro mobile)");
    LightSource& l2 = renderer.light(1);
    ImGui::Checkbox("Attiva Luce 2", &l2.enabled);
    ImGui::SliderFloat("Luce 2 - X", &l2.position.x, -92.0f, 92.0f, "%.2f");
    ImGui::SliderFloat("Luce 2 - Y", &l2.position.y, 0.5f, 35.0f, "%.2f");
    ImGui::SliderFloat("Luce 2 - Z", &l2.position.z, -80.0f, 50.0f, "%.2f");
    if (ImGui::Button("Centra Luce 2 sulla Vetrina Hangar")) {
        l2.position = glm::vec3(-61.5f, 4.2f, -7.0f);
        l2.enabled = true;
    }
    if (ImGui::TreeNode("Parametri avanzati Luce 2")) {
        ImGui::ColorEdit3("Colore##L2", &l2.color.x);
        ImGui::SliderFloat("Ambientale##L2", &l2.ambientIntensity, 0.0f, 0.6f);
        ImGui::SliderFloat("Diffusa##L2", &l2.diffuseIntensity, 0.0f, 1.5f);
        ImGui::SliderFloat("Speculare##L2", &l2.specularIntensity, 0.0f, 1.5f);
        ImGui::TreePop();
    }

    ImGui::Separator();
    if (ImGui::Button("Chiudi applicazione")) {
        exitRequested_ = true;
    }
}

void GuiLayer::drawEditorSceneTab(Renderer& renderer, bool moveMode, bool moving) {
    ImGui::ColorEdit4("Sfondo (senza skybox)", &background_.x);
    ImGui::Checkbox("Mostra anchor", &showAnchor_);
    float anchorPixels = renderer.anchorSizePixels();
    if (ImGui::SliderFloat("Dimensione anchor (pixel)", &anchorPixels, 3.0f, 35.0f, "%.0f"))
        renderer.setAnchorSizePixels(anchorPixels);
    ImGui::Checkbox("Navigazione mouse (orbit in Editor)", &navigationMode_);
    float radius = renderer.lightMarkerRadius();
    if (ImGui::SliderFloat("Raggio marcatori luce", &radius, 0.05f, 1.5f))
        renderer.setLightMarkerRadius(radius);

    ImGui::Separator();
    ImGui::Text("G (spostamento mouse): %s", moveMode ? "ATTIVO" : "disattivo");
    if (moving) ImGui::TextUnformatted("Trascinamento oggetto in corso...");
    ImGui::TextWrapped("Comandi Editor: F5 quattro viste | Click seleziona | 1/2/3 assi | T/R/H TRS | G + mouse sposta | DEL elimina | ESC annulla.");
    ImGui::Text("Operazione: %s | asse %s", operation_.c_str(), axis_.c_str());
}

void GuiLayer::drawObjectEditor() {
    if (selected_ < 0 ||
        static_cast<std::size_t>(selected_) >= scene_.objectCount()) {
        ImGui::TextWrapped("Passa in modalita' Editor e clicca un oggetto nella scena per ispezionarne trasformazioni e parti.");
    }
    if (ImGui::CollapsingHeader("Crea o importa nuovi oggetti")) {
        ImGui::SeparatorText("Aggiungi primitiva");
        const char* names[] = {"Cubo", "Piano", "Piramide", "Sfera", "Toro", "Cilindro", "Cono"};
        ImGui::Combo("Geometria", &type_, names, 7);
        if (ImGui::Button("Aggiungi oggetto")) {
            const std::string name = std::string(names[type_]) + " " + std::to_string(++counters_[type_]);
            const std::size_t id = scene_.addInstance(geometryIds_[type_], name);
            Object& createdObject = scene_.object(scene_.ownerOf(id));
            createdObject.position = glm::vec3(0, 1, 0);
            createdObject.collidable = true;
            createdObject.updateModelMatrix();
            scene_.centerObjectPivot(scene_.ownerOf(id));
            Instance& part = scene_.instance(id);
            part.material.lighting = true;
            part.material.shadingMode = 2;
            setSelected(static_cast<int>(scene_.objectCount() - 1));
            partIndex_ = 0;
        }
        ImGui::SeparatorText("Importazione OBJ");
        ImGui::InputText("Percorso OBJ", modelPath_, sizeof(modelPath_));
#ifdef _WIN32
        ImGui::SameLine();
        if (ImGui::Button("Sfoglia OBJ")) {
            const wchar_t filter[] = L"OBJ (*.obj)\0*.obj\0Tutti (*.*)\0*.*\0";
            if (!copyPath(modelPath_, sizeof(modelPath_), pickFile(filter, L"obj", "models")))
                message_ = "File non selezionato o percorso troppo lungo";
        }
#endif
        ImGui::Checkbox("Normalizza", &normalizeObj_);
        if (ImGui::Button("Importa OBJ")) {
            try {
                if (!modelPath_[0]) throw std::runtime_error("Selezionare un file OBJ");
                const std::size_t before = scene_.objectCount();
                ObjLoader::loadInto(scene_, textures_, modelPath_, normalizeObj_);
                if (scene_.objectCount() > before) setSelected(static_cast<int>(before));
                message_ = "Importazione OBJ completata (collisione AABB attiva)";
            } catch (const std::exception& e) {
                message_ = e.what();
            }
        }
    }

    if (selected_ < 0 || static_cast<std::size_t>(selected_) >= scene_.objectCount()) return;
    Object& obj = scene_.object(static_cast<std::size_t>(selected_));
    ImGui::SeparatorText("Object selezionato");
    ImGui::Text("%s: %d mesh", obj.name.c_str(), static_cast<int>(obj.instances.size()));
    ImGui::Checkbox("Visibile##object", &obj.visible);
    ImGui::SameLine();
    ImGui::Checkbox("Selezionabile##object", &obj.selectable);
    ImGui::Checkbox("Collidibile##object", &obj.collidable);
    ImGui::SameLine();
    ImGui::Checkbox("Collider per parte##object", &obj.colliderPerPart);
    editTransform(obj);
    ImGui::Text("Pivot locale: %.2f, %.2f, %.2f", obj.pivot.x, obj.pivot.y, obj.pivot.z);
    if (ImGui::Button("Centra pivot sulla geometria")) {
        if (!scene_.centerObjectPivot(static_cast<std::size_t>(selected_)))
            message_ = "Impossibile calcolare il pivot: geometria non disponibile";
    }
    ImGui::SeparatorText("Parti dell'oggetto");
    for (std::size_t k = 0; k < obj.instances.size(); ++k) {
        ImGui::PushID(static_cast<int>(k));
        if (ImGui::Selectable(obj.instances[k].name.c_str(),
                              highlightedPart_ == static_cast<int>(k))) {
            partIndex_ = static_cast<int>(k);
            highlightedPart_ = static_cast<int>(k);
        }
        ImGui::PopID();
    }
    if (!obj.instances.empty()) {
        partIndex_ = std::min(partIndex_, static_cast<int>(obj.instances.size() - 1));
        ImGui::SeparatorText("Trasformazione della parte");
        Instance& part = obj.instances[static_cast<std::size_t>(partIndex_)];
        ImGui::PushID("PartTransform");
        ImGui::Checkbox("Visibile", &part.visible);
        ImGui::SameLine();
        ImGui::Checkbox("Parte collidibile", &part.collidable);
        editTransform(part);
        ImGui::PopID();
    }
    if (ImGui::Button("Elimina Object completo")) {
        scene_.removeObject(static_cast<std::size_t>(selected_));
        clearSelection();
        partIndex_ = 0;
    }
}

void GuiLayer::drawMaterials() {
    if (selected_ < 0 || static_cast<std::size_t>(selected_) >= scene_.objectCount()) {
        ImGui::TextWrapped("Passa in modalita' Editor e clicca un oggetto nella scena per modificarne il materiale.");
        return;
    }
    Object& obj = scene_.object(static_cast<std::size_t>(selected_));
    if (obj.instances.empty()) return;
    partIndex_ = std::min(partIndex_, static_cast<int>(obj.instances.size() - 1));
    Instance& part = obj.instances[static_cast<std::size_t>(partIndex_)];
    ImGui::Text("Materiale di %s", part.name.c_str());
    ImGui::Checkbox("Colore uniforme", &part.useUniformColor);
    ImGui::ColorEdit3("Colore istanza", &part.color.x);
    Material& m = part.material;
    ImGui::Checkbox("Illuminazione", &m.lighting);
    const char* modes[] = {"Flat", "Gouraud", "Phong"};
    ImGui::Combo("Shading parte", &m.shadingMode, modes, 3);
    ImGui::ColorEdit3("Diffuso", &m.diffuseColor.x);
    ImGui::ColorEdit3("Speculare", &m.specularColor.x);
    ImGui::SliderFloat("Shininess", &m.shininess, 1.0f, 256.0f);
    ImGui::DragFloat2("Ripetizione UV", &m.uvTiling.x, 0.05f, 0.1f, 40.0f);
    m.uvTiling = glm::clamp(m.uvTiling, glm::vec2(0.1f), glm::vec2(40.0f));
    ImGui::Checkbox("Usa texture", &m.useTexture);
    ImGui::InputText("Texture PNG/JPG", texturePath_, sizeof(texturePath_));
#ifdef _WIN32
    ImGui::SameLine();
    if (ImGui::Button("Sfoglia texture")) {
        const wchar_t filter[] = L"Immagini (*.png;*.jpg)\0*.png;*.jpg;*.jpeg\0Tutti (*.*)\0*.*\0";
        const std::string chosen = pickFile(filter, L"png", "textures");
        if (!chosen.empty()) {
            if (copyPath(texturePath_, sizeof(texturePath_), chosen)) {
                try {
                    previewTexture_ = textures_.load(chosen);
                    message_ = "Texture selezionata: premere Carica texture per applicarla";
                } catch (const std::exception& e) {
                    previewTexture_.reset();
                    message_ = e.what();
                }
            } else {
                previewTexture_.reset();
                message_ = "Percorso texture troppo lungo";
            }
        }
    }
#endif
    if (previewTexture_) {
        ImGui::TextUnformatted("Anteprima texture selezionata:");
        ImGui::Image((ImTextureID)(intptr_t)previewTexture_->id(),
                     ImVec2(140.0f, 140.0f),
                     ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
    }
    if (ImGui::Button("Carica texture")) {
        try {
            if (!texturePath_[0]) throw std::runtime_error("Selezionare una texture");
            m.diffuseTexture = textures_.load(texturePath_);
            previewTexture_ = m.diffuseTexture;
            m.useTexture = true;
            m.diffuseColor = glm::vec3(1);
            message_ = "Texture caricata";
        } catch (const std::exception& e) {
            message_ = e.what();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Rimuovi texture")) {
        m.diffuseTexture.reset();
        m.useTexture = false;
    }
    if (part.hasImportedMaterial && ImGui::Button("Ripristina MTL")) {
        m = part.importedMaterial;
        part.useUniformColor = false;
        part.color = glm::vec3(1);
    }
    if (part.hasOriginalProceduralMaterial && ImGui::Button("Ripristina materiale originale")) {
        m = part.originalProceduralMaterial;
        part.color = part.originalProceduralColor;
        part.useUniformColor = part.originalProceduralUseUniformColor;
    }
    if (ImGui::Button("Applica materiale a tutte le parti")) {
        for (auto& other : obj.instances) other.material = m;
    }
}

void GuiLayer::drawHudOverlay(const Renderer& renderer,
                              const VisitHudState& hudState) {
    if (!showHud_) return;

    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x - 16.0f, 16.0f),
                            ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.72f);

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove;

    if (ImGui::Begin("HUD_Aeroporto", nullptr, flags)) {
        if (visitMode_) {
            ImGui::TextColored(ImVec4(0.45f, 0.92f, 1.0f, 1.0f),
                               "VISITA 1a PERSONA  [Collisioni ATTIVE]");
            ImGui::Text("Pos: (%.1f, %.2f, %.1f)  |  Mouse FPS: %s",
                        hudState.cameraPos.x, hudState.cameraPos.y, hudState.cameraPos.z,
                        hudState.mouseCaptured ? "CATTURATO" : "LIBERO");
        } else {
            ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f),
                               "MODALITA' EDITOR 3D  %s",
                               hudState.fourViews ? "[4 Viste F5]" : "[Vista Singola]");
        }

        const float fps = ImGui::GetIO().Framerate;
        const float ms  = (fps > 0.001f) ? (1000.0f / fps) : 0.0f;
        const ImVec4 fpsCol = (fps >= 50.0f) ? ImVec4(0.35f, 0.95f, 0.45f, 1.0f)
                            : (fps >= 30.0f) ? ImVec4(1.00f, 0.85f, 0.30f, 1.0f)
                                             : ImVec4(1.00f, 0.35f, 0.30f, 1.0f);
        ImGui::TextColored(fpsCol, "FPS: %.1f  (%.1f ms)", fps, ms);
        ImGui::SameLine();
        ImGui::Text("  |  Shading: %s (%s)  |  Speculare: %s",
                    shadingModeName(renderer.globalShadingMode()),
                    renderer.useGlobalShading() ? "globale" : "per-oggetto",
                    specularModelName(renderer.specularModel()));

        if (visitMode_ && hudState.colliding) {
            ImGui::TextColored(ImVec4(1.0f, 0.52f, 0.25f, 1.0f),
                               "COLLISIONE: %s", hudState.hitObstacle.c_str());
        }

        ImGui::Separator();
        if (visitMode_) {
            ImGui::TextUnformatted("WASD: Cammina | Shift: Corri | Tasto Dx / F6 / Frecce: Guarda");
            ImGui::TextUnformatted("TAB: Editor | Home: Reset | F2: Pannello | ESC: Libera/Esci");
        } else {
            ImGui::TextUnformatted("TAB: Visita 1a Persona | F5: 4 Viste | Click: Seleziona | G: Sposta");
            ImGui::TextUnformatted("WASD/QE: Camera | 1/2/3+T/R/H: TRS | F2: Pannello");
        }
    }
    ImGui::End();
}

void GuiLayer::draw(Renderer& renderer, bool moveMode, bool moving,
                    const VisitHudState& hudState) {
    drawHudOverlay(renderer, hudState);

    if (!showPanel_) return;

    ImGui::SetNextWindowPos(ImVec2(14.0f, 14.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(430.0f, 680.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin("Aeroporto 3D - Controlli & Editor");

    if (ImGui::BeginTabBar("Pannelli")) {
        if (ImGui::BeginTabItem("Visita & Luci")) {
            drawVisitAndRenderingTab(renderer, hudState);
            ImGui::EndTabItem();
        }
        const ImGuiTabItemFlags objectTabFlags = selectionTabPending_
            ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
        if (ImGui::BeginTabItem("Oggetti", nullptr, objectTabFlags)) {
            drawObjectEditor();
            ImGui::EndTabItem();
        }
        selectionTabPending_ = false;
        if (ImGui::BeginTabItem("Materiali")) {
            drawMaterials();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Editor")) {
            drawEditorSceneTab(renderer, moveMode, moving);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    if (!message_.empty()) {
        ImGui::Separator();
        ImGui::TextWrapped("%s", message_.c_str());
    }
    ImGui::End();
}
