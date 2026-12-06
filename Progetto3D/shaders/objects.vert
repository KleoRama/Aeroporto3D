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
// 3. PARAMETRI DI ILLUMINAZIONE (2 SORGENTI) E MATERIALE
// ============================================================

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

// 0 = Phong speculare (reflect), 1 = Blinn-Phong speculare (halfway vector)
uniform int   uSpecularModel;

// ============================================================
// 4. DATI IN USCITA VERSO IL FRAGMENT SHADER
// ============================================================

out vec4 vertexColor;
out vec2 vUV;

out vec3 vNormal;
out vec3 vWorldPosition;

// Risultati dell'illuminazione di Gouraud (valutata ai vertici).
out vec3 vGouraudDiffAmb;
out vec3 vGouraudSpecular;

void main()
{
    // A. Trasformazione della posizione nel mondo e nello spazio di clipping.
    vec4 world = uModel * vec4(aPosition, 1.0);
    gl_Position = uProjection * uView * world;
    vWorldPosition = world.xyz;

    // B. Colore e coordinate UV.
    vertexColor = aColor;
    vUV = aTexCoord;

    // C. Trasformazione della normale tramite normal matrix (gestisce scale non uniformi).
    mat3 normalMatrix = transpose(inverse(mat3(uModel)));
    vec3 N = normalize(normalMatrix * aNormal);
    vNormal = N;

    // D. Valutazione dell'illuminazione ai vertici per lo shading di Gouraud
    //    sommando i contributi di entrambe le sorgenti luminose.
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
                // Modello speculare Blinn-Phong (vettore mediano H)
                vec3 H = normalize(L + V);
                float cosBeta = max(dot(N, H), 0.0);
                spec = pow(cosBeta, shininess);
            }
            else
            {
                // Modello speculare Phong (vettore riflesso R)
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
