// account.hpp
#pragma once
#include <string>
#include <GLES3/gl3.h>

namespace account {
    void init();
    void shutdown();

    // синхронно ходит в Firebase, возвращает true если active
    bool authenticate();
    bool isAuthenticated();
    void updateAvatarTexture();
    std::string authError();

    std::string name();
    std::string hwid();

    // avatar
    bool hasAvatar();
    GLuint avatarTexture();
}
