#pragma once
#include <string>
#include <optional>

namespace net::firebase {
    struct User {
        bool active = false;
        std::string name;
        std::string avatar;
    };

    // GET /users/{hwid}.json?auth=API_KEY
    // nullopt = сетевая/HTTP ошибка.
    // nullopt с пустым полем user.active=false = HWID не найден (null от Firebase).
    std::optional<User> fetchUser(const std::string& hwid);
}
