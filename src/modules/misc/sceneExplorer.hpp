#pragma once
#include "core/module.hpp"
#include "game/il2cpp_oop.hpp"
#include <string>
#include <vector>
#include <cstdint>

class sceneExplorer : public Module {
public:
    std::string_view name()     const noexcept override { return "Scene Explorer"; }
    std::string_view category() const noexcept override { return "Misc"; }
    int              page()     const noexcept override { return 4; }

    void onRender() override;
    void onWindow() override;

private:
    struct Node {
        IL2CPP::Object   gameObject;
        IL2CPP::Object   transform;
        std::string      name;
        bool             activeSelf = true;
        std::vector<int> children;
        int              parent = -1;
    };

    std::vector<Node> nodes;
    std::vector<int>  roots;

    int                          selectedIdx = -1;
    std::vector<IL2CPP::Object>  selectedComponents;
    std::vector<std::string>     selectedComponentNames;

    IL2CPP::Object selectedTransform;
    Vector3        editPos{};
    Quaternion     editRot{};

    char searchBuffer[128] = {0};
    std::string search;

    bool     showWindow    = false;
    bool     needsRefresh  = true;
    bool     showComponents = true;
    int      autoRefreshMs = 0;
    uint64_t lastRefreshMs = 0;

    void refresh();
    void buildNode(IL2CPP::Object go, int parentIdx, int depth);
    void selectNode(int idx);
    void drawTree();
    void drawNode(int idx, const std::vector<bool>& visible);
    void drawDetails();

    static uint64_t nowMs();
};
