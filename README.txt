AEROPORTO 3D - PROGETTO 2 COMPUTER GRAPHICS

REQUISITI SOFTWARE E LIBRERIE
-----------------------------
- IDE: Visual Studio 2022
- Librerie incluse in Progetto3D/dependencies_GL_GLFW/:
    * GLFW 3        (gestione finestra, contesto OpenGL e input)
    * GLAD          (caricamento funzioni OpenGL 3.3 Core)
    * Dear ImGui    (interfaccia grafica e HUD)
    * Assimp        (importazione modelli .obj e materiali .mtl)
    * stb_image     (caricamento texture 2D e facce cubemap)
- Pacchetto NuGet:
    * GLM

COMPILAZIONE E AVVIO (Visual Studio 2022)
-----------------------------------------
1. Aprire "Progetto3D.sln" con Visual Studio 2022.
2. Se necessario, ripristinare il pacchetto NuGet di GLM.
3. Impostare la configurazione su "Release" e la piattaforma su "x64".
4. Compilare e avviare il programma con F5 (oppure Ctrl+F5).

CONTROLLI TELECAMERA E NAVIGAZIONE
----------------------------------
- Comandi generali:
    TAB                           : Passa tra modalita' visita 1a Persona (con collisioni) ed Editor 3D
    F2                            : Mostra / nascondi pannello laterale GUI
    Home                          : Ripristina lo stato iniziale della visita (camera, luci, shading)
    ESC                           : Rilascia mouse FPS -> annulla spostamento -> chiude l'applicazione

- Modalita' Visita in Prima Persona (predefinita):
    W, A, S, D                    : Movimento avanti, sinistra, indietro, destra (con collisioni)
    Shift                         : Corsa
    Tasto Destro + Mouse          : Ruota liberamente la visuale (trascinando)
    F6                            : Attiva / disattiva cattura cursore stile FPS
    Frecce direzionali            : Ruota la visuale da tastiera

- Modalita' Editor 3D (premere TAB o F5):
    F5                            : Attiva / disattiva le 4 viste ortografiche + prospettica
    W, A, S, D, Q, E              : Sposta camera (avanti/indietro/laterale/su/giu')
    Frecce direzionali / Mouse Sx : Orbita camera
    Click sinistro                : Seleziona oggetto (picking sull'anchor)
    G + trascinamento mouse       : Sposta l'oggetto selezionato sul piano della vista
    1 / 2 / 3                     : Seleziona asse di trasformazione (X / Y / Z)
    T / R / H                     : Traslazione / Rotazione / Scalatura dell'oggetto selezionato
    Spazio                        : Attiva / disattiva modalita' Wireframe
    CANC (Delete)                 : Elimina l'oggetto selezionato


CONTROLLI DI RENDERING (Pannello GUI - Tab "Visita & Luci")
-----------------------------------------------------------
- Punti di vista rapidi           : Pulsanti "Terminal", "Piazzale", "Hangar/Vetrina", "Torre"
- Modalita' di Shading (pipeline) : Flat (normale di faccia), Gouraud (vertici), Phong (frammento)
                                    + checkbox "Applica shading globale a tutta la scena"
- Modello Speculare               : Phong / Blinn-Phong
- Confronto e visualizzazione     : Checkbox "Illuminazione", "Texture 2D", "Skybox", "Wireframe",
                                    "Mostra AABB collisioni", "Marcatori luci", "HUD a schermo"
- Sorgente Luminosa 1 (Sole)      : Attiva/disattiva, slider X / Y / Z, colore e intensita' (Amb/Diff/Spec)
- Sorgente Luminosa 2 (Faro)      : Attiva/disattiva, slider X / Y / Z, colore e intensita',
                                    pulsante "Centra Luce 2 sulla Vetrina Hangar"
- Gestione sessione               : Pulsanti "Cattura mouse FPS (F6)", "Ripristina visita (Home)",
                                    "Chiudi applicazione"
- Tab Editor 3D                   : "Scena" (sfondo, anchor, raggio marcatori), "Oggetto" (TRS, parti,
                                    duplica/elimina, aggiungi primitive/OBJ), "Materiali" (colori,
                                    shininess, UV tiling, texture e shading per singola parte)


RISORSE UTILIZZATE E PROVENIENZA
--------------------------------
- Shader GLSL (Progetto3D/shaders/):
    * objects.vert, objects.frag  : estesi dal template del laboratorio (2 luci, Blinn-Phong, alpha cutout)
    * skybox.vert, skybox.frag    : dal template del corso

- Modelli 3D OBJ/MTL (Progetto3D/models/, tutti per uso didattico non commerciale):
    * Airbus A330-300 (aereo/)    : TurboSquid (con livree rossa e verde personalizzate)
                                    https://www.turbosquid.com/it/3d-models/3d-airbus-a330300-2287506
    * Business Jet (jet/)         : Sketchfab - Bombardier Global 7500
                                    https://sketchfab.com/3d-models/bombardier-global-7500-with-half-interior-1a3d6c7e861649c8bfc1f998987546dd
    * Montagne (montagna/)        : Sketchfab - Low Poly Mountain Free (materiali .mtl adattati)
                                    https://sketchfab.com/3d-models/low-poly-mountain-free-dabda46f9be2416c93a4b584be17786b
    * Cassetta attrezzi           : TurboSquid - Old Metal Tool Box Lowpoly PBR
                                    https://www.turbosquid.com/it/3d-models/old-metal-tool-box-lowpoly-pbr-model-2287189
    * Altri modelli (CGTrader & archivi 3D gratuiti per uso didattico):
                                    https://www.cgtrader.com/items/2100033/download-page
                                    (elicottero EC135, serbatoi carburante, alberi e piante terminal)

- Texture 2D e Cubemap (Progetto3D/textures/):
    * Altre texture 2D            : originali / generate appositamente per il progetto
                                    (prato, asfalto, pista, pavimenti, pareti, marmo, legno, tappeto,
                                    tabellone partenze, menu caffe', insegna ingresso, piazza)
    * Skybox (textures/skybox/)   : 6 facce PNG (px, nx, py, ny, pz, nz) per uso didattico

