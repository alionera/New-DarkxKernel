#pragma once
#include <stdexcept>
#include <curl/curl.h>
#include <openssl/rsa.h>
#include <openssl/pem.h>
#include <openssl/md5.h>
#include <openssl/hmac.h>
#include <openssl/evp.h>
#include <iomanip>
#include <sstream>
#include <sys/system_properties.h>
#include <fstream>
#include "protect/oxorany.h"
#include "protect/oxorany_include.h"
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <algorithm>
#include <ctime>
#include <random>
#include <mutex>
#include "oxorany.h"
#include "StrEnc.h"
#include "external/json.hpp"
#include "../protect/SymbolHider.hpp"
#include "../protect/AdvancedProtect.hpp"
#include "../other/SafeSyscall.h"
#include "../game/offsets.h"

namespace Tools {
    #define JUNK_CODE_SMALL \
        { \
            volatile uint32_t _js = 0xDEADC0DE; \
            _js = (_js ^ 0x55555555) + 1; \
            volatile uint32_t _jk = _js * 3; \
            (void)_jk; \
        }

    inline std::string CalcMD5(const std::string& input) {
        JUNK_CODE_SMALL
        unsigned char hash[MD5_DIGEST_LENGTH];
        MD5(reinterpret_cast<const unsigned char*>(input.c_str()), input.length(), hash);
        std::stringstream ss;
        for(int i = 0; i < MD5_DIGEST_LENGTH; i++) {
            ss << std::hex << std::setw(2) << std::setfill('0') << (int)hash[i];
        }
        return ss.str();
    }

    inline bool IsBeingDebugged() {
        return AdvancedGuard::CheckTracerPid();
    }

    inline uint32_t fnv1a(const std::string& s) {
        uint32_t h = 2166136261u;
        for (char c : s) {
            h ^= (uint8_t)c;
            h *= 16777619u;
        }
        return h;
    }

    inline std::string hmacSha256Hex(const std::string& key, const std::string& data) {
        unsigned char result[EVP_MAX_MD_SIZE];
        unsigned int len = 0;
        HMAC(EVP_sha256(), key.c_str(), (int)key.size(),
             reinterpret_cast<const unsigned char*>(data.c_str()), data.size(),
             result, &len);
        std::stringstream ss;
        for (unsigned int i = 0; i < len; i++)
            ss << std::hex << std::setw(2) << std::setfill('0') << (int)result[i];
        return ss.str();
    }

    inline bool constantTimeEquals(const std::string& a, const std::string& b) {
        if (a.size() != b.size()) return false;
        unsigned char diff = 0;
        for (size_t i = 0; i < a.size(); i++)
            diff |= (unsigned char)(a[i] ^ b[i]);
        return diff == 0;
    }

    inline std::string extractHost(const std::string& url) {
        size_t start = 0;
        if (url.rfind(oxorany("https://"), 0) == 0) start = 8;
        else if (url.rfind(oxorany("http://"), 0) == 0) start = 7;
        size_t end = url.find('/', start);
        return (end == std::string::npos) ? url.substr(start) : url.substr(start, end - start);
    }

    inline bool verifyHost(const std::string& url) {
        static const std::string expected = oxorany("kebluuu.vipsite.in");
        std::string h = extractHost(url);
        const size_t c = h.find(':');
        if (c != std::string::npos) h.erase(c);
        return h == expected;
    }

    inline std::string getGameName() {
        // Obfuscated game tag
        return oxorany("DARK-KEBLU");
    }

    inline std::string buildLoginUrl() {
        // Obfuscated: https://kebluuu.vipsite.in/darkx/connect.php
        static const unsigned char m[] = { 
            0x33, 0x2F, 0x2F, 0x2B, 0x28, 0x61, 0x74, 0x74, 0x30, 0x3E, 0x39, 0x37, 
            0x2E, 0x2E, 0x2E, 0x75, 0x2D, 0x32, 0x2B, 0x28, 0x32, 0x2F, 0x3E, 0x75, 
            0x32, 0x35, 0x74, 0x3F, 0x3A, 0x29, 0x30, 0x23, 0x74, 0x38, 0x34, 0x35, 
            0x35, 0x3E, 0x38, 0x2F, 0x75, 0x2B, 0x33, 0x2B 
        };
        std::string s = "";
        for(size_t i = 0; i < sizeof(m); i++) s += (char)(m[i] ^ 0x5B);
        return s;
    }

    inline std::string getSrvScrt() {
        return oxorany("KEBLU_SRV_SECRET_999_OP");
    }

