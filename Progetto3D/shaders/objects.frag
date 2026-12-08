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
// 3. PARAMETRI DELLA TEXTURE 2D
// ============================================================

uniform int       uUseTexture;
uniform sampler2D uDiffuseTexture;
uniform vec2      uUvTiling;

// ============================================================
// 4. PARAMETRI DI ILLUMINAZIONE E SHADING
// ============================================================

const int NUM_LIGHTS = 2;

uniform int uLighting;

// Modalita' di shading (posizione di valutazione nella pipeline):
// 0 = Flat (normale di faccia per triangolo, illuminazione per frammento)
// 1 = Gouraud (illuminazione valutata ai vertici e interpolata)
// 2 = Phong shading (normali interpolate/rinormalizzate, luce per frammento)
uniform int uShadingMode;

// Modello speculare (separato dalla modalita' di shading):
// 0 = Phong (dot(R, V)), 1 = Blinn-Phong (dot(N, H))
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
    // A. Colore di base del materiale.
    vec4 base = (uUseUniformColor != 0)
        ? vec4(uObjectColor, vertexColor.a)
        : vertexColor;

    base.rgb *= uDiffuseColor;

    // B. Campionamento texture 2D con supporto al tiling UV e ritaglio alpha (es. foglie/aghi PNG).
    if (uUseTexture != 0)
    {
        vec2 uv = vUV * uUvTiling;
        vec4 texColor = texture(uDiffuseTexture, uv);
        if (texColor.a < 0.06)
            discard;
        base *= texColor;
    }

    // C. Oggetti senza illuminazione (marcatori luce, wireframe, overlay).
    if (uLighting == 0)
    {
        FragColor = base;
        return;
    }

    vec3 diffAmbTotal  = vec3(0.0);
    vec3 specularTotal = vec3(0.0);

    // D. Shading di Gouraud: usa i contributi calcolati ai vertici e interpolati.
    if (uShadingMode == 1)
    {
        diffAmbTotal  = vGouraudDiffAmb;
        specularTotal = vGouraudSpecular;
    }
    else
    {
        // E. Flat o Phong shading: valutazione per frammento.
        vec3 N = normalize(vNormal);

        if (uShadingMode == 0)
        {
            // Flat shading: normale geometrica della faccia tramite derivate schermo.
            vec3 faceCross = cross(dFdx(vWorldPosition), dFdy(vWorldPosition));
            if (dot(faceCross, faceCross) > 1e-12)
            {
                N = normalize(faceCross);
                if (dot(N, vNormal) < 0.0)
                    N = -N;
            }
        }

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
                    // Blinn-Phong: vettore mediano H = normalize(L + V)
                    vec3 H = normalize(L + V);
                    float cosBeta = max(dot(N, H), 0.0);
                    spec = pow(cosBeta, shininess);
                }
                else
                {
                    // Phong: vettore di riflessione ideale R = reflect(-L, N)
                    vec3 R = reflect(-L, N);
                    float cosAlpha = max(dot(R, V), 0.0);
                    spec = pow(cosAlpha, shininess);
                }
            }

            diffAmbTotal  += uLightColors[i] * (uLightAmbient[i] + uLightDiffuse[i] * lambert);
            specularTotal += uLightColors[i] * uLightSpecular[i] * uSpecularColor * spec;
        }
    }

    // F. Composizione del colore finale.
    vec3 finalColor = base.rgb * diffAmbTotal + specularTotal;
    FragColor = vec4(finalColor, base.a);
}
