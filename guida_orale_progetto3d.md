# Guida all'Orale — Progetto 2 di Computer Graphics (Aeroporto 3D)

Questa guida spiega **passo passo come funziona il tuo codice** e **come ogni singola richiesta delle specifiche** (`Specifiche_Progetto_2_ComputerGraphics.pdf`) viene rispettata, con riferimenti diretti ai file e alle righe di codice da mostrare o citare alla professoressa.

---

## 1. Architettura generale e ciclo di vita (`main.cpp`)

Il progetto estende l'architettura modulare del laboratorio (template `base2`), aggiungendo tre moduli dedicati alla visita dell'aeroporto — **[AirportBuilder](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/include/AirportBuilder.h)**, **[CollisionSystem](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/include/CollisionSystem.h)** e **[InputController](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/include/InputController.h)** — e ampliando shader, renderer, camera e GUI.

```mermaid
flowchart TD
    Main["main.cpp (Init GLFW/GLAD + Loop)"] --> Builder["AirportBuilder::build()"]
    Builder --> Scene["Scene (Geometry / Object / Instance)"]
    Builder --> Tex["TextureLibrary (cache shared_ptr)"]
    Builder --> Coll["CollisionSystem (AABB statici + scena)"]

    Main --> Loop["Frame Loop (dt clampato <= 50ms)"]
    Loop --> Anim["AirportBuilder::updateAnimations()"]
    Loop --> Rebuild["collisions.rebuildFromScene()"]
    Loop --> GUI["GuiLayer (ImGui: Visita, Luci, Editor, HUD)"]
    Loop --> Input["InputController (FPS + Collisioni / Editor)"]
    Input --> Cam["Camera (view, projection, Free Look)"]
    Input --> Coll
    Loop --> VP["ViewportManager (1 vista o 4 viste F5)"]
    VP --> Rend["Renderer::draw()"]
    Rend --> Sky["Skybox (cubemap + depth LEQUAL)"]
    Rend --> Sh["objects.vert + objects.frag (2 luci, Shading, Speculare, UV)"]
```

### Cosa succede dall'avvio al frame loop ([main.cpp](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/main.cpp))

