#include "modules/misc/runtimeObjSpawner.hpp"
#include "core/module_registry.hpp"
#include "Includes/log.h"

#include <imgui.h>
#include <cstring>
#include <chrono>
#include <fstream>
#include <sys/syscall.h>
#include <unistd.h>

#include "libs/stb/stb_image.h"

#define OBJ_LOG(...)  LOGI("[OBJ] " __VA_ARGS__)
#define OBJ_ERR(...)  LOGE("[OBJ] " __VA_ARGS__)
// ---------- диагностические хелперы ----------
static std::string objStr(IL2CPP::Object s) {
    if (!s.valid()) return "<null>";
    return IL2CPP::String(s.get()).toUtf8();
}
static std::string objName(IL2CPP::Object o) {
    if (!o.valid()) return "<null>";
    auto m = o.getMethod("get_name", 0);
    if (!m.valid()) return "?";
    IL2CPP::Object n = m();
    return n.valid() ? objStr(n) : "?";
}
static bool objBool(IL2CPP::Object o, const char* meth, bool def=false) {
    if (!o.valid()) return def;
    auto m = o.getMethod(meth, 0);
    if (!m.valid()) return def;
    IL2CPP::Object r = m();
    if (!r.valid() || !il2cpp_object_unbox) return def;
    return *(bool*)il2cpp_object_unbox(r.get());
}
static int32_t objInt(IL2CPP::Object o, const char* meth, int32_t def=0) {
    if (!o.valid()) return def;
    auto m = o.getMethod(meth, 0);
    if (!m.valid()) return def;
    IL2CPP::Object r = m();
    if (!r.valid() || !il2cpp_object_unbox) return def;
    return *(int32_t*)il2cpp_object_unbox(r.get());
}
static Vector3 objVec3(IL2CPP::Object o, const char* meth) {
    if (!o.valid()) return {};
    auto m = o.getMethod(meth, 0);
    if (!m.valid()) return {};
    IL2CPP::Object r = m();
    if (!r.valid() || !il2cpp_object_unbox) return {};
    return *(Vector3*)il2cpp_object_unbox(r.get());
}
static Color objColor(IL2CPP::Object o, const char* meth) {
    if (!o.valid()) return {};
    auto m = o.getMethod(meth, 0);
    if (!m.valid()) return {};
    IL2CPP::Object r = m();
    if (!r.valid() || !il2cpp_object_unbox) return {};
    return *(Color*)il2cpp_object_unbox(r.get());
}
static std::string shaderName(IL2CPP::Object mat) {
    if (!mat.valid()) return "<no mat>";
    auto gs = mat.getMethod("get_shader", 0);
    if (!gs.valid()) return "<no get_shader>";
    IL2CPP::Object sh = gs();
    if (!sh.valid()) return "<null shader>";
    return objName(sh);
}

// boxed enum (для CreatePrimitive и прочих enum-параметров)
static IL2CPP::Object boxEnum(IL2CPP::Class ec, int v) {
    if (!ec.valid() || !il2cpp_object_new || !il2cpp_class_get_fields ||
        !il2cpp_field_get_name || !il2cpp_field_set_value) return {};
    void* o = il2cpp_object_new(ec.get());
    if (!o) return {};
    void* it = nullptr;
    while (void* f = il2cpp_class_get_fields(ec.get(), &it)) {
        const char* fn = il2cpp_field_get_name(f);
        if (fn && strcmp(fn, "value__") == 0) { il2cpp_field_set_value(o, f, &v); break; }
    }
    return IL2CPP::Object(o);
}

// снять текстуры и выставить белый оттенок (clone-материал)
static void stripAndWhiten(IL2CPP::Object& clone) {
    if (auto sm = clone.getMethod("set_mainTexture", 1); sm.valid())
        sm(IL2CPP::Object(nullptr));

    if (auto hasProp = clone.getMethodMatch("HasProperty", 1, "System.String"); hasProp.valid()) {
        const char* texProps[] = { "_BaseMap", "_MainTex", "_BaseColorMap" };
        for (auto pn : texProps) {
            IL2CPP::Object has = hasProp(monoStringfy(pn));
            if (has.valid() && il2cpp_object_unbox &&
                *(bool*)il2cpp_object_unbox(has.get())) {
                if (auto st = clone.getMethodMatch("SetTexture", 2, "System.String"); st.valid())
                    st(monoStringfy(pn), IL2CPP::Object(nullptr));
            }
        }
        const char* colorProps[] = { "_BaseColor", "_Color", "_TintColor" };
        for (auto pn : colorProps) {
            IL2CPP::Object has = hasProp(monoStringfy(pn));
            if (has.valid() && il2cpp_object_unbox &&
                *(bool*)il2cpp_object_unbox(has.get())) {
                if (auto sc = clone.getMethodMatch("SetColor", 2, "System.String"); sc.valid())
                    sc(monoStringfy(pn), Color{1,1,1,1});
            }
        }
    }

    if (auto sc = clone.getMethod("set_color", 1); sc.valid())
        sc(Color{1,1,1,1});
}

