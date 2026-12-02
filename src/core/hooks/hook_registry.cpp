#include "core/hooks/hook_registry.hpp"
#include "Includes/log.h"
#include <algorithm>

HookRegistry& HookRegistry::get() {
    static HookRegistry instance;
    return instance;
}

void HookRegistry::add(std::unique_ptr<Hook> h) {
    for (auto& e : hooks_) {
        if (e->name() == h->name()) {
            LOGE("HookRegistry: duplicate '%s'", std::string(h->name()).c_str());
            abort();
        }
    }
    hooks_.push_back(std::move(h));
}

int HookRegistry::tryInstallReady() {
    if (!sorted_) {
        std::sort(hooks_.begin(), hooks_.end(),
                  [](auto& a, auto& b) { return a->priority() < b->priority(); });
        sorted_ = true;
    }
    int n = 0;
    for (auto& h : hooks_) {
        if (h->isInstalled() || !h->isReady()) continue;
        if (h->install()) {
            LOGI("hook installed: %.*s", (int)h->name().size(), h->name().data());
            ++n;
        } else {
            LOGW("hook failed: %.*s", (int)h->name().size(), h->name().data());
        }
    }
    return n;
}

void HookRegistry::uninstallAll() {
    for (auto it = hooks_.rbegin(); it != hooks_.rend(); ++it)
        if ((*it)->isInstalled()) (*it)->uninstall();
}