    inline std::string getClntScrt() {
        return oxorany("KEBLU_CLNT_SECRET_999_OP");
    }

    inline std::string generateServerSign(const std::string& userKey, const std::string& hwid, const std::string& timestamp) {
        std::string secret = getSrvScrt();
        std::string data = userKey + hwid + timestamp + secret;
        uint32_t hash = 2166136261u;
        for (char c : data) {
            hash ^= (uint8_t)c;
            hash *= 16777619u;
        }
        char buf[9];
        snprintf(buf, sizeof(buf), oxorany("%08X"), hash);
        return std::string(buf);
    }

    inline std::string generateClientSign(const std::string& userKey, const std::string& hwid, const std::string& ts) {
        std::string secret = getClntScrt();
        std::string payload = getGameName() + oxorany("|") + userKey + oxorany("|") + hwid + oxorany("|") + ts;
        std::string result = hmacSha256Hex(secret, payload);
        return result;
    }

    inline bool nativeDetectHook() {
        return (AdvancedGuard::DetectFridaThreads() || AdvancedGuard::DetectFridaNamedPipes());
    }
}

extern std::string EXP;
extern std::string g_UserKey;
extern std::string g_Seller;
extern bool bValid;
extern std::string g_encrypted_offsets_json;
extern time_t g_server_timestamp;
extern std::string g_aid;   // --aid=<android_id>, loader se aata hai

using namespace std;
using json = nlohmann::json;

struct MemoryStruct {
    char *memory;
    size_t size;
};

inline size_t WriteMemoryCallback(void *contents, size_t size, size_t nmemb, void *userp) {
    size_t realsize = size * nmemb;
    auto *mem = (struct MemoryStruct *) userp;
    char *ptr = (char *) realloc(mem->memory, mem->size + realsize + 1);
    if (!ptr) return 0;
    mem->memory = ptr;
    memcpy(&(mem->memory[mem->size]), contents, realsize);
    mem->size += realsize;
    mem->memory[mem->size] = 0;
    return realsize;
}

inline int check_vpn() {
    int fd = Safe::openat(-100, oxorany("/proc/net/route"), O_RDONLY, 0);
    if (fd < 0) return -1;
    char buf[2048];
    ssize_t n = Safe::read(fd, buf, sizeof(buf) - 1);
    Safe::close(fd);
    if (n > 0) {
        buf[n] = '\0';
        if (strstr(buf, oxorany("tun0")) || strstr(buf, oxorany("ppp0"))) return 1;
    }
    return 0;
}

inline std::string get_device_hwid() {
    static std::string cached_hwid;
    static std::mutex hwid_mutex;
    std::lock_guard<std::mutex> lk(hwid_mutex);
    if (!cached_hwid.empty()) return cached_hwid;

    // 1. Pehle loader se aaya hua android_id use karo. Koi fork nahi.
    if (!g_aid.empty() && g_aid != oxorany("null")) {
        cached_hwid = g_aid;
        return cached_hwid;
    }

    // 2. Fallback: platform se poochho. Yeh sh + settings fork karta hai.
    FILE *fp = popen(oxorany("settings get secure android_id 2>/dev/null"), "r");
    if (fp) {
        char aid[128] = {0};
        if (fgets(aid, sizeof(aid), fp) != nullptr) {
            std::string s = aid;
            while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ')) s.pop_back();
            while (!s.empty() && (s.front() == ' ')) s.erase(s.begin());
            pclose(fp);
            if (!s.empty() && s != oxorany("null")) {
                cached_hwid = s;
                return cached_hwid;
            }
        } else {
            pclose(fp);
        }
    }

    char build_id[64] = {0};
    Hidden::SystemPropertyGet(oxorany("ro.build.display.id"), build_id);
    char build_hardware[64] = {0};
    Hidden::SystemPropertyGet(oxorany("ro.hardware"), build_hardware);
    char build_serial[64] = {0};
    Hidden::SystemPropertyGet(oxorany("ro.serialno"), build_serial);

    std::string UUID = build_id;
    UUID += build_hardware;
    UUID += build_serial;
    size_t pos = UUID.find(' ');
    while (pos != std::string::npos) {
        UUID.replace(pos, 1, "");
        pos = UUID.find(' ', pos);
    }
    std::string clean_uuid;
    for (char c : UUID) {
        if (isalnum(c) || c == '-') clean_uuid += c;
    }
    cached_hwid = clean_uuid.empty() ? oxorany("unknown_device") : clean_uuid;
    return cached_hwid;
}

