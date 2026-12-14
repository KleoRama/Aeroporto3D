#version 330 core

// ============================================================
// 1. ATTRIBUTI DEI VERTICI
//    Ricevuti dai VBO associati al VAO.
// ============================================================

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec4 aColor;
layout(location = 2) in vec3 aNormal;
layout(location = 3) in vec2 aTexCoord;

// ============================================================
// 2. MATRICI DI TRASFORMAZIONE
// ============================================================

uniform mat4 uModel;       // Sistema locale -> mondo
uniform mat4 uView;        // Mondo -> camera
uniform mat4 uProjection;  // Camera -> clipping

// ============================================================
// 3. PARAMETRI DI ILLUMINAZIONE E MATERIALE
// ============================================================

// Esteso a 2 sorgenti indipendenti controllabili da GUI
const int NUM_LIGHTS = 2;

uniform vec3  uLightPositions[NUM_LIGHTS];
uniform vec3  uLightColors[NUM_LIGHTS];
uniform float uLightAmbient[NUM_LIGHTS];
uniform float uLightDiffuse[NUM_LIGHTS];
uniform float uLightSpecular[NUM_LIGHTS];
uniform int   uLightEnabled[NUM_LIGHTS];

uniform vec3  uCameraPosition;
uniform vec3  uSpecularColor;
uniform float uShininess;
uniform int   uSpecularModel; // 0 = Phong (R.V), 1 = Blinn-Phong (N.H)

// ============================================================
// 4. DATI IN USCITA VERSO IL FRAGMENT SHADER
// ============================================================

out vec4 vertexColor;
out vec2 vUV;

out vec3 vNormal;
out vec3 vWorldPosition;

// Risultati dell'illuminazione di Gouraud.
out vec3 vGouraudDiffAmb;
out vec3 vGouraudSpecular;

void main()
{
    // ========================================================
    // A. TRASFORMAZIONE DELLA POSIZIONE
    // ========================================================

    // Posizione del vertice nel sistema mondiale.
    vec4 world = uModel * vec4(aPosition, 1.0);

    // Posizione finale nello spazio di clipping.
    gl_Position = uProjection * uView * world;

    // La posizione mondiale servira' per l'illuminazione.
    vWorldPosition = world.xyz;

    // ========================================================
    // B. COLORE E COORDINATE DI TEXTURE
    // ========================================================

    vertexColor = aColor;

    // Le coordinate UV saranno interpolate sui triangoli.
    vUV = aTexCoord;

    // ========================================================
    // C. TRASFORMAZIONE DELLA NORMALE
    // ========================================================

    // La normale deve rimanere perpendicolare alla superficie.
    // La normal matrix gestisce anche scale non uniformi.
    mat3 normalMatrix = transpose(inverse(mat3(uModel)));

    // Normale nel sistema mondiale.
    vec3 N = normalize(normalMatrix * aNormal);

    // Passaggio al fragment shader.
    vNormal = N;

    // Somma dei contributi delle 2 luci ai vertici per Gouraud (Phong o Blinn-Phong)
    vec3 V = normalize(uCameraPosition - world.xyz);
    vec3 diffAmbSum = vec3(0.0);
    vec3 specSum    = vec3(0.0);
    float shininess = max(uShininess, 1.0);

    for (int i = 0; i < NUM_LIGHTS; ++i)
    {
        if (uLightEnabled[i] == 0) continue;

        vec3 L = normalize(uLightPositions[i] - world.xyz);
        float lambert = max(dot(N, L), 0.0);

        float spec = 0.0;
        if (lambert > 0.0)
        {
            if (uSpecularModel == 1)
            {
                // Blinn-Phong: vettore mediano H = normalize(L + V)
                vec3 H = normalize(L + V);
                float cosBeta = max(dot(N, H), 0.0);
                spec = pow(cosBeta, shininess);
            }
            else
            {
                // Phong: vettore riflesso R = reflect(-L, N)
                vec3 R = reflect(-L, N);
                float cosAlpha = max(dot(R, V), 0.0);
                spec = pow(cosAlpha, shininess);
            }
        }

        diffAmbSum += uLightColors[i] * (uLightAmbient[i] + uLightDiffuse[i] * lambert);
        specSum    += uLightColors[i] * uLightSpecular[i] * uSpecularColor * spec;
    }

    vGouraudDiffAmb  = diffAmbSum;
    vGouraudSpecular = specSum;
}
