#include "modules/misc/objLoader.hpp"
#include "Includes/log.h"
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <algorithm>
#include <cstring>
#include <cctype>
#include <dirent.h>

namespace {
    inline std::string toLower(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c){ return (char)std::tolower(c); });
        return s;
    }
    inline void trim(std::string& s) {
        while (!s.empty() && (s.back()=='\r'||s.back()=='\n'||s.back()==' '||s.back()=='\t')) s.pop_back();
        size_t i = 0; while (i < s.size() && (s[i]==' '||s[i]=='\t')) ++i;
        if (i) s.erase(0, i);
    }

    // map_Kd: строка может быть с опциями (-s 1 1 1, -o 0 0 0, ...) и/или в кавычках.
    // Имя файла всегда идёт ПОСЛЕДНИМ.
    std::string extractFilename(const std::string& rest) {
        std::string s = rest; trim(s);
        if (s.empty()) return {};
        // quoted: map_Kd "my file.png"
        if (s[0] == '"') {
            size_t end = s.find('"', 1);
            if (end != std::string::npos) return s.substr(1, end - 1);
        }
        // иначе — последний токен
        size_t last = s.find_last_of(" \t");
        if (last == std::string::npos) return s;
        return s.substr(last + 1);
    }

    std::string parseMtlForTexture(const std::string& mtlPath) {
        std::ifstream f(mtlPath);
        if (!f.is_open()) { LOGE("[OBJ] cannot open mtl: %s", mtlPath.c_str()); return {}; }
        std::string line;
        while (std::getline(f, line)) {
            trim(line);
            if (line.size() > 7 && toLower(line).compare(0, 7, "map_kd ") == 0) {
                std::string tex = extractFilename(line.substr(7));
                if (!tex.empty()) return tex;
            }
        }
        return {};
    }
}

std::vector<std::string> listModelFiles(const std::string& dir) {
    std::vector<std::string> out;
    DIR* d = opendir(dir.c_str());
    if (!d) { LOGE("listModelFiles: cannot open %s", dir.c_str()); return out; }
    struct dirent* ent;
    while ((ent = readdir(d))) {
        std::string lower = toLower(ent->d_name);
        if (lower.size() > 4 &&
            (lower.substr(lower.size()-4) == ".obj" || lower.substr(lower.size()-4) == ".glb"))
            out.push_back(dir + ent->d_name);
    }
    closedir(d);
    std::sort(out.begin(), out.end());
    return out;
}

