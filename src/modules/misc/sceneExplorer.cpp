#include "modules/misc/sceneExplorer.hpp"
#include "core/module_registry.hpp"
#include "game/gameFuncs.hpp"
#include "Includes/log.h"
#include <imgui.h>
#include <algorithm>
#include <ctime>
#include <functional>
#include <cstring>

// =====================================================================
// helpers
// =====================================================================
namespace {

bool nameMatches(const std::string& name, const std::string& filter) {
    if (filter.empty()) return true;
    auto lower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c){ return (char)std::tolower(c); });
        return s;
    };
    return lower(name).find(lower(filter)) != std::string::npos;
}

template<class T>
T unboxOr(void* boxed, T fallback) {
    if (!boxed || !il2cpp_object_unbox) return fallback;
    T* p = static_cast<T*>(il2cpp_object_unbox(boxed));
    return p ? *p : fallback;
}

std::string typeNameOf(void* klass) {
    if (!klass || !il2cpp_class_get_name) return "?";
    const char* n = il2cpp_class_get_name(klass);
    return n ? n : "?";
}

} // namespace

// =====================================================================
// time
// =====================================================================
uint64_t sceneExplorer::nowMs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ull + (uint64_t)ts.tv_nsec / 1000000ull;
}

// =====================================================================
// settings panel (onRender)
// =====================================================================
void sceneExplorer::onRender() {
    ImGui::Checkbox("Show Scene Explorer Window", &showWindow);
    ImGui::Checkbox("Show Components",            &showComponents);
    ImGui::InputInt("Auto-refresh (ms, 0=off)",   &autoRefreshMs);
    if (autoRefreshMs < 0) autoRefreshMs = 0;

    if (ImGui::Button("Refresh Now")) needsRefresh = true;

    ImGui::Separator();
    ImGui::Text("Objects cached: %zu", nodes.size());
    ImGui::Text("Selected: %s",
                (selectedIdx >= 0 && selectedIdx < (int)nodes.size())
                    ? nodes[selectedIdx].name.c_str() : "<none>");
}

// =====================================================================
// main window (onWindow)
// =====================================================================
void sceneExplorer::onWindow() {
    if (!showWindow) return;

    if (autoRefreshMs > 0) {
        uint64_t now = nowMs();
        if (now - lastRefreshMs >= (uint64_t)autoRefreshMs) {
            needsRefresh = true;
            lastRefreshMs = now;
        }
    }

    if (needsRefresh) {
        refresh();
        needsRefresh = false;
        lastRefreshMs = nowMs();
    }

    ImGui::SetNextWindowSize(ImVec2(980, 620), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Scene Explorer", &showWindow)) {
        ImGui::End();
        return;
    }

    // --- search ---
    ImGui::SetNextItemWidth(360);
    if (ImGui::InputTextWithHint("##search", "Search by name...",
                                 searchBuffer, sizeof(searchBuffer))) {
        search = searchBuffer;
    }
    ImGui::SameLine();
    if (ImGui::Button("X")) { searchBuffer[0] = 0; search.clear(); }
    ImGui::SameLine();
    if (ImGui::Button("Refresh")) needsRefresh = true;

    ImGui::Separator();

    float leftWidth = ImGui::GetContentRegionAvail().x * 0.45f;
    if (leftWidth < 220) leftWidth = 220;

    ImGui::BeginChild("##tree", ImVec2(leftWidth, 0), true);
    drawTree();
    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild("##details", ImVec2(0, 0), true);
    drawDetails();
    ImGui::EndChild();

    ImGui::End();
}

