#include "ui/menu_registry.hpp"
#include "Includes/log.h"

MenuRegistry& MenuRegistry::get() {
    static MenuRegistry instance;
    return instance;
}

void MenuRegistry::add(std::unique_ptr<Menu> m) {
    for (auto& e : menus_) {
        if (e->name() == m->name()) {
            LOGE("MenuRegistry: duplicate '%s'", std::string(m->name()).c_str());
            abort();
        }
    }
    menus_.push_back(std::move(m));
}

Menu* MenuRegistry::active() {
    if (menus_.empty()) return nullptr;
    if (active_ < 0) active_ = 0;
    return menus_[active_].get();
}

void MenuRegistry::setActive(std::string_view name) {
    for (size_t i = 0; i < menus_.size(); ++i) {
        if (menus_[i]->name() == name) {
            active_ = (int)i;
            return;
        }
    }
}

void MenuRegistry::render() {
    auto* m = active();
    if (m) m->render();
}