bool loadObjFile(const std::string& path, MeshData& out) {
    std::ifstream f(path);
    if (!f.is_open()) return false;

    out = {};
    size_t slash = path.find_last_of('/');
    out.name = (slash == std::string::npos) ? path : path.substr(slash + 1);
    std::string objDir = (slash == std::string::npos) ? "" : path.substr(0, slash + 1);

    std::vector<Vector3> tmpVerts, tmpNorms;
    std::vector<ObjUV>   tmpUVs;
    tmpVerts.reserve(4096); tmpNorms.reserve(4096); tmpUVs.reserve(4096);

    struct VKey { int32_t v, vt, vn; bool operator==(const VKey& o) const { return v==o.v && vt==o.vt && vn==o.vn; } };
    struct VKeyHash {
        size_t operator()(const VKey& k) const {
            size_t h = (size_t)(uint32_t)k.v;
            h = h * 1000003ULL + (uint32_t)k.vt;
            h = h * 1000003ULL + (uint32_t)k.vn;
            return h;
        }
    };
    std::unordered_map<VKey, uint32_t, VKeyHash> dedup;
    dedup.reserve(4096);

    std::string mtlLib;
    std::string line;
    line.reserve(256);

    while (std::getline(f, line)) {
        if (line.size() < 2) continue;
        const char c0 = line[0], c1 = line[1];

        if (c0 == 'v' && c1 == ' ') {
            std::istringstream ss(line.c_str() + 2);
            Vector3 v{}; ss >> v.x >> v.y >> v.z;
            tmpVerts.push_back(v);
        }
        else if (c0 == 'v' && c1 == 't') {
            std::istringstream ss(line.c_str() + 3);
            ObjUV uv{}; ss >> uv.x >> uv.y;
            tmpUVs.push_back(uv);
        }
        else if (c0 == 'v' && c1 == 'n') {
            std::istringstream ss(line.c_str() + 3);
            Vector3 n{}; ss >> n.x >> n.y >> n.z;
            tmpNorms.push_back(n);
        }
        else if (line.compare(0, 7, "mtllib ") == 0) {
            mtlLib = line.substr(7); trim(mtlLib);
        }
        else if (c0 == 'f' && c1 == ' ') {
            std::istringstream ss(line.c_str() + 2);
            std::vector<VKey> face; face.reserve(4);
            std::string tok;
            while (ss >> tok) {
                int vi=0, ti=0, ni=0;
                size_t p1 = tok.find('/');
                if (p1 == std::string::npos) vi = std::stoi(tok);
                else {
                    vi = std::stoi(tok.substr(0, p1));
                    size_t p2 = tok.find('/', p1 + 1);
                    if (p2 == std::string::npos) {
                        if (p1 + 1 < tok.size()) ti = std::stoi(tok.substr(p1 + 1));
                    } else {
                        if (p2 > p1 + 1) ti = std::stoi(tok.substr(p1 + 1, p2 - p1 - 1));
                        if (p2 + 1 < tok.size()) ni = std::stoi(tok.substr(p2 + 1));
                    }
                }
                face.push_back({vi, ti, ni});
            }
            if (face.size() < 3) continue;

            const int nv = (int)tmpVerts.size(), nt = (int)tmpUVs.size(), nn = (int)tmpNorms.size();
            auto resolve = [](int idx, int count) -> int {
                if (idx > 0) return idx - 1;
                if (idx < 0) return count + idx;
                return -1;
            };

            for (size_t i = 1; i + 1 < face.size(); ++i) {
                int order[3] = { 0, (int)i, (int)(i + 1) };
                for (int k = 0; k < 3; ++k) {
                    int vi = resolve(face[order[k]].v,  nv);
                    int ti = resolve(face[order[k]].vt, nt);
                    int ni = resolve(face[order[k]].vn, nn);
                    if (vi < 0 || vi >= nv) continue;

                    VKey key{vi, ti, ni};
                    auto it = dedup.find(key);
                    uint32_t outIdx;
                    if (it == dedup.end()) {
                        outIdx = (uint32_t)out.vertices.size();
                        out.vertices.push_back(tmpVerts[vi]);
                        out.uvs.push_back((ti >= 0 && ti < nt) ? tmpUVs[ti] : ObjUV{0,0});
                        out.normals.push_back((ni >= 0 && ni < nn) ? tmpNorms[ni] : Vector3{0,0,0});
                        dedup[key] = outIdx;
                    } else outIdx = it->second;
                    out.triangles.push_back((int32_t)outIdx);
                }
            }
        }
    }

    if (out.vertices.empty() || out.triangles.empty()) return false;

    bool anyN = false;
    for (auto& n : out.normals) if (n.x||n.y||n.z) { anyN = true; break; }
    if (!anyN) out.normals.clear();
    out.hasNormals = !out.normals.empty();

    bool anyUV = false;
    for (auto& uv : out.uvs) if (uv.x||uv.y) { anyUV = true; break; }
    if (!anyUV || out.uvs.size() != out.vertices.size()) out.uvs.clear();
    out.hasUVs = !out.uvs.empty();

    for (auto& v : out.vertices) {
        out.boundsMin.x = std::min(out.boundsMin.x, v.x); out.boundsMax.x = std::max(out.boundsMax.x, v.x);
        out.boundsMin.y = std::min(out.boundsMin.y, v.y); out.boundsMax.y = std::max(out.boundsMax.y, v.y);
        out.boundsMin.z = std::min(out.boundsMin.z, v.z); out.boundsMax.z = std::max(out.boundsMax.z, v.z);
    }

    if (!mtlLib.empty()) {
        std::string mtlPath = objDir + mtlLib;
        std::string tex = parseMtlForTexture(mtlPath);
        if (!tex.empty()) {
            std::replace(tex.begin(), tex.end(), '\\', '/');
            if (tex.size() && tex[0] == '/') out.texturePath = tex;
            else                              out.texturePath = objDir + tex;
            LOGI("[OBJ]   tex -> %s", out.texturePath.c_str());
        }
    }

    LOGI("[OBJ] '%s': %zu v / %zu uv / %zu tri%s%s",
         out.name.c_str(), out.vertices.size(), out.uvs.size(),
         out.triangles.size()/3,
         out.hasUVs ? " UV" : "",
         out.texturePath.empty() ? "" : " TEX");
    return true;
}
