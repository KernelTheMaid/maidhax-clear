#include "modules/misc/objLoader.hpp"
#include "Includes/log.h"

#include <fstream>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

// ---------------------------------------------------------------------
// Безопасные хелперы (работают и при -fno-exceptions)
// ---------------------------------------------------------------------
namespace {

int jsonInt(const json& j, const char* key, int def) {
    auto it = j.find(key);
    if (it == j.end() || !it->is_number_integer()) return def;
    return it->get<int>();
}
std::string jsonStr(const json& j, const char* key, const char* def = "") {
    auto it = j.find(key);
    if (it == j.end() || !it->is_string()) return def;
    return it->get<std::string>();
}
int jsonIdx(const json& j, const char* key) {
    auto it = j.find(key);
    if (it == j.end() || !it->is_number_integer()) return -1;
    return it->get<int>();
}

struct GlbChunks {
    std::vector<uint8_t> jsonChunk;
    std::vector<uint8_t> binChunk;
};

bool readAllBytes(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return false;
    f.seekg(0, std::ios::end);
    std::streamsize sz = f.tellg();
    f.seekg(0, std::ios::beg);
    out.resize((size_t)sz);
    f.read((char*)out.data(), sz);
    return true;
}

bool parseGlb(const std::vector<uint8_t>& data, GlbChunks& out) {
    if (data.size() < 12) { LOGE("[GLB] too small"); return false; }
    uint32_t magic, version, length;
    std::memcpy(&magic,   data.data() + 0, 4);
    std::memcpy(&version, data.data() + 4, 4);
    std::memcpy(&length,  data.data() + 8, 4);

    if (magic != 0x46546C67) { LOGE("[GLB] bad magic 0x%x", magic); return false; }
    if (version != 2)        { LOGE("[GLB] version %u not supported", version); return false; }
    if (length > data.size()){ LOGE("[GLB] truncated"); return false; }

    size_t off = 12;
    while (off + 8 <= data.size()) {
        uint32_t chunkLen, chunkType;
        std::memcpy(&chunkLen,  data.data() + off, 4);
        std::memcpy(&chunkType, data.data() + off + 4, 4);
        off += 8;
        if (off + chunkLen > data.size()) return false;
        if (chunkType == 0x4E4F534A)
            out.jsonChunk.assign(data.begin() + off, data.begin() + off + chunkLen);
        else if (chunkType == 0x004E4942)
            out.binChunk.assign(data.begin() + off, data.begin() + off + chunkLen);
        off += chunkLen;
    }
    return !out.jsonChunk.empty();
}

// ---------- accessors ----------
bool readAccessorFloats(const json& j, const std::vector<uint8_t>& bin,
                        int accIdx, int comps, std::vector<float>& out) {
    auto accsIt = j.find("accessors");
    if (accsIt == j.end() || !accsIt->is_array()) return false;
    const auto& accs = *accsIt;
    if (accIdx < 0 || accIdx >= (int)accs.size()) return false;
    const auto& acc = accs[accIdx];

    if (jsonInt(acc, "componentType", 0) != 5126) return false; // FLOAT only

    std::string expect = (comps == 2) ? "VEC2" : (comps == 3) ? "VEC3" :
                         (comps == 4) ? "VEC4" : "SCALAR";
    if (jsonStr(acc, "type") != expect) return false;

    int count    = jsonInt(acc, "count", 0);
    int bvIdx    = jsonIdx(acc, "bufferView");
    if (count <= 0 || bvIdx < 0) return false;

    auto bvsIt = j.find("bufferViews");
    if (bvsIt == j.end() || !bvsIt->is_array()) return false;
    const auto& bvs = *bvsIt;
    if (bvIdx >= (int)bvs.size()) return false;
    const auto& bv = bvs[bvIdx];

    int byteOff    = jsonInt(bv, "byteOffset", 0) + jsonInt(acc, "byteOffset", 0);
    int byteStride = jsonInt(bv, "byteStride", comps * 4);
    if (byteOff < 0 || byteStride < comps * 4) return false;
    if ((size_t)byteOff + (size_t)count * byteStride > bin.size()) return false;

    out.resize((size_t)count * comps);
    for (int i = 0; i < count; ++i) {
        const float* f = reinterpret_cast<const float*>(bin.data() + byteOff + (size_t)i * byteStride);
        for (int c = 0; c < comps; ++c) out[(size_t)i * comps + c] = f[c];
    }
    return true;
}

bool readAccessorIndices(const json& j, const std::vector<uint8_t>& bin,
                         int accIdx, std::vector<int32_t>& out) {
    auto accsIt = j.find("accessors");
    if (accsIt == j.end() || !accsIt->is_array()) return false;
    const auto& accs = *accsIt;
    if (accIdx < 0 || accIdx >= (int)accs.size()) return false;
    const auto& acc = accs[accIdx];

    int ct    = jsonInt(acc, "componentType", 0);
    int count = jsonInt(acc, "count", 0);
    int bvIdx = jsonIdx(acc, "bufferView");
    if (count <= 0 || bvIdx < 0) return false;

    auto bvsIt = j.find("bufferViews");
    if (bvsIt == j.end() || !bvsIt->is_array()) return false;
    const auto& bvs = *bvsIt;
    if (bvIdx >= (int)bvs.size()) return false;
    const auto& bv = bvs[bvIdx];

    int byteOff = jsonInt(bv, "byteOffset", 0) + jsonInt(acc, "byteOffset", 0);
    int stride  = (ct == 5125) ? 4 : (ct == 5123) ? 2 : 1;
    if (byteOff < 0) return false;
    if ((size_t)byteOff + (size_t)count * stride > bin.size()) return false;

    out.resize(count);
    for (int i = 0; i < count; ++i) {
        const uint8_t* p = bin.data() + byteOff + (size_t)i * stride;
        int32_t v = 0;
        if (ct == 5121)      v = *p;
        else if (ct == 5123) { uint16_t u; std::memcpy(&u, p, 2); v = u; }
        else if (ct == 5125) { uint32_t u; std::memcpy(&u, p, 4); v = (int32_t)u; }
        else return false;
        out[i] = v;
    }
    return true;
}

// ---------- node TRS ----------
struct Transform {
    float tx = 0, ty = 0, tz = 0;
    float qx = 0, qy = 0, qz = 0, qw = 1;
    float sx = 1, sy = 1, sz = 1;
    bool  identity = true;
};

void readFloat3(const json& node, const char* key, float& a, float& b, float& c, bool& dirty) {
    auto it = node.find(key);
    if (it == node.end() || !it->is_array() || it->size() < 3) return;
    if (!(*it)[0].is_number() || !(*it)[1].is_number() || !(*it)[2].is_number()) return;
    a = (*it)[0].get<float>();
    b = (*it)[1].get<float>();
    c = (*it)[2].get<float>();
    dirty = true;
}

Transform readNodeTRS(const json& node) {
    Transform t;
    readFloat3(node, "translation", t.tx, t.ty, t.tz, t.identity);
    readFloat3(node, "scale",       t.sx, t.sy, t.sz, t.identity);

    auto it = node.find("rotation");
    if (it != node.end() && it->is_array() && it->size() >= 4 &&
        (*it)[0].is_number() && (*it)[1].is_number() &&
        (*it)[2].is_number() && (*it)[3].is_number()) {
        t.qx = (*it)[0].get<float>();
        t.qy = (*it)[1].get<float>();
        t.qz = (*it)[2].get<float>();
        t.qw = (*it)[3].get<float>();
        t.identity = false;
    }
    return t;
}

void applyTransform(Vector3& v, const Transform& t) {
    if (t.identity) return;
    float x = v.x * t.sx, y = v.y * t.sy, z = v.z * t.sz;
    float qx = t.qx, qy = t.qy, qz = t.qz, qw = t.qw;
    float rx = x*(1-2*qy*qy-2*qz*qz) + y*(2*qx*qy-2*qz*qw)   + z*(2*qx*qz+2*qy*qw);
    float ry = x*(2*qx*qy+2*qz*qw)   + y*(1-2*qx*qx-2*qz*qz) + z*(2*qy*qz-2*qx*qw);
    float rz = x*(2*qx*qz-2*qy*qw)   + y*(2*qy*qz+2*qx*qw)   + z*(1-2*qx*qx-2*qy*qy);
    v.x = rx + t.tx;
    v.y = ry + t.ty;
    v.z = rz + t.tz;
}

// ---------- сборка примитивов ----------
void collectPrimitives(const json& j, const std::vector<uint8_t>& bin,
                       const Transform& tr, MeshData& out) {
    auto meshesIt = j.find("meshes");
    if (meshesIt == j.end() || !meshesIt->is_array()) return;

    for (const auto& mesh : *meshesIt) {
        auto primsIt = mesh.find("primitives");
        if (primsIt == mesh.end() || !primsIt->is_array()) continue;

        for (const auto& prim : *primsIt) {
            auto attrIt = prim.find("attributes");
            if (attrIt == prim.end() || !attrIt->is_object()) continue;

            int posIdx = jsonIdx(*attrIt, "POSITION");
            if (posIdx < 0) continue;

            std::vector<float> pos, nrm, uv;
            if (!readAccessorFloats(j, bin, posIdx, 3, pos)) continue;

            int nrmIdx = jsonIdx(*attrIt, "NORMAL");
            bool hasN = (nrmIdx >= 0) && readAccessorFloats(j, bin, nrmIdx, 3, nrm);
            int uvIdx  = jsonIdx(*attrIt, "TEXCOORD_0");
            bool hasU  = (uvIdx  >= 0) && readAccessorFloats(j, bin, uvIdx, 2, uv);

            int32_t base = (int32_t)out.vertices.size();
            for (size_t i = 0; i + 2 < pos.size(); i += 3) {
                Vector3 v{pos[i], pos[i+1], pos[i+2]};
                applyTransform(v, tr);
                out.vertices.push_back(v);
            }
            if (hasN) {
                for (size_t i = 0; i + 2 < nrm.size(); i += 3)
                    out.normals.push_back({ nrm[i], nrm[i+1], nrm[i+2] });
            }
            if (hasU) {
                for (size_t i = 0; i + 1 < uv.size(); i += 2)
                    out.uvs.push_back({ uv[i], 1.0f - uv[i+1] }); // V flip
            }

            int idxAcc = jsonIdx(prim, "indices");
            std::vector<int32_t> idx;
            if (idxAcc >= 0 && readAccessorIndices(j, bin, idxAcc, idx)) {
                for (auto v : idx) out.triangles.push_back(base + v);
            } else {
                size_t vc = pos.size() / 3;
                for (size_t i = 0; i < vc; ++i) out.triangles.push_back(base + (int32_t)i);
            }
        }
    }
}

// ищет первую baseColorTexture в материалах
void extractTexture(const json& j, const GlbChunks& chunks,
                    const std::string& dir, MeshData& out) {
    auto matsIt = j.find("materials");
    if (matsIt == j.end() || !matsIt->is_array()) return;
    auto texsIt = j.find("textures");
    auto imgsIt = j.find("images");
    auto bvsIt  = j.find("bufferViews");
    if (texsIt == j.end() || !texsIt->is_array()) return;
    if (imgsIt == j.end() || !imgsIt->is_array()) return;

    for (const auto& mat : *matsIt) {
        auto pbrIt = mat.find("pbrMetallicRoughness");
        if (pbrIt == mat.end() || !pbrIt->is_object()) continue;
        auto bctIt = pbrIt->find("baseColorTexture");
        if (bctIt == pbrIt->end() || !bctIt->is_object()) continue;

        int texIdx = jsonIdx(*bctIt, "index");
        if (texIdx < 0 || texIdx >= (int)texsIt->size()) continue;

        const auto& tex = (*texsIt)[texIdx];
        int imgIdx = jsonIdx(tex, "source");
        if (imgIdx < 0 || imgIdx >= (int)imgsIt->size()) continue;

        const auto& img = (*imgsIt)[imgIdx];

        int bvIdx = jsonIdx(img, "bufferView");
        if (bvIdx >= 0 && bvsIt != j.end() && bvsIt->is_array() &&
            bvIdx < (int)bvsIt->size()) {
            const auto& bv = (*bvsIt)[bvIdx];
            int off = jsonInt(bv, "byteOffset", 0);
            int len = jsonInt(bv, "byteLength", 0);
            if (off < 0 || len <= 0) continue;
            if ((size_t)off + (size_t)len > chunks.binChunk.size()) continue;
            out.embeddedTexture.assign(chunks.binChunk.begin() + off,
                                       chunks.binChunk.begin() + off + len);
            out.embeddedExt = jsonStr(img, "mimeType", "image/png");
            LOGI("[GLB]   embedded tex: %s (%d bytes)", out.embeddedExt.c_str(), len);
            return;
        }

        std::string uri = jsonStr(img, "uri");
        if (!uri.empty()) {
            if (uri.compare(0, 5, "data:") == 0) {
                LOGI("[GLB]   data-uri texture skipped");
                return;
            }
            out.texturePath = dir + uri;
            LOGI("[GLB]   external tex: %s", out.texturePath.c_str());
            return;
        }
    }
}

} // namespace