static void dumpMaterialState(const char* tag, IL2CPP::Object mat) {
    if (!mat.valid()) { OBJ_ERR("%s: material null", tag); return; }
    OBJ_LOG("%s: mat=%p shader='%s'", tag, mat.get(), shaderName(mat).c_str());

    // цвет
    if (auto gm = mat.getMethod("get_color", 0); gm.valid()) {
        IL2CPP::Object c = gm();
        if (c.valid() && il2cpp_object_unbox) {
            Color col = *(Color*)il2cpp_object_unbox(c.get());
            OBJ_LOG("  _Color = (%.2f %.2f %.2f %.2f)", col.r, col.g, col.b, col.a);
        }
    }
    // _BaseColor (URP/HDRP)
    if (auto hasP = mat.getMethodMatch("HasProperty", 1, "System.String"); hasP.valid()) {
        IL2CPP::Object h = hasP(monoStringfy("_BaseColor"));
        bool hasBC = h.valid() && il2cpp_object_unbox && *(bool*)il2cpp_object_unbox(h.get());
        if (hasBC) {
            if (auto gc = mat.getMethodMatch("GetColor", 1, "System.String"); gc.valid()) {
                IL2CPP::Object c = gc(monoStringfy("_BaseColor"));
                if (c.valid() && il2cpp_object_unbox) {
                    Color col = *(Color*)il2cpp_object_unbox(c.get());
                    OBJ_LOG("  _BaseColor = (%.2f %.2f %.2f %.2f)", col.r, col.g, col.b, col.a);
                }
            }
        }
    }
    // main texture
    if (auto gm = mat.getMethod("get_mainTexture", 0); gm.valid()) {
        IL2CPP::Object t = gm();
        OBJ_LOG("  _MainTex = %p", t.get());
    }
}

static void dumpRendererState(const char* tag, IL2CPP::Object go) {
    if (!go.valid()) { OBJ_ERR("%s: GO null", tag); return; }
    OBJ_LOG("%s: GO='%s' ptr=%p", tag, objName(go).c_str(), go.get());
    OBJ_LOG("  activeSelf=%d activeInHierarchy=%d layer=%d",
            (int)objBool(go, "get_activeSelf", true),
            (int)objBool(go, "get_activeInHierarchy", true),
            (int)objInt(go, "get_layer", 0));

    auto gtr = go.getMethod("get_transform", 0);
    if (!gtr.valid()) { OBJ_ERR("  no transform"); return; }
    IL2CPP::Object tr = gtr();
    if (!tr.valid()) { OBJ_ERR("  transform null"); return; }
    OBJ_LOG("  pos=(%.2f %.2f %.2f) lossyScale=(%.3f %.3f %.3f)",
            objVec3(tr, "get_position").x, objVec3(tr, "get_position").y, objVec3(tr, "get_position").z,
            objVec3(tr, "get_lossyScale").x, objVec3(tr, "get_lossyScale").y, objVec3(tr, "get_lossyScale").z);

    // renderer
    if (auto gc = go.getMethod("GetComponent", 1); gc.valid()) {
        IL2CPP::Object t = IL2CPP::getTypeObject("UnityEngine.MeshRenderer");
        if (t.valid()) {
            IL2CPP::Object r = gc(t);
            if (r.valid()) {
                OBJ_LOG("  renderer: enabled=%d isVisible=%d",
                        (int)objBool(r, "get_enabled", false),
                        (int)objBool(r, "get_isVisible", false));
                Vector3 bMin = objVec3(r, "get_bounds_min");
                Vector3 bMax = objVec3(r, "get_bounds_max");
                OBJ_LOG("  renderer.bounds min=(%.2f %.2f %.2f) max=(%.2f %.2f %.2f)",
                        bMin.x, bMin.y, bMin.z, bMax.x, bMax.y, bMax.z);
                if (auto gsm = r.getMethod("get_sharedMaterial", 0); gsm.valid()) {
                    IL2CPP::Object sm = gsm();
                    OBJ_LOG("  renderer.sharedMaterial=%p", sm.get());
                }
            } else OBJ_ERR("  GetComponent(MeshRenderer)=null");
        }
    }
}
static void dumpRendererBounds(IL2CPP::Object r) {
    if (!r.valid()) return;
    auto gb = r.getMethod("get_bounds", 0);
    if (!gb.valid()) return;
    IL2CPP::Object b = gb();
    if (!b.valid() || !il2cpp_object_unbox) return;
    // Bounds = { Vector3 center; Vector3 extents; }  (24 байта)
    uint8_t* raw = (uint8_t*)il2cpp_object_unbox(b.get());
    Vector3 center  = *(Vector3*)(raw);
    Vector3 extents = *(Vector3*)(raw + sizeof(Vector3));
    OBJ_LOG("  bounds center=(%.2f %.2f %.2f) extents=(%.2f %.2f %.2f)",
            center.x, center.y, center.z, extents.x, extents.y, extents.z);
}
// =====================================================================
// lifecycle
// =====================================================================
void runtimeObjSpawner::onEnable() {
    initFiles();
    OBJ_LOG("onEnable done: %zu files", objFiles.size());
}

