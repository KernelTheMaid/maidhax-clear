#include "net/http_client.hpp"
#include "Includes/log.h"
#include <curl/curl.h>

namespace {
    constexpr size_t kMaxResponseSize = 4 * 1024 * 1024;  // 4 MB — хватит и на JSON, и на аватарку

    size_t writeCb(void* contents, size_t size, size_t nmemb, std::vector<unsigned char>* out) {
        size_t total = size * nmemb;
        if (out->size() + total > kMaxResponseSize) return 0;  // abort
        out->insert(out->end(), (unsigned char*)contents, (unsigned char*)contents + total);
        return total;
    }
}

namespace net {

bool httpGet(const std::string& url, std::vector<unsigned char>& data) {
    data.clear();
    CURL* curl = curl_easy_init();
    if (!curl) {
        LOGE("HttpClient: curl_easy_init failed");
        return false;
    }

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &data);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);   // ← ВОТ СЮДА, временно
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(curl, CURLOPT_IPRESOLVE, CURL_IPRESOLVE_V4);
    curl_easy_setopt(curl, CURLOPT_NOPROXY, "*");
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "MaidHax/1.0");
LOGI("HTTP GET: [%s] (len=%zu)", url.c_str(), url.size());
    CURLcode res = curl_easy_perform(curl);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK) {
        LOGE("HttpClient: perform failed: %s", curl_easy_strerror(res));
        return false;
    }
    if (code != 200) {
        LOGE("HttpClient: HTTP %ld", code);
        return false;
    }
    return true;
}

bool httpGetString(const std::string& url, std::string& out) {
    std::vector<unsigned char> buf;
    if (!httpGet(url, buf)) return false;
    out.assign(buf.begin(), buf.end());
    return true;
}

}  // namespace net