// =====================================================================
// REFRESH — строим снапшот сцены
// =====================================================================
void sceneExplorer::refresh() {
    nodes.clear();
    roots.clear();
    selectedIdx = -1;
    selectedComponents.clear();
    selectedComponentNames.clear();
    selectedTransform = {};

    if (!il2cpp_domain_get || !il2cpp_class_from_name || !il2cpp_class_get_method_from_name) {
        LOGE("sceneExplorer: il2cpp-api not ready");
        return;
    }

    IL2CPP::ensureAttached();

    std::vector<IL2CPP::Object> rootGOs;

    // ---- 1) через SceneManager.GetActiveScene().GetRootGameObjects() ----
    IL2CPP::Class sceneMgr = IL2CPP::getClass("UnityEngine.CoreModule",
                                              "UnityEngine.SceneManagement",
                                              "SceneManager");
    if (sceneMgr.valid()) {
        auto mGetScene = sceneMgr.getMethod("GetActiveScene", 0);
        if (mGetScene.valid()) {
            IL2CPP::Object scene = mGetScene();
            if (scene.valid()) {
                auto mGetRoots = scene.getMethod("GetRootGameObjects", 0);
                if (mGetRoots.valid()) {
                    IL2CPP::Array arr = mGetRoots();
                    if (arr.valid()) {
                        for (auto& o : arr.toVector()) rootGOs.push_back(o);
                    }
                }
            }
        }
    }
    // ---- 2) fallback: FindObjectsOfType<Transform>() + parent == null ----
    if (rootGOs.empty()) {
        IL2CPP::Array transforms = IL2CPP::findObjectsOfType("UnityEngine.Transform");
        for (auto& tr : transforms.toVector()) {
            auto getParent = tr.getMethod("get_parent", 0);
            if (!getParent.valid()) continue;
            IL2CPP::Object parent = getParent();
            if (parent.valid()) continue;
            auto getGO = tr.getMethod("get_gameObject", 0);
            if (!getGO.valid()) continue;
            IL2CPP::Object go = getGO();
            if (go.valid()) rootGOs.push_back(go);
        }
    }

    LOGI("sceneExplorer: %zu root objects", rootGOs.size());

    nodes.reserve(1024);
    for (auto& go : rootGOs) {
        if ((int)nodes.size() >= 20000) break;
        roots.push_back((int)nodes.size());
        buildNode(go, -1, 0);
    }
}

// =====================================================================
// Рекурсивное построение узла (безопасно от реаллокации nodes)
// =====================================================================
void sceneExplorer::buildNode(IL2CPP::Object go, int parentIdx, int depth) {
    if (!go.valid() || depth > 64) return;
    if ((int)nodes.size() >= 20000) return;

    int selfIdx = (int)nodes.size();
    nodes.push_back({});

    // --- 1. базовая информация ---
    {
        auto& n = nodes[selfIdx];
        n.gameObject = go;
        n.parent     = parentIdx;

        if (auto m = go.getMethod("get_transform", 0); m.valid())
            n.transform = m();

        if (auto m = go.getMethod("get_name", 0); m.valid()) {
            IL2CPP::String s(m().get());
            n.name = s.toUtf8();
        }
        if (n.name.empty()) n.name = "GameObject";

        if (auto m = go.getMethod("get_activeSelf", 0); m.valid()) {
            IL2CPP::Object b = m();
            n.activeSelf = unboxOr<bool>(b.get(), true);
        }
    }

    // --- 2. дети ---
    IL2CPP::Object transform = nodes[selfIdx].transform;
    if (!transform.valid()) return;

    int childCount = 0;
    if (auto m = transform.getMethod("get_childCount", 0); m.valid()) {
        IL2CPP::Object b = m();
        childCount = unboxOr<int32_t>(b.get(), 0);
    }
    if (childCount <= 0) return;
    if (childCount > 5000) childCount = 5000;

    auto getChild = transform.getMethod("GetChild", 1);
    if (!getChild.valid()) return;

    for (int i = 0; i < childCount; ++i) {
        if ((int)nodes.size() >= 20000) break;

        IL2CPP::Object childTr = getChild(i);
        if (!childTr.valid()) continue;

        auto cgoM = childTr.getMethod("get_gameObject", 0);
        if (!cgoM.valid()) continue;

        IL2CPP::Object childGO = cgoM();
        if (!childGO.valid()) continue;

        int childIdx = (int)nodes.size();
        nodes[selfIdx].children.push_back(childIdx);   // nodes[selfIdx] пере-индексируется
        buildNode(childGO, selfIdx, depth + 1);
    }
}

// =====================================================================
// SELECT — читаем компоненты и позу
// =====================================================================
void sceneExplorer::selectNode(int idx) {
    selectedIdx = idx;
    selectedComponents.clear();
    selectedComponentNames.clear();
    selectedTransform = {};

    if (idx < 0 || idx >= (int)nodes.size()) return;
    auto& n = nodes[idx];
    if (!n.gameObject.valid()) return;

    selectedTransform = n.transform;

    if (n.transform.valid()) {
        editPos = n.transform.getPosition();
        editRot = n.transform.getRotation();
    }

    // GetComponents(typeof(Component))
    auto getComp = n.gameObject.getMethod("GetComponents", 1);
    if (!getComp.valid()) return;

    IL2CPP::Object compType = IL2CPP::getTypeObject("UnityEngine.Component");
    if (!compType.valid()) return;

    IL2CPP::Array comps = getComp(compType);
    for (auto& c : comps.toVector()) {
        if (!c.valid()) continue;
        selectedComponents.push_back(c);
        selectedComponentNames.push_back(typeNameOf(c.klass()));
    }
}

