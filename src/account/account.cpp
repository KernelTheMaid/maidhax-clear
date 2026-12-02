#include "account/account.hpp"
#include "hwid/hwid.hpp"
#include "net/firebase_client.hpp"
#include "ui/texture_loader.hpp"
#include "net/http_client.hpp"
#include "ui/notifications/notification_manager.hpp"
#include "Includes/log.h"
#include <GLES3/gl3.h>

namespace account {

namespace {
    bool g_auth = false;
    std::string g_err;
    std::string g_name = "player";
    std::string g_hwid;

    tex::LoadedTexture g_avatar;
    bool g_avatarLoaded = false;
    
    tex::DecodedImage g_pendingDecoded;
    std::atomic<bool> g_pendingReady{false};
    
    void loadAvatarFromUrl(const std::string& url) {
        if (url.empty()) return;
        std::vector<unsigned char> data;
        if (!net::httpGet(url, data)) {
            LOGE("Avatar: download failed");
            return;
        }
        tex::DecodedImage decoded;
        if (!tex::decodeFromMemory(data.data(), data.size(), decoded)) {
            LOGE("Avatar: decode failed");
            return;
        }
        g_pendingDecoded = std::move(decoded);
        g_pendingReady.store(true, std::memory_order_release);
        LOGI("Avatar: decoded %dx%d, waiting for GL upload",
             g_pendingDecoded.width, g_pendingDecoded.height);
    }
    
}

void updateAvatarTexture() {
    if (!g_pendingReady.exchange(false, std::memory_order_acquire)) return;

    tex::LoadedTexture t;
    if (!tex::upload(g_pendingDecoded, t)) {
        LOGE("Avatar: GL upload failed");
        g_pendingDecoded = {};
        return;
    }
    tex::release(g_avatar);
    g_avatar = t;
    g_avatarLoaded = true;
    g_pendingDecoded = {};
    LOGI("Avatar: uploaded %dx%d (id=%u)", t.width, t.height, t.id);
}

void init() {
    g_auth = false;
    g_err.clear();
    g_name = "player";
    g_hwid = hwid::get();
}

void shutdown() {
    tex::release(g_avatar);
    g_avatarLoaded = false;
}

bool authenticate() {
    if (g_hwid.empty()) g_hwid = hwid::get();
    LOGI("Auth: hwid=%s", g_hwid.c_str());

    auto u = net::firebase::fetchUser(g_hwid);
    if (!u) {
        g_err = "Network error";
        g_auth = false;
        return false;
    }
    if (!u->active) {
        g_err = "HWID not activated";
        g_auth = false;
        return false;
    }

    g_auth = true;
    g_err.clear();
    if (!u->name.empty()) g_name = u->name;
    loadAvatarFromUrl(u->avatar);
    return true;
}

bool isAuthenticated() { return g_auth; }
std::string authError() { return g_err; }
std::string name() { return g_name; }
std::string hwid() { return g_hwid; }
bool hasAvatar() { return g_avatarLoaded && g_avatar.id != 0; }
GLuint avatarTexture() { return g_avatar.id; }

}  // namespace account
