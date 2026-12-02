#pragma once
#include <vector>
#include <string>
#include <cstdint>
#include "Includes/Vectors.hpp"

struct ObjUV { float x = 0.f, y = 0.f; };

struct MeshData {
    std::string name;

    std::vector<Vector3> vertices;
    std::vector<Vector3> normals;
    std::vector<ObjUV>   uvs;
    std::vector<int32_t> triangles;

    // текстура — либо embedded (PNG/JPG bytes), либо внешний файл
    std::vector<uint8_t> embeddedTexture;
    std::string          embeddedExt;      // "image/png" / "image/jpeg"
    std::string          texturePath;      // если внешняя

    bool hasNormals = false;
    bool hasUVs     = false;

    Vector3 boundsMin{ +1e30f, +1e30f, +1e30f };
    Vector3 boundsMax{ -1e30f, -1e30f, -1e30f };
};

// обратная совместимость с прежним именем
using ObjMeshData = MeshData;

bool loadObjFile(const std::string& path, MeshData& out);
bool loadGlbFile(const std::string& path, MeshData& out);

std::vector<std::string> listModelFiles(const std::string& dir);  // .obj + .glb