void runtimeObjSpawner::onTick() {
    if (pendingLoad) { pendingLoad = false; loadAllModels(); }
    if (pendingClear) { pendingClear = false; clearAll(); }

    if (pendingSingleSpawn >= 0) {
        if (pendingSingleSpawn < (int)models.size())
            spawnOne(models[pendingSingleSpawn], (int)spawned.size());
        pendingSingleSpawn = -1;
    }
    if (pendingDumpDiag) { pendingDumpDiag = false; dumpSceneDiagnostics(); }
    if (running) tickSpawn();
}
void runtimeObjSpawner::dumpSceneDiagnostics() {
    OBJ_LOG("========== SCENE DIAGNOSTICS ==========");

    // --- активная сцена ---
    IL2CPP::Class smClass = IL2CPP::getClass(
        "UnityEngine.CoreModule", "UnityEngine.SceneManagement", "SceneManager");
    if (smClass.valid()) {
        if (auto gas = smClass.getMethod("GetActiveScene", 0); gas.valid()) {
            IL2CPP::Object sc = gas();
            if (sc.valid()) {
                auto gname = sc.getMethod("get_name", 0);
                if (gname.valid()) {
                    IL2CPP::Object n = gname();
                    OBJ_LOG("activeScene='%s'", objStr(n).c_str());
                }
            }
        }
    }

    // --- камеры ---
    IL2CPP::Array cams = IL2CPP::findObjectsOfType("UnityEngine.Camera");
    OBJ_LOG("cameras: %u", cams.length());
    for (auto& c : cams.toVector()) {
        if (!c.valid()) continue;
        OBJ_LOG("  cam '%s' depth=%d mask=0x%x fov=%.1f",
                objName(c).c_str(),
                (int)objInt(c, "get_depth", 0),
                (int)objInt(c, "get_cullingMask", 0),
                (float)objInt(c, "get_fieldOfView", 60));
        OBJ_LOG("    pos=(%.2f %.2f %.2f) near=%.2f far=%.2f",
                objVec3(c, "get_position" == nullptr ? "get_position" : "get_position").x,
                objVec3(c, "get_position").y, objVec3(c, "get_position").z,
                0.0f, 0.0f); // упрощённо, near/far можно вытащить отдельно
    }

    // --- источники света ---
    IL2CPP::Array lights = IL2CPP::findObjectsOfType("UnityEngine.Light");
    OBJ_LOG("lights: %u", lights.length());
    for (auto& l : lights.toVector()) {
        if (!l.valid()) continue;
        int type = objInt(l, "get_type", -1);
        // type: 0=Spot 1=Directional 2=Point 3=Area 4=Disc
        OBJ_LOG("  light '%s' type=%d intensity=%.2f enabled=%d",
                objName(l).c_str(), type,
                (float)objInt(l, "get_intensity", 0),
                (int)objBool(l, "get_enabled", false));
    }

    // --- ambient light ---
    IL2CPP::Class rsClass = IL2CPP::getClass(
        "UnityEngine.CoreModule", "UnityEngine", "RenderSettings");
    if (rsClass.valid()) {
        if (auto ga = rsClass.getMethod("get_ambientLight", 0); ga.valid()) {
            IL2CPP::Object c = ga();
            if (c.valid() && il2cpp_object_unbox) {
                Color col = *(Color*)il2cpp_object_unbox(c.get());
                OBJ_LOG("RenderSettings.ambientLight = (%.3f %.3f %.3f %.3f)",
                        col.r, col.g, col.b, col.a);
            }
        }
    }

    // --- рендереры в сцене ---
    IL2CPP::Array renderers = IL2CPP::findObjectsOfType("UnityEngine.MeshRenderer");
    OBJ_LOG("scene MeshRenderers: %u", renderers.length());
    int shown = 0;
    for (auto& r : renderers.toVector()) {
        if (!r.valid()) continue;
        auto gsm = r.getMethod("get_sharedMaterial", 0);
        if (!gsm.valid()) continue;
        IL2CPP::Object mat = gsm();
        if (!mat.valid()) continue;
        OBJ_LOG("  [%d] '%s' shader='%s'",
                shown++, objName(r).c_str(), shaderName(mat).c_str());
        if (shown >= 30) { OBJ_LOG("  ... (truncated)"); break; }
    }

    OBJ_LOG("========== END DIAGNOSTICS ==========");
}


