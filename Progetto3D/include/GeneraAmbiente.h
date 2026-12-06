#pragma once

#include <cstddef>

class Scene;

// Costruisce oggetti composti nel loro riferimento locale.
// La posizione nella scena viene scelta dal chiamante tramite Object::setTRS().
class GeneraAmbiente {
public:
    static std::size_t creaAlbero(
        Scene& scene,
        std::size_t cylinderGeometry,
        std::size_t sphereGeometry
    );
    static std::size_t creaStrada(
        Scene& scene,
        std::size_t cubeGeometry,
        float larghezza,
        float lunghezza
    );

    static void creaVialeAlberato(
        Scene& scene,
        std::size_t cubeGeometry,
        std::size_t cylinderGeometry,
        std::size_t sphereGeometry,
        int numeroPerLato = 6,
        float passo = 5.0f
    );

    static std::size_t creaPalazzo(
        Scene& scene,
        std::size_t cubeGeometry
    );
};
