#include "hwid/hwid.hpp"
#include "Includes/log.h"
#include <openssl/evp.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <algorithm>

namespace {

// --- чтение файла с лимитом (защита от гигантского /proc/cpuinfo на кривых ROM) ---
std::string readFile(const char* path, size_t maxSize = 65536) {
    FILE* f = fopen(path, "r");
    if (!f) return {};
    std::string buf(maxSize, '\0');
    size_t n = fread(buf.data(), 1, maxSize, f);
    fclose(f);
    buf.resize(n);
    return buf;
}

// --- shell-команда, тримим мусор ---
std::string runCmd(const char* cmd) {
    FILE* pipe = popen(cmd, "r");
    if (!pipe) return {};
    char buf[128];
    std::string out;
    while (fgets(buf, sizeof(buf), pipe)) out += buf;
    pclose(pipe);

    // тримим whitespace и мусорные "null"/"unknown"
    out.erase(std::remove_if(out.begin(), out.end(),
        [](char c){ return c == '\n' || c == '\r' || c == ' ' || c == '\t'; }), out.end());
    if (out == "null" || out == "unknown" || out == "0" || out.empty()) return {};
    return out;
}

// --- вытащить поле из /proc/cpuinfo ---
std::string extractCpuField(const std::string& cpuinfo, const char* key) {
    size_t pos = cpuinfo.find(key);
    if (pos == std::string::npos) return {};
    size_t colon = cpuinfo.find(':', pos);
    if (colon == std::string::npos) return {};
    size_t start = cpuinfo.find_first_not_of(" \t", colon + 1);
    if (start == std::string::npos) return {};
    size_t end = cpuinfo.find('\n', start);
    if (end == std::string::npos) end = cpuinfo.size();
    std::string v = cpuinfo.substr(start, end - start);
    if (!v.empty()) v.erase(v.find_last_not_of(" \t\r") + 1);
    return v;
}

// --- собрать все доступные источники в одну строку ---
std::string buildRawId() {
    std::string raw;

    // 1. SSAID (Android ID) — самый сильный источник, стабилен per-user+device+signing key
    std::string aid = runCmd("settings get secure android_id 2>/dev/null");
    if (!aid.empty()) { raw += "a:" + aid + "|"; }

    // 2. Build fingerprint — ROM-специфичный, добавляет уникальность между кастомными ROM
    std::string fp = runCmd("getprop ro.build.fingerprint 2>/dev/null");
    if (fp.empty()) fp = runCmd("getprop ro.build.display.id 2>/dev/null");
    if (!fp.empty()) { raw += "f:" + fp + "|"; }

    // 3. CPU (низкая энтропия, но что-то)
    std::string cpuinfo = readFile("/proc/cpuinfo");
    std::string impl = extractCpuField(cpuinfo, "CPU implementer");
    std::string part = extractCpuField(cpuinfo, "CPU part");
    std::string hw   = extractCpuField(cpuinfo, "Hardware");
    if (!impl.empty() || !part.empty() || !hw.empty()) {
        raw += "c:" + impl + "_" + part + "_" + hw + "|";
    }

    // 4. Serial — на Android 10+ часто недоступен, но если есть — золото
    std::string sn = runCmd("getprop ro.serialno 2>/dev/null");
    if (!sn.empty()) { raw += "s:" + sn + "|"; }

    return raw;
}

// --- SHA-256 → 64-bit hex (16 символов) ---
std::string sha256Short(const std::string& input) {
    unsigned char hash[32];
    unsigned int len = 0;
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr);
    EVP_DigestUpdate(ctx, input.data(), input.size());
    EVP_DigestFinal_ex(ctx, hash, &len);
    EVP_MD_CTX_free(ctx);

    static const char* HEX = "0123456789ABCDEF";
    std::string out;
    out.reserve(20);
    for (int i = 0; i < 8; ++i) {       // берём 8 байт = 64 бита
        if (i && (i % 2) == 0) out += '-';
        out += HEX[hash[i] >> 4];
        out += HEX[hash[i] & 0xF];
    }
    return out;   // формат "AAAA-BBBB-CCCC-DDDD"
}

}  // namespace

namespace hwid {

std::string get() {
    // кеш на всё время жизни процесса — не гоняем popen при каждом вызове
    static std::string cached;
    if (!cached.empty()) return cached;

    std::string raw = buildRawId();
    if (raw.empty()) {
        LOGE("HWID: no identifiers available, using fallback");
        cached = "0000-0000-0000-0000";
        return cached;
    }

    // Соль — временно plaintext. Потом обернёшь в xorstr вместе с остальными строками.
    raw += "|MaidHax|v1";

    cached = sha256Short(raw);
    LOGI("HWID: raw_len=%zu result=%s", raw.size(), cached.c_str());
    return cached;
}

}  // namespace hwid