// =====================================================================
// UI
// =====================================================================
void runtimeObjSpawner::onRender() {
    ImGui::TextWrapped("Dir: %s", modelsDir.c_str());
    ImGui::Text("Files: %zu  Loaded: %zu  Spawned: %zu",
                objFiles.size(), models.size(), spawned.size());

    if (ImGui::Button("Open picker...")) modelBrowser.Open();
    ImGui::SameLine();
    if (ImGui::Button("Load All Models")) pendingLoad = true;

    ImGui::Separator();
    ImGui::Text("Models (click Spawn per row):");

    if (models.empty()) {
        ImGui::TextDisabled("(no models — press Load All Models)");
    } else {
        if (ImGui::BeginTable("##models", 4,
                ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp,
                ImVec2(0, 200))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Model",  ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Info",   ImGuiTableColumnFlags_WidthFixed, 130);
            ImGui::TableSetupColumn("Scale",  ImGuiTableColumnFlags_WidthFixed, 90);
            ImGui::TableSetupColumn("##s",    ImGuiTableColumnFlags_WidthFixed, 80);
            ImGui::TableHeadersRow();

            for (int i = 0; i < (int)models.size(); ++i) {
                auto& m = models[i];
                ImGui::TableNextRow();
                ImGui::PushID(i);

                ImGui::TableNextColumn();
                ImGui::Text("%s", m.data.name.c_str());

                ImGui::TableNextColumn();
                ImGui::Text("%zu tri", m.data.triangles.size() / 3);
                if (m.data.hasUVs)  { ImGui::SameLine(); ImGui::TextColored(ImVec4(0.7,0.9,0.7,1), "UV"); }
                if (!m.data.embeddedTexture.empty())
                    { ImGui::SameLine(); ImGui::TextColored(ImVec4(0.6,0.8,1,1), "embed"); }
                else if (!m.data.texturePath.empty())
                    { ImGui::SameLine(); ImGui::TextColored(ImVec4(0.6,0.8,1,1), "tex"); }

                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(-1);
                ImGui::DragFloat("##sc", &m.scale, 0.01f, 0.01f, 1000.0f, "%.2f");

                ImGui::TableNextColumn();
                if (ImGui::SmallButton("Spawn")) pendingSingleSpawn = i;

                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }

    ImGui::Separator();
    ImGui::SliderInt  ("Chunk size",       &chunkSize,     1, 32);
    ImGui::SliderFloat("Grid spacing",     &gridSpacing,   0.5f, 50.0f);
    ImGui::SliderInt  ("Grid per row",     &gridPerRow,    1, 64);
    ImGui::Checkbox   ("Cook MeshCollider", &cookCollision);

    ImGui::Separator();
    ImGui::TextDisabled("Spawn origin");
    ImGui::DragFloat3("Start pos", &startPos.x, 0.1f);
    ImGui::Checkbox  ("Fixed pos", &useFixedPos);
    if (useFixedPos) ImGui::DragFloat3("Fixed pos##fp", &fixedPos.x, 0.1f);

    ImGui::Separator();
    if (ImGui::Button("Spawn All (chunked)")) {
        if (models.empty()) pendingLoad = true;
        else { nextSpawnIdx = 0; running = true; }
    }
    ImGui::SameLine();
    if (ImGui::Button("Stop")) running = false;
    ImGui::SameLine();
    if (ImGui::Button("Clear All")) pendingClear = true;
ImGui::SameLine();
if (ImGui::Button("Dump Diagnostics")) pendingDumpDiag = true;
    if (!models.empty()) {
        float p = (float)nextSpawnIdx / (float)models.size();
        char lbl[64]; snprintf(lbl, sizeof(lbl), "%d / %zu", nextSpawnIdx, models.size());
        ImGui::ProgressBar(p, ImVec2(-1, 0), lbl);
    }

    // ---- файловый браузер (child-область с обводкой) ----
    if (modelBrowser.IsOpen()) modelBrowser.Display();
    if (modelBrowser.HasSelected()) {
        size_t added = 0;
        for (auto& p : modelBrowser.GetSelected()) {
            if (std::find(objFiles.begin(), objFiles.end(), p) != objFiles.end())
                continue;
            objFiles.push_back(p);
            ++added;
        }
        OBJ_LOG("browser: +%zu models (%zu total)", added, objFiles.size());
        modelBrowser.ClearSelected();
    }
}

void runtimeObjSpawner::onWindow() {
    if (!showWindow) return;
    if (!ImGui::Begin("OBJ Spawner", &showWindow)) { ImGui::End(); return; }
    ImGui::Text("Models: %zu", models.size());
    for (size_t i = 0; i < models.size(); ++i) {
        auto& m = models[i];
        const char* texTag =
        !m.data.embeddedTexture.empty() ? "[embed]" :
        !m.data.texturePath.empty()     ? "[tex]"   : "";
        ImGui::PushID((int)i);
        ImGui::Text("[%c%c%c] %-30s %6zu v %6zu tri %s",
        m.mesh.valid() ? 'M' : '-',
        m.texture.valid() ? 'T' : '-',
        m.material.valid() ? 'm' : '-',
        m.data.name.c_str(),
        m.data.vertices.size(),
        m.data.triangles.size()/3,
        texTag);
        if (!m.data.texturePath.empty())
            ImGui::TextDisabled("      tex: %s", m.data.texturePath.c_str());
        ImGui::PopID();
    }
    ImGui::End();
}

// =====================================================================
// scanning / loading
// =====================================================================
void runtimeObjSpawner::initFiles() {
    modelBrowser.SetEmbedMode(true, ImVec2(0, 280));
    modelBrowser.SetRootDir(modelsDir);
    modelBrowser.SetExtensions({".obj", ".glb"});
}

void runtimeObjSpawner::loadAllModels() {
    models.clear();
    models.reserve(objFiles.size());

    for (auto& path : objFiles) {
        LoadedModel lm;
        auto t0 = std::chrono::steady_clock::now();
        std::string lower = path;
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char c){ return (char)std::tolower(c); });

        bool ok = false;
        if (lower.size() >= 4 && lower.substr(lower.size() - 4) == ".glb")
            ok = loadGlbFile(path, lm.data);
        else
            ok = loadObjFile(path, lm.data);

        if (ok) {
            auto dt = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count();
            OBJ_LOG("loaded '%s' in %lld ms", lm.data.name.c_str(), (long long)dt);
            models.push_back(std::move(lm));
        } else {
            OBJ_ERR("parse failed: %s", path.c_str());
        }
    }
    if (selectedModelIdx >= (int)models.size()) selectedModelIdx = 0;
    OBJ_LOG("loadAllModels: %zu ready", models.size());
}
// =====================================================================
// batch spawn
// =====================================================================
void runtimeObjSpawner::tickSpawn() {
    if (!il2cpp_object_new || !il2cpp_runtime_invoke || !il2cpp_array_new) {
        OBJ_ERR("il2cpp-api not ready, abort");
        running = false; return;
    }
    if (!whiteMaterial.valid()) {
        whiteMaterial = ensureWhiteMaterial();
        if (!whiteMaterial.valid()) { OBJ_ERR("no base material, abort"); running = false; return; }
    }
    int done = 0;
    while (done < chunkSize && nextSpawnIdx < (int)models.size()) {
        spawnOne(models[nextSpawnIdx], (int)spawned.size());
        ++nextSpawnIdx;
        ++done;
    }
    if (nextSpawnIdx >= (int)models.size()) {
        running = false;
        OBJ_LOG("all spawned (%zu total)", spawned.size());
    }
}

