#include "core/module_registry.hpp"
#include "Includes/log.h"
#include <imgui.h>
#include <algorithm>

ModuleRegistry& ModuleRegistry::get() {
    static ModuleRegistry instance;
    return instance;
}

void ModuleRegistry::add(std::unique_ptr<Module> m) {
    for (auto& e : modules_) {
        if (e->name() == m->name()) {
            LOGE("ModuleRegistry: duplicate '%s'", std::string(m->name()).c_str());
            abort();
        }
    }
    modules_.push_back(std::move(m));
}

void ModuleRegistry::tickAll() {
    if (!sorted_) {
        std::sort(modules_.begin(), modules_.end(),
                  [](auto& a, auto& b) { return a->priority() < b->priority(); });
        sorted_ = true;
    }
    for (auto& m : modules_)
        if (m->isEnabled()) m->onTick();
}

void ModuleRegistry::renderAll() {
    for (auto& m : modules_)
        if (m->isEnabled()) m->onRender();
}

void ModuleRegistry::windowAll() {
    for (auto& m : modules_)
        if (m->isEnabled()) m->onWindow();
}

void ModuleRegistry::drawAll(ImDrawList* dl) {
    for (auto& m : modules_)
        if (m->isEnabled()) m->onDrawList(dl);
}

void ModuleRegistry::disableAll() {
    for (auto& m : modules_)
        if (m->isEnabled()) m->setEnabled(false);
}