static inline std::string Login(const char *user_key) {
    if (Tools::IsBeingDebugged())
        return oxorany("SECURITY ALERT: Debugger detected!");
    if (Tools::nativeDetectHook())
        return oxorany("SECURITY ALERT: Hook detected!");
    if (check_vpn() == 1)
        return oxorany("Please turn off VPN!");

    std::string UUID = get_device_hwid();
    std::string api_url = Tools::buildLoginUrl();

    if (!Tools::verifyHost(api_url))
        return oxorany("SECURITY ALERT: Invalid server!");

    std::string secretKey = oxorany("d4a8f9c1e7025b3e6a91c84f2b0d7e5a19c63b8e4f702a5d9e18b4c7a3f0e2d6");
    std::string signRaw = std::string(user_key ? user_key : "") + UUID + Tools::getGameName() + secretKey;
    unsigned char signHash[SHA256_DIGEST_LENGTH];
    SHA256((const unsigned char*)signRaw.c_str(), signRaw.length(), signHash);
    std::stringstream ssSign;
    for (int i = 0; i < SHA256_DIGEST_LENGTH; i++)
        ssSign << std::hex << std::setw(2) << std::setfill('0') << (int)signHash[i];
    std::string signHex = ssSign.str();

    std::string formData = oxorany("game=") + Tools::getGameName() +
                           oxorany("&user_key=") + std::string(user_key ? user_key : "") +
                           oxorany("&serial=") + UUID +
                           oxorany("&sign=") + signHex +
                           oxorany("&version=2.0");

    struct MemoryStruct chunk;
    chunk.memory = (char *)malloc(1);
    chunk.size = 0;
    std::string responseMsg;

    CURL *curl = curl_easy_init();
    if (curl) {
        struct curl_slist *headers = NULL;
        headers = curl_slist_append(headers, oxorany("Content-Type: application/x-www-form-urlencoded"));
        headers = curl_slist_append(headers, oxorany("User-Agent: Mozilla/5.0 (Linux; Android 12; Pixel 6) AppleWebKit/537.36"));
        headers = curl_slist_append(headers, oxorany("Accept: application/json"));
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

        curl_easy_setopt(curl, CURLOPT_URL, api_url.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, formData.c_str());
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
        curl_easy_setopt(curl, CURLOPT_CAPATH, "/system/etc/security/cacerts/");
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteMemoryCallback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, (void *)&chunk);
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);

        CURLcode res = curl_easy_perform(curl);
        if (res == CURLE_OK) {
            long http_code = 0;
            curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
            if (http_code == 200) {
                try {
                    json response = json::parse(chunk.memory);

                    if (response.contains(oxorany("status")) && response[oxorany("status")] == true) {
                        bValid = true;
                        responseMsg = oxorany("OK");

                        if (response.contains(oxorany("data")) && response[oxorany("data")].is_object()) {
                            auto& data = response[oxorany("data")];

                            if (data.contains(oxorany("offsets")) && data[oxorany("offsets")].is_object()) {
                                bool decOk = Offsets::ApplyDynamicOffsets(data[oxorany("offsets")], user_key ? user_key : "");
                                if (!decOk) {
                                    bValid = false;
                                    responseMsg = oxorany("SECURITY ALERT: Offsets Decryption Failed!");
                                    if (chunk.memory) {
                                        memset(chunk.memory, 0, chunk.size);
                                        free(chunk.memory);
                                        chunk.memory = nullptr;
                                    }
                                    curl_slist_free_all(headers);
                                    curl_easy_cleanup(curl);
                                    return responseMsg;
                                }
                            } else {
                                bValid = false;
                                responseMsg = oxorany("SECURITY ALERT: Server Offsets Missing!");
                                if (chunk.memory) {
                                    memset(chunk.memory, 0, chunk.size);
                                    free(chunk.memory);
                                    chunk.memory = nullptr;
                                }
                                curl_slist_free_all(headers);
                                curl_easy_cleanup(curl);
                                return responseMsg;
                            }

                            auto parseExpVal = [](const json& j) -> std::string {
                                if (j.is_string()) return j.get<std::string>();
                                if (j.is_number()) {
                                    time_t t = j.get<time_t>();
                                    struct tm *tm_info = localtime(&t);
                                    char buf[64] = {0};
                                    if (tm_info) strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", tm_info);
                                    return std::string(buf);
                                }
                                return "N/A";
                            };

                            if (data.contains(oxorany("expiry")))
                                EXP = parseExpVal(data[oxorany("expiry")]);
                            else if (data.contains(oxorany("expiry_date")))
                                EXP = parseExpVal(data[oxorany("expiry_date")]);
                            else if (data.contains(oxorany("expired_date")))
                                EXP = parseExpVal(data[oxorany("expired_date")]);
                            else if (data.contains(oxorany("exdate")))
                                EXP = parseExpVal(data[oxorany("exdate")]);
                            else
                                EXP = oxorany("N/A");

                            if (data.contains(oxorany("reseller")))
                                g_Seller = data[oxorany("reseller")].get<std::string>();
                            else if (data.contains(oxorany("seller")))
                                g_Seller = data[oxorany("seller")].get<std::string>();
                            else if (data.contains(oxorany("credit")))
                                g_Seller = data[oxorany("credit")].get<std::string>();
                            else
                                g_Seller = oxorany("Official");

                            g_UserKey = (user_key ? user_key : "");
                        } else {
                            EXP = response.value(oxorany("expiry"), oxorany("N/A"));
                            g_Seller = response.value(oxorany("seller"), oxorany("Official"));
                            g_UserKey = (user_key ? user_key : "");
                        }
                    } else {
                        bValid = false;
                        if (response.contains(oxorany("message")))
                            responseMsg = response[oxorany("message")].get<std::string>();
                        else if (response.contains(oxorany("reason")))
                            responseMsg = response[oxorany("reason")].get<std::string>();
                        else if (response.contains(oxorany("error")))
                            responseMsg = response[oxorany("error")].get<std::string>();
                        else
                            responseMsg = oxorany("Invalid Key");
                    }
                } catch (json::exception &e) {
                    bValid = false;
                    responseMsg = oxorany("Server Response Error");
                }
            } else {
                bValid = false;
                responseMsg = oxorany("Connection Error");
            }
        } else {
            bValid = false;
            responseMsg = oxorany("Network Error");
        }

        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
    } else {
        bValid = false;
        responseMsg = oxorany("CURL Error");
    }

    if (chunk.memory) {
        memset(chunk.memory, 0, chunk.size);
        free(chunk.memory);
        chunk.memory = nullptr;
    }
    return responseMsg;
}

