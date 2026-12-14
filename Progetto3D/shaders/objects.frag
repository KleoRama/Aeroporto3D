#version 330 core

// ============================================================
// 1. DATI INTERPOLATI DAL VERTEX SHADER
// ============================================================

in vec4 vertexColor;
in vec2 vUV;

in vec3 vNormal;
in vec3 vWorldPosition;

in vec3 vGouraudDiffAmb;
in vec3 vGouraudSpecular;

// Colore finale del frammento.
out vec4 FragColor;

// ============================================================
// 2. PARAMETRI DEL MATERIALE
// ============================================================

uniform vec3  uObjectColor;
uniform int   uUseUniformColor;

uniform vec3  uDiffuseColor;
uniform vec3  uSpecularColor;
uniform float uShininess;

// ============================================================
// 3. PARAMETRI DELLA TEXTURE
// ============================================================

uniform int       uUseTexture;
uniform sampler2D uDiffuseTexture;

// Numero di ripetizioni lungo U e V.
uniform vec2      uUvTiling;

// ============================================================
// 4. PARAMETRI DI ILLUMINAZIONE
// ============================================================

const int NUM_LIGHTS = 2;

uniform int uLighting;

// 0 = Flat
// 1 = Gouraud
// 2 = Phong
uniform int uShadingMode;

// 0 = Phong (dot(R, V)), 1 = Blinn-Phong (dot(N, H)); separato da uShadingMode
uniform int uSpecularModel;

uniform vec3  uCameraPosition;
uniform vec3  uLightPositions[NUM_LIGHTS];
uniform vec3  uLightColors[NUM_LIGHTS];
uniform float uLightAmbient[NUM_LIGHTS];
uniform float uLightDiffuse[NUM_LIGHTS];
uniform float uLightSpecular[NUM_LIGHTS];
uniform int   uLightEnabled[NUM_LIGHTS];

void main()
{
    // ========================================================
    // A. DETERMINAZIONE DEL COLORE DI BASE
    // ========================================================

    vec4 base = (uUseUniformColor != 0)
        ? vec4(uObjectColor, vertexColor.a)
        : vertexColor;

    // Il colore diffuso del materiale modula il colore.
    base.rgb *= uDiffuseColor;

    // ========================================================
    // B. APPLICAZIONE DELLA TEXTURE
    // ========================================================

    if (uUseTexture != 0)
    {
        // Ripetizione della texture lungo U e V.
        vec2 uv = vUV * uUvTiling;

        // Campionamento della texture.
        vec4 texColor = texture(uDiffuseTexture, uv);

        // Alpha cutout per foglie/aghi PNG; soglia bassa per non perderli da lontano con le mipmap
        if (texColor.a < 0.06)
            discard;

        // Modulazione del colore di base.
        base *= texColor;
    }

    // ========================================================
    // C. MATERIALE SENZA ILLUMINAZIONE
    // ========================================================

    if (uLighting == 0)
    {
        FragColor = base;
        return;
    }

    // ========================================================
    // D. INIZIALIZZAZIONE DEI CONTRIBUTI LUMINOSI
    // ========================================================

    vec3 diffAmbTotal  = vec3(0.0);
    vec3 specularTotal = vec3(0.0);

    // ========================================================
    // E. SHADING DI GOURAUD
    // ========================================================

    if (uShadingMode == 1)
    {
        // I contributi sono stati calcolati ai vertici.
        // Qui vengono utilizzati i valori interpolati
        // dalla GPU durante la rasterizzazione.
        diffAmbTotal  = vGouraudDiffAmb;
        specularTotal = vGouraudSpecular;
    }
    else
    {
        // ====================================================
        // F. SHADING FLAT O PHONG
        // ====================================================

        // Normale interpolata e rinormalizzata.
        vec3 N = normalize(vNormal);

        if (uShadingMode == 0)
        {
            // FLAT: normale geometrica ricavata dalle derivate della posizione nel mondo sul triangolo.
            vec3 faceCross = cross(dFdx(vWorldPosition), dFdy(vWorldPosition));
            if (dot(faceCross, faceCross) > 1e-12)
            {
                N = normalize(faceCross);
                // Allineamento al verso delle normali del modello.
                if (dot(N, vNormal) < 0.0)
                    N = -N;
            }
        }

        // Ciclo sulle 2 sorgenti luminose con scelta Phong (R.V) o Blinn-Phong (N.H)
        vec3 V = normalize(uCameraPosition - vWorldPosition);
        float shininess = max(uShininess, 1.0);

        for (int i = 0; i < NUM_LIGHTS; ++i)
        {
            if (uLightEnabled[i] == 0) continue;

            vec3 L = normalize(uLightPositions[i] - vWorldPosition);
            float lambert = max(dot(N, L), 0.0);

            float spec = 0.0;
            if (lambert > 0.0)
            {
                if (uSpecularModel == 1)
                {
                    vec3 H = normalize(L + V);
                    float cosBeta = max(dot(N, H), 0.0);
                    spec = pow(cosBeta, shininess);
                }
                else
                {
                    vec3 R = reflect(-L, N);
                    float cosAlpha = max(dot(R, V), 0.0);
                    spec = pow(cosAlpha, shininess);
                }
            }

            diffAmbTotal  += uLightColors[i] * (uLightAmbient[i] + uLightDiffuse[i] * lambert);
            specularTotal += uLightColors[i] * uLightSpecular[i] * uSpecularColor * spec;
        }
    }

    // ========================================================
    // M. COLORE FINALE
    // ========================================================

    vec3 finalColor = base.rgb * diffAmbTotal + specularTotal;
    FragColor = vec4(finalColor, base.a);
}