// =====================================================================
// spawnOne — main thread only
// =====================================================================
void runtimeObjSpawner::spawnOne(LoadedModel& m, int gridIndex) {
    OBJ_LOG("spawnOne '%s' at grid#%d", m.data.name.c_str(), gridIndex);
    if (m.failed) { OBJ_LOG("  skipped (failed)"); return; }

    if (!whiteMaterial.valid()) {
        whiteMaterial = ensureWhiteMaterial();
        if (!whiteMaterial.valid()) { OBJ_ERR("  no base material"); return; }
    }

    IL2CPP::Object mesh = ensureMesh(m);
    if (!mesh.valid()) { OBJ_ERR("  ensureMesh failed"); m.failed = true; return; }

    IL2CPP::Object mat = ensureMaterial(m);
    if (!mat.valid()) { OBJ_ERR("  ensureMaterial failed, falling back to white"); mat = whiteMaterial; }

    IL2CPP::Class goClass = IL2CPP::getClass("UnityEngine.CoreModule", "UnityEngine", "GameObject");
    if (!goClass.valid()) { OBJ_ERR("  GameObject class missing"); return; }

    void* goPtr = il2cpp_object_new(goClass.get());
    if (!goPtr) { OBJ_ERR("  object_new(GameObject) null"); return; }

    void* ctor1 = il2cpp_class_get_method_from_name(goClass.get(), ".ctor", 1);
    if (!ctor1) { OBJ_ERR("  GameObject(string) ctor not found"); return; }
    {
        void* exc = nullptr;
        void* args[1] = { monoStringfy(m.data.name) };
        il2cpp_runtime_invoke(ctor1, goPtr, args, &exc);
        if (exc) { OBJ_ERR("  ctor threw"); return; }
    }
    IL2CPP::Object goObj(goPtr);

    auto addComp = goObj.getMethod("AddComponent", 1);
    if (!addComp.valid()) { OBJ_ERR("  AddComponent missing"); return; }

    // MeshFilter
    {
        IL2CPP::Object t = IL2CPP::getTypeObject("UnityEngine.MeshFilter");
        if (!t.valid()) { OBJ_ERR("  MeshFilter type missing"); return; }
        IL2CPP::Object c = addComp(t);
        if (!c.valid()) { OBJ_ERR("  AddComponent(MeshFilter) failed"); return; }
        auto sm = c.getMethod("set_sharedMesh", 1);
        if (sm.valid()) sm(mesh);
    }
    // MeshRenderer
    {
        IL2CPP::Object t = IL2CPP::getTypeObject("UnityEngine.MeshRenderer");
        if (!t.valid()) { OBJ_ERR("  MeshRenderer type missing"); return; }
        IL2CPP::Object c = addComp(t);
        if (!c.valid()) { OBJ_ERR("  AddComponent(MeshRenderer) failed"); return; }
        auto sm = c.getMethod("set_sharedMaterial", 1);
        if (sm.valid()) sm(mat);
    }
    // MeshCollider
    if (cookCollision) {
        IL2CPP::Object t = IL2CPP::getTypeObject("UnityEngine.MeshCollider");
        if (t.valid()) {
            IL2CPP::Object c = addComp(t);
            if (c.valid()) {
                auto sm = c.getMethod("set_sharedMesh", 1);
                if (sm.valid()) sm(mesh);
            }
        }
    }

    // position
    Vector3 pos;
    if (useFixedPos) pos = fixedPos;
    else {
        int row = gridIndex / gridPerRow;
        int col = gridIndex % gridPerRow;
        pos = startPos;
        pos.x += col * gridSpacing;
        pos.z += row * gridSpacing;
    }
    if (auto tr = goObj.getTransform(); tr.valid()) {
        tr.setPosition(pos);
        if (m.scale != 1.0f) {
            Vector3 s{ m.scale, m.scale, m.scale };
            if (auto ss = tr.getMethod("set_localScale", 1); ss.valid()) {
                ss(s);
                OBJ_LOG("  scale=%.3f", m.scale);
            } else {
                OBJ_ERR("  set_localScale missing, scale ignored");
            }
        }
    }
    OBJ_LOG("  pos=(%.2f,%.2f,%.2f)", pos.x, pos.y, pos.z);

    spawned.push_back({ goObj });
    OBJ_LOG("spawnOne done");
}

