#include "ObjLoader.h"
#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <assimp/material.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
glm::mat4 toGlm(const aiMatrix4x4& a) {
    return glm::mat4(glm::vec4(a.a1,a.b1,a.c1,a.d1),
                     glm::vec4(a.a2,a.b2,a.c2,a.d2),
                     glm::vec4(a.a3,a.b3,a.c3,a.d3),
                     glm::vec4(a.a4,a.b4,a.c4,a.d4));
}
struct NodePart {
    unsigned int meshIndex;
    glm::mat4 transform;
    std::string name;
};
void visit(const aiNode* node, const glm::mat4& parent,
           const aiScene* imported, std::vector<NodePart>& out) {
    const glm::mat4 world = parent * toGlm(node->mTransformation);
    for (unsigned int i=0; i<node->mNumMeshes; ++i) {
        const unsigned int meshId=node->mMeshes[i];
        if (meshId >= imported->mNumMeshes) continue;
        const aiMesh* mesh=imported->mMeshes[meshId];
        out.push_back({meshId, world,
            mesh->mName.length ? mesh->mName.C_Str() : node->mName.C_Str()});
    }
    for (unsigned int k=0; k<node->mNumChildren; ++k)
        visit(node->mChildren[k],world,imported,out);
}
MeshData convertMesh(const aiMesh* mesh) {
    MeshData out;
    out.vertices.reserve(mesh->mNumVertices);
    for (unsigned int i=0; i<mesh->mNumVertices; ++i) {
        Vertex v;
        const aiVector3D p=mesh->mVertices[i];
        v.position=glm::vec3(p.x,p.y,p.z);
        v.color=glm::vec4(1.0f);
        if (mesh->HasNormals()) {
            const aiVector3D n=mesh->mNormals[i];
            v.normal=glm::vec3(n.x,n.y,n.z);
        }
        if (mesh->HasTextureCoords(0)) {
            const aiVector3D t=mesh->mTextureCoords[0][i];
            v.texCoord=glm::vec2(t.x,t.y);
        }
        out.vertices.push_back(v);
    }
    for (unsigned int f=0; f<mesh->mNumFaces; ++f) {
        const aiFace& face=mesh->mFaces[f];
        if (face.mNumIndices != 3) continue;
        for (unsigned int k=0;k<3;++k) out.indices.push_back(face.mIndices[k]);
    }
    return out;
}
Material convertMaterial(const aiMaterial* source, TextureLibrary& textures,
                         const std::filesystem::path& directory,
                         std::string& materialName) {
    Material result;
    result.lighting=true;
    result.shadingMode=2;
    if (!source) return result;
    aiString name;
    if (source->Get(AI_MATKEY_NAME,name)==AI_SUCCESS)
        materialName=name.C_Str();
    aiColor3D diffuse(1.0f,1.0f,1.0f);
    if (source->Get(AI_MATKEY_COLOR_DIFFUSE,diffuse)==AI_SUCCESS)
        result.diffuseColor=glm::vec3(diffuse.r,diffuse.g,diffuse.b);
    aiColor3D specular(0.5f,0.5f,0.5f);
    if (source->Get(AI_MATKEY_COLOR_SPECULAR,specular)==AI_SUCCESS)
        result.specularColor=glm::vec3(specular.r,specular.g,specular.b);
    float shine=32.0f;
    if (source->Get(AI_MATKEY_SHININESS,shine)==AI_SUCCESS)
        result.shininess=std::max(1.0f,shine);
    if (source->GetTextureCount(aiTextureType_DIFFUSE)>0) {
        aiString path;
        if (source->GetTexture(aiTextureType_DIFFUSE,0,&path)==AI_SUCCESS) {
            const std::string uri=path.C_Str();
            // Texture embedded (*0) richiedono un loader dedicato.
            if (!uri.empty() && uri.front()!='*') {
                const std::filesystem::path tex=directory / std::filesystem::path(uri);
                try {
                    result.diffuseTexture=textures.load(tex.lexically_normal().string());
                    result.useTexture=static_cast<bool>(result.diffuseTexture);
                } catch (const std::exception&) {
                    // Se la texture non e' disponibile, conserviamo il colore MTL.
                }
            }
        }
    }
    return result;
}
} // namespace