// =====================================================================
// main
// =====================================================================
bool loadGlbFile(const std::string& path, MeshData& out) {
    std::vector<uint8_t> raw;
    if (!readAllBytes(path, raw)) { LOGE("[GLB] cannot read %s", path.c_str()); return false; }

    GlbChunks chunks;
    if (!parseGlb(raw, chunks)) return false;

    // ---- KEY: 4-arg parse, не бросает ----
    json j = json::parse(chunks.jsonChunk.begin(), chunks.jsonChunk.end(),
                         nullptr, /*allow_exceptions=*/false);
    if (j.is_discarded()) { LOGE("[GLB] json parse failed"); return false; }
    if (!j.is_object())   { LOGE("[GLB] json root not object"); return false; }

    out = {};
    size_t slash = path.find_last_of('/');
    out.name = (slash == std::string::npos) ? path : path.substr(slash + 1);
    std::string dir = (slash == std::string::npos) ? "" : path.substr(0, slash + 1);

    // ---- geometry ----
    auto nodesIt = j.find("nodes");
    if (nodesIt != j.end() && nodesIt->is_array()) {
        for (const auto& node : *nodesIt) {
            if (jsonIdx(node, "mesh") < 0) continue;
            Transform tr = readNodeTRS(node);
            collectPrimitives(j, chunks.binChunk, tr, out);
        }
    }
    if (out.vertices.empty())
        collectPrimitives(j, chunks.binChunk, Transform{}, out);

    if (out.vertices.empty() || out.triangles.empty()) {
        LOGE("[GLB] '%s': no geometry", out.name.c_str());
        return false;
    }

    while (out.normals.size() < out.vertices.size()) out.normals.push_back({0,0,0});
    while (out.uvs.size()     < out.vertices.size()) out.uvs.push_back({0,0});

    bool anyN = false;
    for (auto& n : out.normals) if (n.x||n.y||n.z) { anyN = true; break; }
    if (!anyN) out.normals.clear();
    out.hasNormals = !out.normals.empty();

    bool anyUV = false;
    for (auto& uv : out.uvs) if (uv.x||uv.y) { anyUV = true; break; }
    if (!anyUV) out.uvs.clear();
    out.hasUVs = !out.uvs.empty();

    for (auto& v : out.vertices) {
        out.boundsMin.x = std::min(out.boundsMin.x, v.x); out.boundsMax.x = std::max(out.boundsMax.x, v.x);
        out.boundsMin.y = std::min(out.boundsMin.y, v.y); out.boundsMax.y = std::max(out.boundsMax.y, v.y);
        out.boundsMin.z = std::min(out.boundsMin.z, v.z); out.boundsMax.z = std::max(out.boundsMax.z, v.z);
    }

    extractTexture(j, chunks, dir, out);

    LOGI("[GLB] '%s': %zu v / %zu uv / %zu tri%s%s",
         out.name.c_str(), out.vertices.size(), out.uvs.size(), out.triangles.size()/3,
         out.hasUVs ? " UV" : "",
         (!out.embeddedTexture.empty() || !out.texturePath.empty()) ? " TEX" : "");
    return true;
}
