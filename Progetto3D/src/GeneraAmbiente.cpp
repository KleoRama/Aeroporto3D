#include "GeneraAmbiente.h"
#include "Scene.h"

#include <glm/glm.hpp>

std::size_t GeneraAmbiente::creaAlbero(
    Scene& scene,
    std::size_t cylinderGeometry,
    std::size_t sphereGeometry)
{ 

    //Creo 1 contenitore 
    const std::size_t alberoId = scene.addObject("Albero");

    // 2. Aggiungo le due parti.
    const std::size_t troncoId =
        scene.addPart(alberoId, cylinderGeometry, "Tronco");
    const std::size_t chiomaId =
        scene.addPart(alberoId, sphereGeometry, "Chioma");

    //Modifico le matrici di modellazione di queste parti 
    scene.object(alberoId).instances[troncoId].setTRS(
        glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(0.0f),
        glm::vec3(0.25f, 1.0f, 0.25f));

    scene.object(alberoId).instances[chiomaId].setTRS(
        glm::vec3(0.0f, 3.0f, 0.0f),
        glm::vec3(0.0f),
        glm::vec3(1.0f));

    //Definisco il colore delle singole parti.
    auto& tronco = scene.object(alberoId).instances[troncoId];
    tronco.useUniformColor = true;
    tronco.color = glm::vec3(0.48f, 0.29f, 0.14f);

    auto& chioma = scene.object(alberoId).instances[chiomaId];
    chioma.useUniformColor = true;
    chioma.color = glm::vec3(0.12f, 0.53f, 0.25f);

    return alberoId;
 
}

std::size_t GeneraAmbiente::creaStrada(
    Scene& scene,
    std::size_t cubeGeometry,
    float larghezza,
    float lunghezza)
{   
    //creo il contenitore
	const std::size_t stradaID = scene.addObject("Strada");
	const std::size_t pianoID = scene.addPart(stradaID, cubeGeometry, "Asfalto");
    auto& piano = scene.object(stradaID).instances[pianoID];
    piano.color = glm::vec3(0.18f, 0.19f, 0.21f);
	piano.useUniformColor = true;

    piano.setTRS(
        glm::vec3(0.0f, -0.07f, 0.0f),
        glm::vec3(0.0f),
        glm::vec3(larghezza*0.5f, 0.06f, lunghezza*0.5f));

   //Deve restituire stradaID, l'identificativo della strada
    return stradaID;
}

 

std::size_t GeneraAmbiente::creaPalazzo(
    Scene& scene,
    std::size_t cubeGeometry)
{
    //Deve restituire l'id del palazzo 

    return size_t(-1);
}