inline bool SendHeartbeat(const char* user_key) {
    if (!user_key || strlen(user_key) == 0) return false;
    std::string UUID = get_device_hwid();
    std::string api_url = Tools::buildLoginUrl();
    std::string secretKey = oxorany("d4a8f9c1e7025b3e6a91c84f2b0d7e5a19c63b8e4f702a5d9e18b4c7a3f0e2d6");

    std::string signRaw = std::string(user_key) + UUID + Tools::getGameName() + secretKey;
    unsigned char signHash[SHA256_DIGEST_LENGTH];
    SHA256((const unsigned char*)signRaw.c_str(), signRaw.length(), signHash);
    std::stringstream ssSign;
    for (int i = 0; i < SHA256_DIGEST_LENGTH; i++)
        ssSign << std::hex << std::setw(2) << std::setfill('0') << (int)signHash[i];
    std::string signHex = ssSign.str();

    std::string formData = oxorany("action=heartbeat&game=") + Tools::getGameName() +
                           oxorany("&user_key=") + std::string(user_key) +
                           oxorany("&serial=") + UUID +
                           oxorany("&sign=") + signHex;

    struct MemoryStruct chunk;
    chunk.memory = (char *)malloc(1);
    chunk.size = 0;
    bool validAck = false;

    CURL *curl = curl_easy_init();
    if (curl) {
        struct curl_slist *headers = NULL;
        headers = curl_slist_append(headers, oxorany("Content-Type: application/x-www-form-urlencoded"));
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_URL, api_url.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, formData.c_str());
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
        curl_easy_setopt(curl, CURLOPT_CAPATH, "/system/etc/security/cacerts/");
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteMemoryCallback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, (void *)&chunk);

        CURLcode res = curl_easy_perform(curl);
        if (res == CURLE_OK) {
            long http_code = 0;
            curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
            if (http_code == 200 && chunk.memory) {
                try {
                    json response = json::parse(chunk.memory);
                    if (response.contains(oxorany("status")) && response[oxorany("status")] == true) {
                        validAck = true;
                    }
                } catch (...) {}
            }
        }
        if (chunk.memory) {
            memset(chunk.memory, 0, chunk.size);
            free(chunk.memory);
            chunk.memory = nullptr;
        }
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
    }
    return validAck;
}