// =====================================================================
// TREE — рендер
// =====================================================================
void sceneExplorer::drawTree() {
    if (nodes.empty()) {
        ImGui::TextDisabled("(scene is empty — press Refresh)");
        return;
    }

    // вычисляем "видим" для каждого узла с учётом search
    std::vector<bool> visible(nodes.size(), false);
    std::function<bool(int)> markVis = [&](int idx) -> bool {
        if (idx < 0 || idx >= (int)nodes.size()) return false;
        bool v = nameMatches(nodes[idx].name, search);
        for (int ci : nodes[idx].children) {
            if (markVis(ci)) v = true;
        }
        visible[idx] = v;
        return v;
    };
    for (int ri : roots) markVis(ri);

    for (int ri : roots) {
        if (visible[ri]) drawNode(ri, visible);
    }
}

void sceneExplorer::drawNode(int idx, const std::vector<bool>& visible) {
    if (idx < 0 || idx >= (int)nodes.size()) return;
    if (!visible[idx]) return;

    auto& n = nodes[idx];

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth
                             | ImGuiTreeNodeFlags_OpenOnArrow;
    if (n.children.empty())          flags |= ImGuiTreeNodeFlags_Leaf;
    if (selectedIdx == idx)          flags |= ImGuiTreeNodeFlags_Selected;
    if (!search.empty())             flags |= ImGuiTreeNodeFlags_DefaultOpen;

    // цвет: серый если неактивен
    ImVec4 col = n.activeSelf ? ImVec4(1,1,1,1) : ImVec4(0.55f, 0.55f, 0.55f, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, col);
    bool opened = ImGui::TreeNodeEx((void*)(intptr_t)(idx + 1), flags,
                                    "%s", n.name.c_str());
    ImGui::PopStyleColor();

    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
        selectNode(idx);
    }

    if (opened) {
        for (int ci : n.children) drawNode(ci, visible);
        ImGui::TreePop();
    }
}

// =====================================================================
// DETAILS
// =====================================================================
void sceneExplorer::drawDetails() {
    if (selectedIdx < 0 || selectedIdx >= (int)nodes.size()) {
        ImGui::TextDisabled("Select an object in the tree");
        return;
    }

    auto& n = nodes[selectedIdx];
    if (!n.gameObject.valid()) {
        ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "Object destroyed (refresh)");
        return;
    }

    // --- header ---
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.6f, 0.9f, 1.0f, 1.0f));
    ImGui::Text("%s", n.name.c_str());
    ImGui::PopStyleColor();

    // --- active toggle ---
    bool active = n.activeSelf;
    // Используем activeInHierarchy, чтобы чекбокс отражал реальное состояние
    if (auto m = n.gameObject.getMethod("get_activeInHierarchy", 0); m.valid()) {
        IL2CPP::Object b = m();
        active = unboxOr<bool>(b.get(), active);
    }
    if (ImGui::Checkbox("Active", &active)) {
        if (auto m = n.gameObject.getMethod("SetActive", 1); m.valid()) {
            m(active);
            n.activeSelf = active;
        }
    }
    // --- parent / children info ---
    if (n.parent >= 0 && n.parent < (int)nodes.size()) {
        ImGui::TextDisabled("Parent: %s", nodes[n.parent].name.c_str());
    }
    ImGui::TextDisabled("Children: %zu", n.children.size());

    ImGui::Separator();

    // --- transform ---
    if (n.transform.valid()) {
        if (ImGui::CollapsingHeader("Transform", ImGuiTreeNodeFlags_DefaultOpen)) {
            Vector3 pos = n.transform.getPosition();
            if (ImGui::DragFloat3("Position", &pos.x, 0.05f))
                n.transform.setPosition(pos);

            Quaternion rot = n.transform.getRotation();
            if (ImGui::DragFloat4("Rotation (q)", &rot.x, 0.005f, -1.0f, 1.0f))
                n.transform.setRotation(rot);
        }
    } else {
        ImGui::TextDisabled("(no transform)");
    }

    ImGui::Separator();

    // --- components ---
    if (showComponents) {
        if (ImGui::CollapsingHeader("Components", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (selectedComponents.empty()) {
                ImGui::TextDisabled("(no components)");
            } else {
                for (size_t i = 0; i < selectedComponents.size(); ++i) {
                    if (!selectedComponents[i].valid()) continue;
                    ImGui::PushID((int)i);
                    bool opened = ImGui::TreeNode(
                        selectedComponentNames[i].c_str());
                    if (opened) {
                        ImGui::TextDisabled("ptr: %p",
                            selectedComponents[i].get());
                        ImGui::TreePop();
                    }
                    ImGui::PopID();
                }
            }
        }
    }
}

REGISTER_MODULE(sceneExplorer);
