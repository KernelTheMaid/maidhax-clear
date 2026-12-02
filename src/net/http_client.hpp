#pragma once
#include <string>
#include <vector>

namespace net {
    // true = успех, data заполнена. false = ошибка (сеть/код/лимит).
    bool httpGet(const std::string& url, std::vector<unsigned char>& data);
    bool httpGetString(const std::string& url, std::string& out);
}