1. **Inizializzazione contesto OpenGL 3.3 Core** ([main.cpp#L25-L49](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/main.cpp#L25-L49)):
   - Crea la finestra GLFW (`1360x800`), carica i puntatori OpenGL tramite GLAD, attiva V-Sync (`glfwSwapInterval(1)`) e Z-buffer (`glEnable(GL_DEPTH_TEST)`).
   - Tutto il codice OpenGL è dentro un blocco `try { ... } catch` ([main.cpp#L51-L172](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/main.cpp#L51-L172)): così VAO, VBO, shader e texture vengono distrutti **prima** di `glfwTerminate()`, e qualsiasi errore di caricamento non fa crashare il programma senza messaggio.
2. **Creazione delle 7 primitive condivise in GPU** ([main.cpp#L66-L78](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/main.cpp#L66-L78)):
   - Cubo, piano, piramide, sfera, toro, cilindro e cono vengono generati **una sola volta** con `ShapeGenerator` e caricati nella `Scene` (`scene.addGeometry(...)`). Ogni edificio, banco, torre o lampione riutilizza quegli stessi ID di geometria.
3. **Costruzione del mondo** ([main.cpp#L80-L83](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/main.cpp#L80-L83)):
   - `AirportBuilder::build(...)` popola `Scene`, carica texture e modelli `.obj`, registra i collider manuali e imposta i limiti perimetrali.
   - `applyViewpointPreset(camera, 0, ...)` posiziona la camera all'interno del Terminal ad altezza occhi (`1.75 m`).
4. **Ordine delle operazioni in ogni frame** ([main.cpp#L100-L166](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/main.cpp#L100-L166)):
   1. Calcolo del `dt` (tempo trascorso dal frame precedente) con clamp a `0.05s` per evitare salti se la finestra viene trascinata o si blocca.
   2. Lettura della dimensione reale del framebuffer (`glfwGetFramebufferSize`) per gestire il ridimensionamento della finestra.
   3. Aggiornamento animazioni (`Radar Torre ATC` ruota di `52°/s`) e aggiornamento degli AABB di collisione dalla `Scene`.
   4. Costruzione della GUI ImGui (`gui.beginFrame()` + `gui.draw(...)`) e consumo dei flag *one-shot* (chiudi app, cattura mouse `F6`, teletrasporto preset, reset `Home`).
   5. Aggiornamento dell'input (`input.update(...)`) che muove la camera risolvendo le collisioni.
   6. Pulizia buffer (`glClear`), rendering tramite `viewportManager.draw(...)` (che invoca `renderer.draw(...)`), disegno overlay ImGui (`gui.render()`) e `glfwSwapBuffers`.

---

## 2. Mappatura punto per punto sulle specifiche della prof

### Sezione 1 — Ambiente tridimensionale e organizzazione della scena

| Requisito delle specifiche | Come lo rispetta il tuo codice | Dove mostrarlo |
|---|---|---|
| **1.1 Ambiente percorribile con pavimento e ostacoli fisici** | Aeroporto regionale completo e coerente: **Terminal passeggeri** con ingresso sud su piazza/strada, hall check-in, varchi sicurezza, bar, gate A1–A3; **Piazzale** con 3 aerei di linea e carrelli bagagli; **Hangar** con business jet, attrezzature manutenzione e vetrina materiali; **Eliporto** + **Torre ATC** con radar rotante; **Pista di decollo** con raccordi smussati; **Deposito carburante**, strada d'accesso, alberi e montagne perimetrali. | [AirportBuilder.cpp#L1187-L1352](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/AirportBuilder.cpp#L1187-L1352) |
| **1.2 Primitive procedurali + modelli OBJ con `.mtl`** | Edifici, piste, arredi e lampioni sono procedurali; i modelli OBJ importati via Assimp (`ObjLoader::loadInto`) includono: **4 A330** (con 3 livree diverse), **Business Jet**, **Elicottero EC135**, **2 Cassette attrezzi**, **3 Serbatoi carburante**, **5 Piante terminal**, **69 Alberi** (querce, pini, meli) e **28 Montagne**. Tutti vengono normalizzati, scalati a dimensioni reali in metri (`targetMaxSpan`) e appoggiati esattamente a terra via `placeObjectOnGround`. | [ObjLoader.cpp#L104-L179](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/ObjLoader.cpp#L104-L179), [AirportBuilder.cpp#L1133-L1185](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/AirportBuilder.cpp#L1133-L1185) |
| **1.3 Almeno un oggetto composto da più parti con trasformazione comune** | Quasi tutte le strutture sono `Object` composti da molte `Instance` (es. Terminal, Hangar, Torre ATC, Banco Bar, Banco Check-in, Panchine, Carrelli bagagli, Torre Faro, Vetrina Speculare). Ogni parte ha il proprio `Transform` locale e il proprio `Material`, ma condivide la trasformazione del padre (`Object`). | [Scene.h#L43-L76](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/include/Scene.h#L43-L76), [AirportBuilder.cpp#L463-L510](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/AirportBuilder.cpp#L463-L510) |
| **1.4 Separazione Geometry / Instance / Object senza duplicazioni** | **Geometry** contiene VAO/VBO/EBO in GPU (`std::vector<std::unique_ptr<Geometry>>`). **Instance** memorizza solo l'indice `geometryIndex`, la trasformazione locale e il `Material`. **Object** raggruppa le `Instance` con una trasformazione comune. La matrice finale è: $$M_{\text{world}} = M_{\text{object}} \cdot M_{\text{norm}} \cdot M_{\text{source}} \cdot M_{\text{part}}$$ Anche per i modelli OBJ ripetuti (es. 4 aerei, 69 alberi, 28 montagne, 3 serbatoi), `spawnObjInstances()` carica l'OBJ **una volta sola** in GPU e crea le copie con `scene.duplicateObject(...)` che riutilizza gli stessi `geometryIndex`. | [Scene.cpp#L61-L92](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/Scene.cpp#L61-L92), [AirportBuilder.cpp#L32-L72](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/AirportBuilder.cpp#L32-L72) |

> [!TIP]
> **Domanda tipica all'orale**: *"Come fai a posare gli OBJ esattamente sul pavimento senza che fluttuino o sprofondino?"*
> **Risposta**: `ObjLoader` normalizza il lato più lungo della mesh a `2.0`, quindi scalo l'oggetto di `targetMaxSpan * 0.5f`. Poi `computeObjectWorldMinY()` trasforma gli 8 vertici del bounding box di tutte le parti con `scene.worldMatrix(...)` per trovare il `minY` reale in coordinate mondo, e `placeObjectOnGround()` trasla `obj.position.y` di `groundPosition.y - minY` ([AirportBuilder.cpp#L197-L221](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/AirportBuilder.cpp#L197-L221), [AirportBuilder.cpp#L1133-L1148](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/AirportBuilder.cpp#L1133-L1148)).

---

### Sezione 2 — Telecamera e navigazione

1. **Prima persona (tastiera + mouse)** ([InputController.cpp#L126-L224](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/InputController.cpp#L126-L224)):
   - **Spostamento**: `W/S` avanti/indietro, `A/D` laterale (strafe), `Shift` corsa (`19 m/s` vs `8.5 m/s` camminata). Se si premono due tasti insieme (diagonale), il vettore viene normalizzato per `1/sqrt(2)` (`0.7071`) così non si cammina più veloci in diagonale ([InputController.cpp#L197-L202](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/InputController.cpp#L197-L202)).
   - **Orientamento sguardo**: supportato in tre modi comodi — trascinamento col **Tasto Destro**, cattura cursore stile FPS con **`F6`** (libero con `ESC` o `F6`), oppure **Frecce direzionali**.
2. **Indipendenza dal framerate (`delta time`)**:
   - Ogni spostamento (`speed * dt`) e la rotazione da tastiera (`1.85f * dt`) moltiplicano per `dt`, calcolato in `main.cpp` con `glfwGetTime()` e clampato a `0.05s`.
3. **Matrice di vista, proiezione prospettica e resize**:
   - `Camera::view()` costruisce `glm::lookAt(position, target, up)` ([Camera.cpp#L6-L8](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/Camera.cpp#L6-L8)).
   - `Camera::rotateFreeLook()` ricava `yaw` e `pitch` dalla direzione `target - position`, aggiorna gli angoli clampando `pitch` tra `-1.45` e `+1.45` rad (evita gimbal lock/ribaltamento allo zenit) e aggiorna `target` mantenendo la distanza ([Camera.cpp#L41-L54](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/Camera.cpp#L41-L54)).
   - `Camera::projection(aspect)` usa `glm::perspective(glm::radians(fovDegrees), aspect, 0.1f, 900.0f)` con `aspect = width / height` letto dal framebuffer ad ogni frame ([Camera.cpp#L10-L12](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/Camera.cpp#L10-L12), [main.cpp#L107-L109](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/main.cpp#L107-L109), [ViewportManager.cpp](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/ViewportManager.cpp)).
4. **Altezza coerente**:
   - In modalità Visita l'osservatore resta vincolato a quota occhi fissa `eyeHeight = 1.75 m` e `computeFreeLookDelta()` proietta la direzione di sguardo sul piano orizzontale XZ (`y = 0`), così guardare verso il cielo o verso il pavimento non fa volare né rallentare la camminata ([Camera.cpp#L56-L65](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/Camera.cpp#L56-L65)).

---

### Sezione 3 — Collisioni tra telecamera e ambiente (Requisito obbligatorio)

Tutta la logica vive in **[CollisionSystem.h](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/include/CollisionSystem.h)** e **[CollisionSystem.cpp](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/CollisionSystem.cpp)**.

1. **Rappresentazione degli ostacoli — AABB in coordinate mondo**:
   - Ogni `Object` può essere marcato `collidable = true`.
   - `colliderPerPart == true` (usato per edifici percorribili come Terminal e Hangar): genera un **AABB per ogni singolo muro/colonna/banco** (`Instance` con `collidable = true`), lasciando libere porte e corridoi interni ([CollisionSystem.cpp#L52-L60](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/CollisionSystem.cpp#L52-L60)).
   - `colliderPerPart == false`: genera un unico AABB avvolgente l'intero `Object` (es. serbatoi, piante, mobili compatti).
   - **AABB statici sagomati (`addStaticBox`)**: per oggetti grandi dalla forma non rettangolare (come gli aerei con ali alte, l'elicottero col rotore alto, o i tronchi degli alberi con chioma alta) sono stati definiti AABB manuali precisi (fusoliera + motori, cabina + coda, tronchi) così ci si può avvicinare realisticamente senza bloccarsi contro l'aria sotto le ali o la chioma ([AirportBuilder.cpp#L1094-L1122](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/AirportBuilder.cpp#L1094-L1122)).
   - I collider si possono visualizzare in tempo reale in verde wireframe tramite la checkbox **"Mostra AABB collisioni"** nella GUI ([Renderer.cpp#L123-L144](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/Renderer.cpp#L123-L144)).
2. **Volume di ingombro della telecamera — Cilindro verticale**:
   - `CameraCollider` modella il visitatore come cilindro di raggio `r = 0.55 m`, altezza da piedi a occhi `eyeHeight = 1.75 m` e margine testa `headClearance = 0.20 m` (quindi intervallo verticale `[y - 1.75, y + 0.20]`).
   - **Test Cilindro–AABB** ([CollisionSystem.cpp#L76-L90](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/CollisionSystem.cpp#L76-L90)):
     1. Controlla overlap verticale su Y; se separati, nessuna collisione.
     2. Sul piano XZ calcola il punto dell'AABB più vicino al centro della camera:
        $$x_{\text{closest}} = \operatorname{clamp}(x_c, \text{min}_x, \text{max}_x), \quad z_{\text{closest}} = \operatorname{clamp}(z_c, \text{min}_z, \text{max}_z)$$
     3. C'è intersezione se $(x_c - x_{\text{closest}})^2 + (z_c - z_{\text{closest}})^2 < r^2$.
3. **Integrazione nel movimento, scorrimento e gestione angoli** ([CollisionSystem.cpp#L160-L223](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/CollisionSystem.cpp#L160-L223)):
   - **Sub-stepping**: se lo spostamento del frame supera `0.45 * r`, viene suddiviso in piccoli passi per impedire il *tunneling* attraverso muri sottili anche correndo con `Shift`.
   - **Risoluzione separata su X e poi su Z (sliding)**: spostando e risolvendo prima X e poi Z, quando urti una parete in diagonale il movimento scivola fluidamente lungo il muro invece di inchiodarti.
   - **Push-out iterativo (fino a 4 passaggi)**: `pushOutCylinderAABB()` spinge fuori la camera radialmente dal punto più vicino (gestendo anche gli spigoli vivi!), oppure lungo il lato di penetrazione minima se il centro fosse finito dentro la box.
   - **Clamp ai limiti del mondo** (`clampToWorldBounds`) e **rollback di sicurezza** (`intersectsAny`): se in un angolo strettissimo tra più ostacoli resta ancora un'intersezione residua, il sub-step viene annullato riportando la camera a `beforeStep`.
   - **Rotazione sempre libera**: in `InputController.cpp` la rotazione della vista avviene **prima e indipendentemente** dalla risoluzione delle collisioni ([InputController.cpp#L143-L183](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/InputController.cpp#L143-L183)), e `camera.setPositionKeepingLook(resolved)` trasla `position` e `target` dello stesso delta così lo sguardo non salta mai.

---

### Sezione 4 — Illuminazione e materiali

1. **Due sorgenti luminose indipendenti** ([Renderer.h#L14-L61](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/include/Renderer.h#L14-L61), [Renderer.cpp#L21-L35](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/Renderer.cpp#L21-L35)):
   - **Luce 1 (Sole)**: posizionata a `(85, 95, 95)` allineata al sole della skybox, luce calda diurna.
   - **Luce 2 (Faro mobile Hangar)**: posizionata a `(-58.5, 6.2, -6.5)` vicino alla vetrina speculare dell'hangar, luce fredda azzurrina.
   - Entrambe hanno **3 slider distinti X, Y, Z** nella GUI + toggle attiva/disattiva + parametri avanzati (colore, intensità ambientale, diffusa, speculare) e **marcatori sferici** (giallo per il sole, ciano per il faro) disegnati dal `Renderer` fuori dalla `Scene` così non alterano gli indici né il picking ([GuiLayer.cpp#L234-L264](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/GuiLayer.cpp#L234-L264), [Renderer.cpp#L95-L121](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/Renderer.cpp#L95-L121)).
   - Gli shader sommano i contributi di entrambe le luci in un ciclo `for (int i = 0; i < NUM_LIGHTS; ++i)` ([objects.frag#L152-L178](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/shaders/objects.frag#L152-L178)).
2. **Contributi Ambientale, Diffuso (Lambert) e Speculare**:
   Per ogni sorgente $i$ attiva, con normale unitaria $\mathbf{N}$, direzione verso la luce $\mathbf{L}$ e direzione verso la camera $\mathbf{V}$:
   $$\text{diffAmb} = \sum_i \mathbf{C}_{L,i} \cdot \left(k_{a,i} + k_{d,i} \cdot \max(\mathbf{N}\cdot\mathbf{L}, 0)\right)$$
   $$\text{spec} = \sum_i \mathbf{C}_{L,i} \cdot k_{s,i} \cdot \mathbf{K}_s \cdot s_i$$
   $$\mathbf{C}_{\text{finale}} = \mathbf{C}_{\text{base}} \odot \text{diffAmb} + \text{spec}$$
   dove $\mathbf{C}_{\text{base}}$ integra colore vertice/uniforme, `uDiffuseColor` e l'eventuale texture 2D, mentre $\mathbf{K}_s$ è `uSpecularColor` e $s_i$ dipende dal modello speculare e da `uShininess` (calcolato solo se `lambert > 0` per evitare riflessi sul lato in ombra).
3. **Materiali differenziati e Vetrina Speculare nell'Hangar**:
   - Ogni superficie ha proprietà adeguate: erba e asfalto opachi (basso `specularColor` e `shininess` bassa), marmo e vetri semilucidi, metalli e sfere lucide con `shininess` alta.
   - Nell'Hangar (raggiungibile in un click col pulsante **"Hangar/Vetrina"**) è presente una **Vetrina Speculare** apposita (`buildSpecularShowcase` in [AirportBuilder.cpp#L639-L655](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/AirportBuilder.cpp#L639-L655)) con una sfera lucida ad alta shininess, un toro metallico e un cilindro opaco, affiancati dal pulsante **"Centra Luce 2 sulla Vetrina Hangar"** per rendere evidentissimo il confronto tra materiali e modelli speculari.
4. **Confronto Phong vs Blinn–Phong** ([objects.frag#L162-L173](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/shaders/objects.frag#L162-L173), [objects.vert#L108-L121](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/shaders/objects.vert#L108-L121)):
   - **Phong (`uSpecularModel == 0`)**: calcola il vettore riflesso $\mathbf{R} = \operatorname{reflect}(-\mathbf{L}, \mathbf{N})$ e $s = \max(\mathbf{R}\cdot\mathbf{V}, 0)^{\text{shininess}}$.
   - **Blinn–Phong (`uSpecularModel == 1`)**: calcola il vettore mediano (*halfway vector*) $\mathbf{H} = \operatorname{normalize}(\mathbf{L} + \mathbf{V})$ e $s = \max(\mathbf{N}\cdot\mathbf{H}, 0)^{\text{shininess}}$.
   - A parità di `shininess`, Blinn–Phong produce un riflesso speculare più ampio e morbido (e non soffre di tagli netti agli angoli radenti dove $\mathbf{R}\cdot\mathbf{V}$ diventa negativo).

---

### Sezione 5 — Modelli di shading e shader GLSL

I file sono **[objects.vert](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/shaders/objects.vert)** e **[objects.frag](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/shaders/objects.frag)**.

1. **Separazione netta tra Shading e Modello Speculare** (punto molto caro alla professoressa!):
   - **`uShadingMode`** decide **dove** nella pipeline si valuta l'illuminazione e quali normali si usano (`0 = Flat`, `1 = Gouraud`, `2 = Phong`).
   - **`uSpecularModel`** decide **quale formula** si usa per il termine speculare (`0 = Phong (R.V)`, `1 = Blinn-Phong (N.H)`).
   - Nella GUI sono due sezioni separate con radio button indipendenti ([GuiLayer.cpp#L190-L209](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/GuiLayer.cpp#L190-L209)): quindi puoi combinare liberamente es. *Gouraud + Blinn-Phong* oppure *Phong shading + Phong speculare* oppure *Flat + Blinn-Phong*.
2. **I 3 modelli di shading implementati**:
   - **Flat (`uShadingMode == 0`)** ([objects.frag#L135-L146](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/shaders/objects.frag#L135-L146)): adotta **illuminazione per frammento con normale di faccia**, ricavando la normale geometrica costante sul triangolo tramite le derivate dello spazio schermo sulla posizione mondo:
     $$\mathbf{N}_{\text{face}} = \operatorname{normalize}\left(\frac{\partial \mathbf{P}_{\text{world}}}{\partial x} \times \frac{\partial \mathbf{P}_{\text{world}}}{\partial y}\right) = \operatorname{normalize}(\operatorname{cross}(\texttt{dFdx}(vWorldPosition), \texttt{dFdy}(vWorldPosition)))$$
     allineandone il verso alla normale del modello (`if (dot(N, vNormal) < 0.0) N = -N`). *(Ricorda di specificare alla prof che è illuminazione per frammento con normale di faccia, come richiesto esplicitamente nelle specifiche a pag. 2!)*
   - **Gouraud (`uShadingMode == 1`)** ([objects.vert#L92-L129](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/shaders/objects.vert#L92-L129), [objects.frag#L118-L125](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/shaders/objects.frag#L118-L125)): l'illuminazione (con entrambe le luci e scelta Phong/Blinn-Phong) viene calcolata **nel vertex shader ai vertici** (`vGouraudDiffAmb`, `vGouraudSpecular`); la GPU interpola linearmente i risultati sul triangolo e il fragment shader li applica al colore/texture.
   - **Phong shading (`uShadingMode == 2`)** ([objects.frag#L133-L178](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/shaders/objects.frag#L133-L178)): la normale interpolata `vNormal` viene **rinormalizzata** nel fragment shader (`normalize(vNormal)`) e l'illuminazione viene valutata per ogni singolo frammento.
3. **Trasformazione delle normali con Normal Matrix** ([objects.vert#L84-L87](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/shaders/objects.vert#L84-L87)):
   - In presenza di scalature non uniformi (usate ovunque per muri, pavimenti, colonne), moltiplicare `aNormal` per `mat3(uModel)` inclinerebbe la normale rendendola non più perpendicolare alla superficie.
   - Per questo nel vertex shader si calcola l'inversa trasposta della parte lineare 3×3:
     $$\mathbf{M}_{\text{normal}} = \left((\mathbf{M}_{\text{model}, 3\times 3})^{-1}\right)^T$$
     `mat3 normalMatrix = transpose(inverse(mat3(uModel)));`

---

### Sezione 6 — Texture 2D e Cubemapping

#### 6.1 Texture 2D
- **Caricamento e cache**: **[Texture2D](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/Texture2D.cpp)** usa `stb_image` (con flip verticale), carica su OpenGL con `GL_REPEAT` su `S/T`, genera le mipmap (`glGenerateMipmap`) e usa filtro trilineare `GL_LINEAR_MIPMAP_LINEAR`. **[TextureLibrary](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/TextureLibrary.cpp)** tiene una cache `unordered_map<string, weak_ptr<Texture2D>>` per non ricaricare la stessa immagine in VRAM più volte.
- **Coordinate UV e Tiling**:
  - Nel vertex shader `vUV = aTexCoord` ([objects.vert#L76](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/shaders/objects.vert#L76)).
  - Nel fragment shader le UV vengono moltiplicate per `uUvTiling` (`vec2 uv = vUV * uUvTiling`) e campionate tramite `sampler2D uDiffuseTexture` ([objects.frag#L81-L95](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/shaders/objects.frag#L81-L95)).
  - **Esempi di tiling visibili nella scena**: prato (`grass_field.png` ripetuto decine di volte), asfalto pista (`runway_asphalt.png`), piazzale (`asphalt_apron.png`), pavimentazione terminal (`terminal_floor.png`), parete ovest a listelli (`terminal_west_wall.png`), lamiera grecata hangar (`hangar_corrugated.png`), piazza granito (`paving_plaza.png`), confrontabili con texture non ripetute (`uvTiling = (1,1)`) come il tabellone partenze, il menu bar e l'insegna d'ingresso.
  - **Integrazione con luce e materiale**: `base *= texColor` viene applicato **prima** del calcolo illuminazione (`base.rgb * diffAmbTotal + specularTotal`), così la texture reagisce correttamente a entrambe le luci, allo shading e ai riflessi speculari.
  - **Alpha cutout**: per le foglie/aghi PNG degli alberi e delle piante, `if (texColor.a < 0.06) discard;` elimina i pixel trasparenti senza artefatti di trasparenza sul depth buffer ([objects.frag#L89-L91](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/shaders/objects.frag#L89-L91)).

#### 6.2 Skybox / Cubemap
- Implementata in **[Skybox.h](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/include/Skybox.h)** + **[skybox.vert](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/shaders/skybox.vert)** + **[skybox.frag](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/shaders/skybox.frag)**.
- **6 immagini orientate**: carica `px, nx, py, ny, pz, nz.png` su `GL_TEXTURE_CUBE_MAP_POSITIVE_X + i` **senza flip verticale** (`stbi_set_flip_vertically_on_load(0)`), con `GL_CLAMP_TO_EDGE` su `S, T, R` per evitare cuciture sugli spigoli del cielo.
- **Stabilità durante la traslazione**: si azzera la parte traslazionale della matrice di vista passando `glm::mat4(glm::mat3(view))` come `uViewRotation` ([Skybox.h#L112](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/include/Skybox.h#L112)). Così la skybox ruota con lo sguardo ma rimane sempre a distanza infinita mentre cammini.
- **Depth test corretto**:
  - Nel vertex shader `gl_Position = clip.xyww;` forza la profondità in NDC a `z/w = w/w = 1.0` (profondità massima) ([skybox.vert#L10](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/shaders/skybox.vert#L10)).
  - Prima di disegnare lo skybox si imposta `glDepthMask(GL_FALSE)` (non scrive nello Z-buffer) e `glDepthFunc(GL_LEQUAL)` (accetta `z == 1.0`), poi si ripristina lo stato OpenGL precedente ([Skybox.h#L105-L130](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/include/Skybox.h#L105-L130)).
  - Nel fragment shader si campiona con `samplerCube uSkybox` usando `normalize(vDirection)`.

---

### Sezione 7 — Interfaccia, controlli e robustezza

- **Comandi visibili a schermo**:
  - **HUD compatto in alto a sinistra** ([GuiLayer.cpp#L475-L520](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/GuiLayer.cpp#L475-L520)): mostra modalità attiva, FPS/ms, posizione camera, stato collisione (col nome dell'ostacolo toccato!) e scorciatoie rapide.
  - **Pannello laterale ImGui** (mostrabile/nascondibile con `F2`): tab **"Visita & Luci"** con tutti i controlli richiesti (Flat/Gouraud/Phong, Phong/Blinn-Phong, toggle Illuminazione/Texture/Skybox/Wireframe/AABB, slider X/Y/Z indipendenti per Luce 1 e Luce 2, 4 punti di vista rapidi, pulsante Ripristina visita e Chiudi applicazione) + tab Editor 3D (`Scena`, `Oggetto`, `Materiali`).
- **Gestione errori e percorsi portabili**:
  - Tutti i percorsi di shader, texture, skybox e modelli sono **relativi** (`shaders/...`, `textures/...`, `models/...`), quindi il progetto gira su qualsiasi PC senza path assoluti.
  - `loadTextureSafe()` cattura eventuali file mancanti e fa fallback sul colore diffuso; `Skybox` usa una faccia blu di fallback se manca un PNG; `loadObjSlotOnGround()` controlla esistenza, limite di sicurezza `50 MB` e cattura eccezioni di Assimp; `Shader` controlla gli errori di compilazione/link e lancia `std::runtime_error` gestito nel `catch` di `main.cpp`.
- **Chiusura regolare e ripristino**:
  - Chiusura con `ESC` (se non in cattura mouse / trascinamento) o pulsante **"Chiudi applicazione"**.
  - Ripristino completo con `Home` o pulsante **"Ripristina visita"**: resetta camera al Terminal, luci di default, shading Phong, modalità Visita e collisioni ([main.cpp#L89-L96](file:///c:/Users/kleor/Desktop/Progetto3D/Progetto3D/src/main.cpp#L89-L96)).

---

## 3. Scaletta pratica per la demo all'orale (Sezione 8 — Verifiche richieste)

Puoi seguire esattamente quest'ordine davanti alla professoressa per spuntare **tutti i 10 punti di verifica** in 3 minuti:

1. **Avvio nel Terminal (Verifica 1, 2, 3)**: cammina con `WASD`, ruota liberamente col tasto destro (o `F6`), vai contro una parete del Terminal e contro un banco check-in/panchina. Fai vedere lo scorrimento sul muro, il blocco sugli angoli, il nome dell'ostacolo nell'HUD e che puoi comunque girare la visuale mentre sei bloccato; attiva un attimo **"Mostra AABB collisioni"** per mostrare i volumi di collisione.
2. **Oggetto composto (Verifica 4)**: avvicinati al **Banco Bar** o a un **Banco Check-in** (o passa un attimo in Editor con `TAB` e cliccalo) per mostrare che un singolo `Object` contiene più `Instance` con trasformazioni locali e materiali diversi (legno, marmo, metallo, pannello menu).
3. **Hangar & Vetrina Speculare (Verifica 5, 6, 7)**: clicca **"Hangar/Vetrina"** e **"Centra Luce 2 sulla Vetrina Hangar"**.
   - Alterna **Flat → Gouraud → Phong** sulla sfera e sul toro: si vede subito la sfaccettatura di Flat, l'interpolazione per vertici di Gouraud e la morbidezza per frammento di Phong.
   - Mantieni Phong shading e alterna **Phong (R·V) ↔ Blinn-Phong (N·H)**: si nota chiaramente la diversa ampiezza e morbidezza del riflesso speculare.
   - Muovi gli slider **Luce 2 - X, Y, Z** (e accendi/spegni Luce 1 e Luce 2) per dimostrare che entrambe le sorgenti illuminano realmente la scena e si muovono con i loro marcatori.
4. **Texture 2D e Tiling (Verifica 8)**: disattiva e riattiva **"Texture 2D"** guardando pavimenti/pareti/pista per mostrare l'effetto del tiling UV (`uUvTiling`) integrato con le luci.
5. **Skybox stabile (Verifica 9)**: esci sul **Piazzale** (pulsante preset **"Piazzale"**), cammina con `WASD` + `Shift` guardando il cielo e l'orizzonte: la skybox non trasla con la camera e resta sempre dietro agli edifici e agli aerei.
6. **Modelli OBJ + Materiali `.mtl` (Verifica 10)**: sul Piazzale mostra i **3 A330** (con livree diverse che condividono la stessa geometria GPU), nell'Hangar il **Business Jet** e le **Cassette attrezzi**, sull'eliporto l'**Elicottero EC135**, nel Terminal le **Piante** e fuori i **Serbatoi carburante**, alberi e montagne.
7. **Chiusura / Reset**: premi `Home` (o **"Ripristina visita"**) per dimostrare il reset pulito allo stato iniziale, poi chiudi regolarmente.

> [!NOTE]
> **Ricorda per la consegna del 16 dicembre 2026** (Sezione 9 delle specifiche + Avviso di consegna): oltre a `.sln`, sorgenti, shader, texture e modelli OBJ su OneDrive, la professoressa richiede anche un **`README.md`** (requisiti, compilazione/esecuzione, comandi e provenienza/licenze asset) e una **breve relazione tecnica** con screenshot. Se vuoi, possiamo prepararli insieme quando sei pronto!
