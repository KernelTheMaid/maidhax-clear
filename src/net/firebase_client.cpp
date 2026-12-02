#include "net/firebase_client.hpp"
#include "net/http_client.hpp"
#include "Includes/log.h"
#include <nlohmann/json.hpp>

namespace {
    // Пока плейнтекст. Потом обернёшь в xorstr.
    constexpr const char* kBaseUrl =
        "https://maidhax-default-rtdb.europe-west1.firebasedatabase.app/";
    constexpr const char* kApiKey = "AIzaSyBH0OMM1nND-I2OZoQuBc63_A7vSikweTQ";
}

namespace net::firebase {

std::optional<User> fetchUser(const std::string& hwid) {
    std::string url = std::string(kBaseUrl) + "users/" + hwid + ".json?auth=" + kApiKey;

    std::string body;
    if (!net::httpGetString(url, body)) {
        LOGE("Firebase: fetch failed");
        return std::nullopt;
    }

    // Firebase возвращает "null" если записи нет
    if (body == "null" || body.empty()) {
        LOGI("Firebase: user not found (hwid=%s)", hwid.c_str());
        return User{};   // пустой user, active=false
    }

    auto j = nlohmann::json::parse(body, nullptr, false);
    if (j.is_discarded()) {
        LOGE("Firebase: invalid JSON: %s", body.substr(0, 128).c_str());
        return std::nullopt;
    }

    User u;
    u.active = j.value("active", false);
    u.name   = j.value("name",   std::string{});
    u.avatar = j.value("avatar", std::string{});
    return u;
}

}  // namespace net::firebase
