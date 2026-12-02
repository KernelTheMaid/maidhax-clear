#include "core/hooks/hook.hpp"
#include "Includes/log.h"

bool Hook::install() {
    if (installed_) return true;
    if (!doInstall()) return false;
    
    LOGI("Hook been installed");
    
    installed_ = true;
    return true;
}

void Hook::uninstall() {
    if (!installed_) return;
    doUninstall();
    installed_ = false;
}