// =====================================================================
// ensureMesh — с UV
// =====================================================================
IL2CPP::Object runtimeObjSpawner::ensureMesh(LoadedModel& m) {
    if (m.mesh.valid()) return m.mesh;

    auto t0 = std::chrono::steady_clock::now();
    OBJ_LOG("ensureMesh '%s': %zu v / %zu uv / %zu tri",
            m.data.name.c_str(), m.data.vertices.size(),
            m.data.uvs.size(), m.data.triangles.size() / 3);

    IL2CPP::Class meshClass = IL2CPP::getClass("UnityEngine.CoreModule", "UnityEngine", "Mesh");
    IL2CPP::Class vec3Class = IL2CPP::getClass("UnityEngine.CoreModule", "UnityEngine", "Vector3");
    if (!meshClass.valid() || !vec3Class.valid()) { OBJ_ERR("  Mesh/Vector3 class missing"); return {}; }

    void* meshPtr = il2cpp_object_new(meshClass.get());
    if (!meshPtr) { OBJ_ERR("  object_new(Mesh) null"); return {}; }

    if (void* ctor = il2cpp_class_get_method_from_name(meshClass.get(), ".ctor", 0)) {
        void* exc = nullptr;
        il2cpp_runtime_invoke(ctor, meshPtr, nullptr, &exc);
        if (exc) { OBJ_ERR("  Mesh ctor threw"); return {}; }
    }
    IL2CPP::Object meshObj(meshPtr);

    // vertices
    {
        void* vArr = il2cpp_array_new(vec3Class.get(), m.data.vertices.size());
        if (!vArr) return {};
        std::memcpy((char*)vArr + kArrayFirstItemOffset,
                    m.data.vertices.data(), m.data.vertices.size() * sizeof(Vector3));
        if (auto s = meshObj.getMethod("set_vertices", 1); s.valid()) s(IL2CPP::Array(vArr));
    }
    // triangles
    {
        void* corlib = il2cpp_get_corlib();
        void* i32 = il2cpp_class_from_name(corlib, "System", "Int32");
        void* tArr = il2cpp_array_new(i32, m.data.triangles.size());
        if (!tArr) return {};
        std::memcpy((char*)tArr + kArrayFirstItemOffset,
                    m.data.triangles.data(), m.data.triangles.size() * sizeof(int32_t));
        if (auto s = meshObj.getMethod("set_triangles", 1); s.valid()) s(IL2CPP::Array(tArr));
    }
    // normals
    if (!m.data.normals.empty() && m.data.normals.size() == m.data.vertices.size()) {
        void* nArr = il2cpp_array_new(vec3Class.get(), m.data.normals.size());
        if (nArr) {
            std::memcpy((char*)nArr + kArrayFirstItemOffset,
                        m.data.normals.data(), m.data.normals.size() * sizeof(Vector3));
            if (auto s = meshObj.getMethod("set_normals", 1); s.valid()) s(IL2CPP::Array(nArr));
        }
    } else {
        if (auto r = meshObj.getMethod("RecalculateNormals", 0); r.valid()) r();
    }
    // UV
    if (m.data.hasUVs && !m.data.uvs.empty()) {
        IL2CPP::Class vec2Class = IL2CPP::getClass("UnityEngine.CoreModule", "UnityEngine", "Vector2");
        if (vec2Class.valid()) {
            // ObjUV {float,float} == Vector2 (8 bytes)
            void* uvArr = il2cpp_array_new(vec2Class.get(), m.data.uvs.size());
            if (uvArr) {
                std::memcpy((char*)uvArr + kArrayFirstItemOffset,
                            m.data.uvs.data(), m.data.uvs.size() * sizeof(ObjUV));
                if (auto s = meshObj.getMethod("set_uv", 1); s.valid()) {
                    s(IL2CPP::Array(uvArr));
                    OBJ_LOG("  set_uv OK (%zu)", m.data.uvs.size());
                }
            }
        } else OBJ_ERR("  Vector2 class missing, skip UV");
    }

    if (auto r = meshObj.getMethod("RecalculateBounds", 0); r.valid()) r();

    auto dt = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();
    OBJ_LOG("  mesh ready in %lld ms (%p)", (long long)dt, meshPtr);

    m.mesh = meshObj;
    return m.mesh;
}

