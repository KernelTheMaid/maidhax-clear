#pragma once
#include "core/module.hpp"
#include <string>
#include <vector>

class nameHook : public Module {
public:
    std::string_view name() const noexcept override;
    std::string_view category() const noexcept override;

    std::string nameP;

    // ---- оформление ника (rich text) ----
    struct Seg { float c[3]; std::string text; bool plain = false; };

    int   style    = 0;                       // 0 = как есть, 1 = цвет, 2 = градиент
    float nickCol[3] = {1.0f, 0.30f, 0.30f};
    float gradA[3]   = {1.0f, 0.30f, 0.30f};
    float gradB[3]   = {0.30f, 0.55f, 1.0f};
    int   gradStep = 2;                       // символов на градиентный сегмент
    std::string clanTag;                      // клантег, рисуется темнее ника

    void onRender() override;

private:
    std::vector<Seg> buildSegs() const;
    std::string      toRichText(const std::vector<Seg>& segs) const;
    void             drawPreview(const std::vector<Seg>& segs) const;
};