std::vector<std::size_t> ObjLoader::loadInto(Scene& scene, TextureLibrary& textures,
                                             const std::string& filename, bool normalize) {
    Assimp::Importer importer;
    const aiScene* imported=importer.ReadFile(filename,
        aiProcess_Triangulate | aiProcess_GenSmoothNormals |
        aiProcess_JoinIdenticalVertices | aiProcess_SortByPType |
        aiProcess_ImproveCacheLocality);
    if (!imported || !imported->mRootNode || !imported->HasMeshes())
        throw std::runtime_error(std::string("Impossibile leggere OBJ: ")+importer.GetErrorString());

    std::vector<NodePart> nodes;
    visit(imported->mRootNode,glm::mat4(1.0f),imported,nodes);
    if (nodes.empty()) throw std::runtime_error("OBJ privo di triangoli");

    glm::vec3 boundsMin(std::numeric_limits<float>::max());
    glm::vec3 boundsMax(std::numeric_limits<float>::lowest());
    bool found=false;
    for (const NodePart& node : nodes) {
        const aiMesh* mesh=imported->mMeshes[node.meshIndex];
        for (unsigned int v=0;v<mesh->mNumVertices;++v) {
            const aiVector3D p=mesh->mVertices[v];
            const glm::vec3 world=glm::vec3(node.transform*glm::vec4(p.x,p.y,p.z,1.0f));
            boundsMin=glm::min(boundsMin,world);
            boundsMax=glm::max(boundsMax,world);
            found=true;
        }
    }
    if (!found) throw std::runtime_error("OBJ senza vertici");

    glm::mat4 normalization(1.0f);
    if (normalize) {
        const glm::vec3 center=0.5f*(boundsMin+boundsMax);
        const glm::vec3 size=boundsMax-boundsMin;
        const float side=std::max(size.x,std::max(size.y,size.z));
        const float factor=side>1e-8f ? 2.0f/side : 1.0f;
        normalization=glm::scale(glm::mat4(1.0f),glm::vec3(factor)) *
                      glm::translate(glm::mat4(1.0f),-center);
    }
    std::vector<MeshData> meshes(imported->mNumMeshes);
    for (unsigned int i=0;i<imported->mNumMeshes;++i)
        meshes[i]=convertMesh(imported->mMeshes[i]);
    // Le Geometry sono condivise anche quando una aiMesh compare in piu' nodi.
    std::vector<std::size_t> geometryIds(imported->mNumMeshes);
    for (unsigned int i=0;i<imported->mNumMeshes;++i)
        geometryIds[i]=scene.addGeometry(meshes[i]);

    const std::size_t objectId=scene.addObject(
        std::filesystem::path(filename).filename().string(), normalization);
    // Gli oggetti importati da OBJ sono collidibili come volume unico di default.
    scene.object(objectId).collidable = true;
    scene.object(objectId).colliderPerPart = false;
    std::vector<std::size_t> created;
    created.reserve(nodes.size());
    const std::filesystem::path directory=std::filesystem::path(filename).parent_path();
    for (const NodePart& node : nodes) {
        const aiMesh* mesh=imported->mMeshes[node.meshIndex];
        if (meshes[node.meshIndex].indices.empty()) continue;
        const std::size_t index=scene.addPart(objectId,geometryIds[node.meshIndex],
                                               node.name,node.transform);
        Instance& part=scene.object(objectId).instances[index];
        if (mesh->mMaterialIndex < imported->mNumMaterials)
            part.material=convertMaterial(imported->mMaterials[mesh->mMaterialIndex],
                                          textures,directory,part.materialName);
        part.importedMaterial=part.material;
        part.hasImportedMaterial=true;
        part.selectable=true;
        created.push_back(index);
    }
    if (created.empty()) {
        scene.removeObject(objectId);
        throw std::runtime_error("OBJ senza facce triangolari");
    }
    // Pivot unico per tutte le mesh importate, dopo la normalizzazione.
    scene.centerObjectPivot(objectId);
    return created; // Indici delle parti LOCALI all'Object, non flat.
}