// =====================================================================
// ensureTexture — stb -> Texture2D
// =====================================================================
IL2CPP::Object runtimeObjSpawner::ensureTexture(LoadedModel& m) {
    if (m.texture.valid()) return m.texture;
    if (m.textureFailed) return {};

    // --- 1. получаем сырые байты PNG/JPG ---
    std::vector<uint8_t> bytes;
    std::string src;
    if (!m.data.embeddedTexture.empty()) {
        bytes = m.data.embeddedTexture;
        src = "embedded";
    } else if (!m.data.texturePath.empty()) {
        std::ifstream f(m.data.texturePath, std::ios::binary);
        if (!f.is_open()) {
            OBJ_ERR("tex: cannot open %s", m.data.texturePath.c_str());
            m.textureFailed = true; return {};
        }
        f.seekg(0, std::ios::end);
        bytes.resize((size_t)f.tellg());
        f.seekg(0, std::ios::beg);
        f.read((char*)bytes.data(), bytes.size());
        src = m.data.texturePath;
    } else {
        return {};
    }
    if (bytes.empty()) { m.textureFailed = true; return {}; }

    OBJ_LOG("ensureTexture '%s': %s (%zu bytes)", m.data.name.c_str(), src.c_str(), bytes.size());

    // --- 2. byte[] ---
    void* byteClass = il2cpp_class_from_name(il2cpp_get_corlib(), "System", "Byte");
    if (!byteClass) { m.textureFailed = true; return {}; }
    void* arr = il2cpp_array_new(byteClass, bytes.size());
    if (!arr) { m.textureFailed = true; return {}; }
    std::memcpy((char*)arr + kArrayFirstItemOffset, bytes.data(), bytes.size());

    // --- 3. Texture2D ---
    IL2CPP::Class texClass = IL2CPP::getClass("UnityEngine.CoreModule", "UnityEngine", "Texture2D");
    if (!texClass.valid()) { m.textureFailed = true; return {}; }
    void* tex = il2cpp_object_new(texClass.get());
    if (!tex) { m.textureFailed = true; return {}; }

    // placeholder .ctor(2,2) — LoadImage перезапишет
    if (void* ctor = il2cpp_class_get_method_from_name(texClass.get(), ".ctor", 2)) {
        int32_t w = 2, h = 2;
        void* args[2] = { &w, &h };
        void* exc = nullptr;
        il2cpp_runtime_invoke(ctor, tex, args, &exc);
        if (exc) OBJ_ERR("  Texture2D(2,2) ctor exc");
    }
    IL2CPP::Object texObj(tex);

    // --- 4. IMAGE CONVERSION ---
    bool loaded = false;

    // (a) Texture2D.LoadImage(byte[]) — deprecated, но на некоторых Unity есть
    if (auto li = texObj.getMethod("LoadImage", 1); li.valid()) {
        OBJ_LOG("  try Texture2D.LoadImage(byte[])");
        li(IL2CPP::Array(arr));
        loaded = true;
    }

    // (b) ImageConversion.LoadImage(tex, byte[], bool) — стандартный путь
    if (!loaded) {
        IL2CPP::Class icClass = IL2CPP::getClass(
            "UnityEngine.ImageConversionModule", "UnityEngine", "ImageConversion");
        if (!icClass.valid()) {
            icClass = IL2CPP::Class(IL2CPP::resolveClassAnywherePublic("UnityEngine.ImageConversion"));
        }
        if (icClass.valid()) {
            if (auto li = icClass.getMethod("LoadImage", 3); li.valid()) {
                OBJ_LOG("  try ImageConversion.LoadImage(tex, byte[], bool)");
                IL2CPP::Object r = li(texObj, IL2CPP::Array(arr), false);
                if (r.valid() && il2cpp_object_unbox) {
                    bool ok = *(bool*)il2cpp_object_unbox(r.get());
                    OBJ_LOG("  LoadImage -> %d", (int)ok);
                    loaded = ok;
                } else loaded = true;
            } else if (auto li2 = icClass.getMethod("LoadImage", 2); li2.valid()) {
                OBJ_LOG("  try ImageConversion.LoadImage(tex, byte[])");
                li2(texObj, IL2CPP::Array(arr));
                loaded = true;
            } else OBJ_ERR("  no LoadImage overload in ImageConversion");
        } else OBJ_ERR("  ImageConversion class not found");
    }

    if (!loaded) {
        OBJ_ERR("  no LoadImage succeeded");
        m.textureFailed = true;
        return {};
    }

    // --- 5. проверка + Apply ---
    if (auto gw = texObj.getMethod("get_width", 0); gw.valid()) {
        IL2CPP::Object wv = gw();
        if (wv.valid() && il2cpp_object_unbox)
            OBJ_LOG("  tex width = %d", *(int32_t*)il2cpp_object_unbox(wv.get()));
    }
    if (auto ap = texObj.getMethod("Apply", 0); ap.valid()) ap();

    m.texture = texObj;
    m.textureFailed = false;
    OBJ_LOG("  texture ready (%p)", tex);
    return m.texture;
}
// =====================================================================
// ensureMaterial — копия whiteMaterial + текстура
// =====================================================================
IL2CPP::Object runtimeObjSpawner::ensureMaterial(LoadedModel& m) {
    if (m.material.valid()) return m.material;

    // нет текстуры вообще → общий белый
    if (m.data.texturePath.empty() && m.data.embeddedTexture.empty()) {
        m.material = whiteMaterial;
        return m.material;
    }

    IL2CPP::Object tex = ensureTexture(m);
    if (!tex.valid()) {
        OBJ_LOG("  no texture -> fallback white");
        m.material = whiteMaterial;
        return m.material;
    }

    // клон whiteMaterial
    IL2CPP::Class objClass = IL2CPP::getClass(
        "UnityEngine.CoreModule", "UnityEngine", "Object");
    IL2CPP::Object copy;
    if (objClass.valid()) {
        if (auto inst = objClass.getMethod("Instantiate", 1); inst.valid()) {
            copy = inst(whiteMaterial);
            OBJ_LOG("  material cloned: %p -> %p",
                    whiteMaterial.get(), copy.get());
        }
    }
    if (!copy.valid()) {
        OBJ_ERR("  Instantiate(material) failed");
        m.material = whiteMaterial;
        return m.material;
    }

    // --- все возможные свойства текстуры ---
    if (auto sm = copy.getMethod("set_mainTexture", 1); sm.valid()) {
        sm(tex);
        OBJ_LOG("  set_mainTexture OK");
    }

    // URP/HDRP + explicit _MainTex (перегрузки именно со string-параметром)
    if (auto hasProp = copy.getMethodMatch("HasProperty", 1, "System.String"); hasProp.valid()) {
        const char* texProps[] = { "_BaseMap", "_MainTex", "_BaseColorMap" };
        for (auto pn : texProps) {
            IL2CPP::Object has = hasProp(monoStringfy(pn));
            bool hasIt = has.valid() && il2cpp_object_unbox
                         && *(bool*)il2cpp_object_unbox(has.get());
            if (hasIt) {
                if (auto st = copy.getMethodMatch("SetTexture", 2, "System.String"); st.valid()) {
                    st(monoStringfy(pn), tex);
                    OBJ_LOG("  SetTexture(%s) OK", pn);
                }
            }
        }

        // белый тинт на цветовых свойствах
        const char* colorProps[] = { "_BaseColor", "_Color", "_TintColor" };
        for (auto pn : colorProps) {
            IL2CPP::Object has = hasProp(monoStringfy(pn));
            bool hasIt = has.valid() && il2cpp_object_unbox
                         && *(bool*)il2cpp_object_unbox(has.get());
            if (hasIt) {
                if (auto sc = copy.getMethodMatch("SetColor", 2, "System.String"); sc.valid()) {
                    sc(monoStringfy(pn), Color{1,1,1,1});
                    OBJ_LOG("  SetColor(%s, white) OK", pn);
                }
            }
        }
    }

    if (auto sc = copy.getMethod("set_color", 1); sc.valid())
        sc(Color{1,1,1,1});

    m.material = copy;
    OBJ_LOG("  material ready %p (tex %p)", copy.get(), tex.get());
    return m.material;
}
// =====================================================================
// white material (base)
// =====================================================================
IL2CPP::Object runtimeObjSpawner::ensureWhiteMaterial() {
    OBJ_LOG("ensureWhiteMaterial: start");

    IL2CPP::Class objClass = IL2CPP::getClass(
        "UnityEngine.CoreModule", "UnityEngine", "Object");

    // ---------- 0. материал примитива (CreatePrimitive(Cube)) ----------
    // штатный материал активного пайплайна — гарантированно совместим с рендером сцены
    {
        IL2CPP::Class goClass = IL2CPP::getClass(
            "UnityEngine.CoreModule", "UnityEngine", "GameObject");
        IL2CPP::Class primClass = IL2CPP::getClass(
            "UnityEngine.CoreModule", "UnityEngine", "PrimitiveType");
        auto cp = goClass.valid() ? goClass.getMethod("CreatePrimitive", 1)
                                  : IL2CPP::Method{};
        if (cp.valid() && primClass.valid()) {
            IL2CPP::Object primEnum = boxEnum(primClass, 5);   // PrimitiveType.Cube
            if (primEnum.valid()) {
                IL2CPP::Object cube = cp(primEnum);
                if (cube.valid()) {
                    IL2CPP::Object mat;
                    if (IL2CPP::Object mr = cube.getComponent("UnityEngine.MeshRenderer"); mr.valid()) {
                        if (auto gm = mr.getMethod("get_sharedMaterial", 0); gm.valid())
                            mat = gm();
                    }
                    IL2CPP::Object clone;
                    if (mat.valid() && objClass.valid()) {
                        if (auto inst = objClass.getMethod("Instantiate", 1); inst.valid())
                            clone = inst(mat);
                    }
                    if (auto ds = objClass.getMethod("Destroy", 1); ds.valid())
                        ds(cube);
                    if (clone.valid()) {
                        stripAndWhiten(clone);
                        OBJ_LOG("  primitive-cube material: %p", clone.get());
                        return clone;
                    }
                }
            }
        }
        OBJ_LOG("  primitive strategy failed, falling back to borrow");
    }

    // ---------- 1. BORROW из первого валидного MeshRenderer ----------
    IL2CPP::Array renderers = IL2CPP::findObjectsOfType("UnityEngine.MeshRenderer");
    OBJ_LOG("  scene MeshRenderers: %u", renderers.length());

    for (auto& r : renderers.toVector()) {
        if (!r.valid()) continue;

        // get_sharedMaterial — не создаёт instance-копию, безопасно
        IL2CPP::Object mat;
        if (auto gm = r.getMethod("get_sharedMaterial", 0); gm.valid()) mat = gm();
        if (!mat.valid()) {
            if (auto gm = r.getMethod("get_material", 0); gm.valid()) mat = gm();
        }
        if (!mat.valid()) continue;

        // проверка: у материала есть шейдер?
        IL2CPP::Object shader;
        if (auto gs = mat.getMethod("get_shader", 0); gs.valid()) shader = gs();
        if (!shader.valid()) continue;

        // имя шейдера для лога
        std::string shaderName = "?";
        if (auto gn = shader.getMethod("get_name", 0); gn.valid()) {
            IL2CPP::Object n = gn();
            if (n.valid()) shaderName = IL2CPP::String(n.get()).toUtf8();
        }

        OBJ_LOG("  candidate: renderer=%p shader='%s'", r.get(), shaderName.c_str());

        // клонируем — оригинал сцены не трогаем; не склонировалось — кандидат не годится
        IL2CPP::Object clone;
        if (objClass.valid()) {
            if (auto inst = objClass.getMethod("Instantiate", 1); inst.valid())
                clone = inst(mat);
        }
        if (!clone.valid()) continue;

        stripAndWhiten(clone);

        OBJ_LOG("  borrowed+cloned: %p (shader='%s')", clone.get(), shaderName.c_str());
        return clone;
    }

    // ---------- 2. Shader.Find fallback (только если сцена пустая) ----------
    OBJ_ERR("no usable scene material, Shader.Find fallback");
    if (find_shader && il2cpp_object_new && il2cpp_get_corlib) {
        IL2CPP::Class matClass = IL2CPP::getClass(
            "UnityEngine.CoreModule", "UnityEngine", "Material");
        if (matClass.valid()) {
            // сначала Unlit — рендерится всегда, не зависит от света
            const char* shaders[] = {
                "Unlit/Texture",
                "Unlit/Color",
                "Universal Render Pipeline/Unlit",
                "Sprites/Default",
                "UI/Default",
                "Standard",
                "Universal Render Pipeline/Lit",
                "Legacy Shaders/Diffuse"
            };
            for (auto sn : shaders) {
                void* shader = find_shader(monoStringfy(sn));
                if (!shader) continue;

                void* mat = il2cpp_object_new(matClass.get());
                if (!mat) continue;
                void* ctor = il2cpp_class_get_method_from_name(matClass.get(), ".ctor", 1);
                if (!ctor) continue;

                void* exc = nullptr;
                void* args[1] = { shader };
                il2cpp_runtime_invoke(ctor, mat, args, &exc);
                if (exc) continue;

                IL2CPP::Object matObj(mat);
                if (auto sc = matObj.getMethod("set_color", 1); sc.valid())
                    sc(Color{1,1,1,1});
                if (auto sm = matObj.getMethod("set_mainTexture", 1); sm.valid())
                    sm(IL2CPP::Object(nullptr));

                OBJ_LOG("  material from Shader.Find('%s'): %p", sn, mat);
                return matObj;
            }
        }
    }
    OBJ_ERR("no material available at all");
    return {};
}
// =====================================================================
// cleanup
// =====================================================================
void runtimeObjSpawner::clearAll() {
    running = false;
    nextSpawnIdx = 0;
    pendingSingleSpawn = -1;
    OBJ_LOG("clearAll: %zu objects", spawned.size());

    if (!spawned.empty()) {
        IL2CPP::Class objClass = IL2CPP::getClass("UnityEngine.CoreModule", "UnityEngine", "Object");
        if (objClass.valid()) {
            auto destroy = objClass.getMethod("Destroy", 1);
            if (destroy.valid())
                for (auto& s : spawned)
                    if (s.gameObject.valid()) destroy(s.gameObject);
        }
        spawned.clear();
    }
    // сбрасываем per-model кэш (GC подберёт)
    for (auto& m : models) {
        m.mesh     = {};
        m.texture  = {};
        m.material = {};
        m.failed        = false;
        m.textureFailed = false;
    }
    OBJ_LOG("clearAll done");
}

REGISTER_MODULE(runtimeObjSpawner);
