#include "net.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif

namespace fs = std::filesystem;

namespace sl {
namespace {

const char* kBrowserUA =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/125.0.0.0 Safari/537.36";

std::atomic<bool> g_stop{false};
thread_local bool t_fast = false;

std::string fnv_hex(const std::string& text) {
    unsigned long long h = 1469598103934665603ULL;
    for (unsigned char c : text) {
        h ^= (unsigned long long)c;
        h *= 1099511628211ULL;
    }
    char buf[24];
    std::snprintf(buf, sizeof buf, "%016llx", h);
    return std::string(buf);
}

std::wstring widen(const std::string& text) {
    if (text.empty()) return std::wstring();
    int need = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
    if (need <= 0) return std::wstring();
    std::wstring out((size_t)need, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), &out[0], need);
    return out;
}

fs::path cache_dir() {
    const char* base = std::getenv("LOCALAPPDATA");
    if (!base || !*base) base = std::getenv("XDG_CACHE_HOME");
    if (!base || !*base) base = std::getenv("TEMP");
    fs::path dir;
    if (base && *base) {
        dir = fs::u8path(base);
    } else {
        std::error_code ec;
        dir = fs::current_path(ec);
    }
    dir /= "StockLens";
    dir /= "cache";
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir;
}

fs::path cache_path(const std::string& key) {
    return cache_dir() / (fnv_hex(key) + ".json");
}

// Sleep in small steps so a stop request is honoured quickly.
bool nap(double seconds) {
    if (seconds <= 0.0) return !g_stop.load();
    auto end = std::chrono::steady_clock::now() +
               std::chrono::milliseconds((long long)(seconds * 1000.0));
    while (std::chrono::steady_clock::now() < end) {
        if (g_stop.load()) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return !g_stop.load();
}

std::string build_url(const std::string& url,
                      const std::vector<std::pair<std::string, std::string>>& params) {
    if (params.empty()) return url;
    std::string out = url;
    out += (url.find('?') == std::string::npos) ? '?' : '&';
    bool first = true;
    for (const auto& kv : params) {
        if (!first) out += '&';
        first = false;
        out += url_encode(kv.first);
        out += '=';
        out += url_encode(kv.second);
    }
    return out;
}

bool http_once(const std::string& url, const HttpOptions& opt, std::string& body,
               int& status, std::string& err) {
    status = 0;
    body.clear();
    std::wstring wurl = widen(url);
    if (wurl.empty()) {
        err = "bad URL";
        return false;
    }

    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    uc.dwSchemeLength = (DWORD)-1;
    uc.dwHostNameLength = (DWORD)-1;
    uc.dwUrlPathLength = (DWORD)-1;
    uc.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(wurl.c_str(), (DWORD)wurl.size(), 0, &uc)) {
        err = "bad URL";
        return false;
    }
    std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
    std::wstring path(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (uc.dwExtraInfoLength > 0 && uc.lpszExtraInfo)
        path.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    const bool secure = uc.nScheme == INTERNET_SCHEME_HTTPS;
    const INTERNET_PORT port = uc.nPort;

    HINTERNET session = WinHttpOpen(L"StockLens/1.0",
                                    WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        session = WinHttpOpen(L"StockLens/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                              WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!session) {
        err = "could not start WinHTTP";
        return false;
    }
    int timeout = opt.timeout_seconds;
    if (t_fast && timeout > 8) timeout = 8;
    WinHttpSetTimeouts(session, timeout * 1000, timeout * 1000, timeout * 1000,
                       timeout * 1000);

    HINTERNET connect = WinHttpConnect(session, host.c_str(), port, 0);
    if (!connect) {
        err = "could not connect";
        WinHttpCloseHandle(session);
        return false;
    }
    HINTERNET request = WinHttpOpenRequest(connect, L"GET", path.c_str(), nullptr,
                                           WINHTTP_NO_REFERER,
                                           WINHTTP_DEFAULT_ACCEPT_TYPES,
                                           secure ? WINHTTP_FLAG_SECURE : 0);
    if (!request) {
        err = "could not open request";
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return false;
    }
    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirects,
                     sizeof(redirects));

    const std::string ua = opt.user_agent.empty() ? std::string(kBrowserUA) : opt.user_agent;
    std::wstring headers = L"User-Agent: " + widen(ua) + L"\r\n";
    headers += L"Accept: " + widen(opt.accept) + L"\r\n";
    headers += L"Accept-Language: en-US,en;q=0.9\r\n";

    bool ok = false;
    if (!WinHttpSendRequest(request, headers.c_str(), (DWORD)-1, WINHTTP_NO_REQUEST_DATA, 0,
                            0, 0)) {
        err = "network error " + std::to_string((long long)GetLastError());
    } else if (!WinHttpReceiveResponse(request, nullptr)) {
        err = "network error " + std::to_string((long long)GetLastError());
    } else {
        DWORD code = 0;
        DWORD size = sizeof(code);
        if (!WinHttpQueryHeaders(request,
                                 WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &code, &size,
                                 WINHTTP_NO_HEADER_INDEX)) {
            err = "could not read HTTP status";
        } else {
            status = (int)code;
            if (status == 200) {
                const size_t limit = 16u * 1024u * 1024u;
                DWORD avail = 0;
                bool read_ok = true;
                while (body.size() < limit) {
                    if (!WinHttpQueryDataAvailable(request, &avail)) {
                        err = "network read error " + std::to_string((long long)GetLastError());
                        read_ok = false;
                        break;
                    }
                    if (avail == 0) break;
                    std::string chunk;
                    chunk.resize((size_t)avail);
                    DWORD got = 0;
                    if (!WinHttpReadData(request, &chunk[0], avail, &got)) {
                        err = "network read error " + std::to_string((long long)GetLastError());
                        read_ok = false;
                        break;
                    }
                    chunk.resize((size_t)got);
                    body += chunk;
                    if (got == 0) break;
                }
                if (body.size() >= limit) {
                    err = "response too large";
                    read_ok = false;
                }
                ok = read_ok;
            } else {
                err = "HTTP " + std::to_string(status);
            }
        }
    }

    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return ok;
}

// --------------------------------------------------------------------------
// JSON parser
// --------------------------------------------------------------------------
struct JsonParser {
    const std::string& s;
    size_t i = 0;
    int depth = 0;
    bool ok = true;
    std::string err;

    explicit JsonParser(const std::string& text) : s(text) {}

    bool fail(const char* message) {
        if (ok) {
            ok = false;
            err = message;
        }
        return false;
    }

    void ws() {
        while (i < s.size()) {
            char c = s[i];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
                ++i;
            else
                break;
        }
    }

    static void put_utf8(unsigned cp, std::string& out) {
        if (cp <= 0x7F) {
            out.push_back((char)cp);
        } else if (cp <= 0x7FF) {
            out.push_back((char)(0xC0 | (cp >> 6)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back((char)(0xE0 | (cp >> 12)));
            out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        } else {
            out.push_back((char)(0xF0 | (cp >> 18)));
            out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        }
    }

    bool hex4(unsigned& value) {
        if (i + 4 > s.size()) return fail("bad unicode escape");
        value = 0;
        for (int k = 0; k < 4; ++k) {
            char c = s[i++];
            value <<= 4;
            if (c >= '0' && c <= '9')
                value |= (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f')
                value |= (unsigned)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                value |= (unsigned)(c - 'A' + 10);
            else
                return fail("bad unicode escape");
        }
        return true;
    }

    bool parse_string(std::string& out) {
        if (i >= s.size() || s[i] != '"') return fail("expected string");
        ++i;
        while (i < s.size()) {
            unsigned char c = (unsigned char)s[i++];
            if (c == '"') return true;
            if (c == '\\') {
                if (i >= s.size()) return fail("bad escape");
                char e = s[i++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        unsigned cp = 0;
                        if (!hex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < s.size() &&
                            s[i] == '\\' && s[i + 1] == 'u') {
                            i += 2;
                            unsigned low = 0;
                            if (!hex4(low)) return false;
                            if (low >= 0xDC00 && low <= 0xDFFF)
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                        }
                        put_utf8(cp, out);
                        break;
                    }
                    default:
                        return fail("bad escape");
                }
            } else if (c < 0x20) {
                return fail("control character in string");
            } else {
                out.push_back((char)c);
            }
        }
        return fail("unterminated string");
    }

    bool parse_number(JVal& v) {
        if (i >= s.size()) return fail("expected number");
        const char* start = s.c_str() + i;
        char* end = nullptr;
        double value = std::strtod(start, &end);
        if (end == start) return fail("bad number");
        i += (size_t)(end - start);
        v.type = JVal::Num;
        v.num = value;
        return true;
    }

    bool parse_array(JVal& v) {
        if (++depth > 200) return fail("JSON too deep");
        v.type = JVal::Arr;
        ++i;  // '['
        ws();
        if (i < s.size() && s[i] == ']') {
            ++i;
            --depth;
            return true;
        }
        while (i < s.size()) {
            JVal item;
            if (!parse_value(item)) return false;
            v.arr.push_back(std::move(item));
            ws();
            if (i < s.size() && s[i] == ',') {
                ++i;
                ws();
                continue;
            }
            if (i < s.size() && s[i] == ']') {
                ++i;
                --depth;
                return true;
            }
            return fail("expected , or ]");
        }
        return fail("unterminated array");
    }

    bool parse_object(JVal& v, int /*unused*/ = 0) {
        if (++depth > 200) return fail("JSON too deep");
        v.type = JVal::Obj;
        ++i;  // '{'
        ws();
        if (i < s.size() && s[i] == '}') {
            ++i;
            --depth;
            return true;
        }
        while (i < s.size()) {
            ws();
            std::string key;
            if (!parse_string(key)) return false;
            ws();
            if (i >= s.size() || s[i] != ':') return fail("expected :");
            ++i;
            JVal item;
            if (!parse_value(item)) return false;
            v.obj[key] = std::move(item);
            ws();
            if (i < s.size() && s[i] == ',') {
                ++i;
                continue;
            }
            if (i < s.size() && s[i] == '}') {
                ++i;
                --depth;
                return true;
            }
            return fail("expected , or }");
        }
        return fail("unterminated object");
    }

    bool parse_value(JVal& v) {
        ws();
        if (i >= s.size()) return fail("unexpected end of JSON");
        char c = s[i];
        if (c == '{') return parse_object(v);
        if (c == '[') return parse_array(v);
        if (c == '"') {
            v.type = JVal::Str;
            return parse_string(v.str);
        }
        if (c == 't') {
            if (s.compare(i, 4, "true") == 0) {
                i += 4;
                v.type = JVal::Bool;
                v.b = true;
                return true;
            }
            return fail("bad token");
        }
        if (c == 'f') {
            if (s.compare(i, 5, "false") == 0) {
                i += 5;
                v.type = JVal::Bool;
                v.b = false;
                return true;
            }
            return fail("bad token");
        }
        if (c == 'n') {
            if (s.compare(i, 4, "null") == 0) {
                i += 4;
                v.type = JVal::Null;
                return true;
            }
            return fail("bad token");
        }
        return parse_number(v);
    }
};

}  // namespace

// --------------------------------------------------------------------------
// Public helpers
// --------------------------------------------------------------------------

void request_stop() { g_stop.store(true); }
bool stop_requested() { return g_stop.load(); }
void reset_stop() { g_stop.store(false); }

void set_fast_mode(bool on) { t_fast = on; }
bool fast_mode() { return t_fast; }

std::string cache_path_for_key(const std::string& key) {
    return cache_path(key).u8string();
}

size_t JVal::size() const {
    if (type == Arr) return arr.size();
    if (type == Obj) return obj.size();
    return 0;
}

const JVal* JVal::get(const std::string& key) const {
    if (type != Obj) return nullptr;
    auto it = obj.find(key);
    return it == obj.end() ? nullptr : &it->second;
}

const JVal* JVal::at(size_t index) const {
    if (type != Arr || index >= arr.size()) return nullptr;
    return &arr[index];
}

std::string JVal::as_str(const std::string& def) const {
    if (type == Str) return str;
    if (type == Num) return fmt_fixed(num, 2);
    if (type == Bool) return b ? "true" : "false";
    return def;
}

double JVal::as_num(double def) const {
    if (type == Num) return num;
    if (type == Str) {
        try {
            return std::stod(str);
        } catch (...) {
            return def;
        }
    }
    if (type == Bool) return b ? 1.0 : 0.0;
    return def;
}

std::string url_encode(const std::string& text) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    out.reserve(text.size() * 3);
    for (unsigned char c : text) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back((char)c);
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0x0F]);
        }
    }
    return out;
}

bool parse_json(const std::string& text, JVal& out, std::string* err) {
    size_t start = 0;
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF &&
        (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) {
        start = 3;
    }
    std::string body = text.substr(start);
    JsonParser p(body);
    JVal value;
    if (!p.parse_value(value)) {
        if (err) *err = p.err.empty() ? "invalid JSON" : p.err;
        return false;
    }
    p.ws();
    if (p.i != body.size()) {
        if (err) *err = "trailing text after JSON";
        return false;
    }
    out = std::move(value);
    return true;
}

bool cache_read_text(const std::string& key, long long ttl_seconds, std::string& out) {
    if (key.empty() || ttl_seconds <= 0) return false;
    std::error_code ec;
    fs::path path = cache_path(key);
    auto stamp = fs::last_write_time(path, ec);
    if (ec) return false;
    auto age = std::chrono::duration_cast<std::chrono::seconds>(
                   fs::file_time_type::clock::now() - stamp)
                   .count();
    if (age > ttl_seconds) return false;
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return !out.empty();
}

void cache_write_text(const std::string& key, const std::string& body) {
    if (key.empty() || body.empty()) return;
    // The silent scanner and a window job can run at the same time briefly.
    static std::mutex cache_mu;
    std::lock_guard<std::mutex> lock(cache_mu);
    std::error_code ec;
    fs::path dir = cache_dir();
    fs::create_directories(dir, ec);
    fs::path path = cache_path(key);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return;
    out.write(body.data(), (std::streamsize)body.size());
}

bool http_get(const std::string& url,
              const std::vector<std::pair<std::string, std::string>>& params,
              const HttpOptions& opt, std::string& body, std::string& err,
              int* status_out) {
    err.clear();
    body.clear();
    if (status_out) *status_out = 0;

    if (g_stop.load()) {
        err = "stopped by user";
        return false;
    }

    const bool use_cache = opt.use_cache && !opt.cache_key.empty();
    if (use_cache) {
        std::string cached;
        if (cache_read_text(opt.cache_key, opt.cache_ttl, cached)) {
            body = std::move(cached);
            if (status_out) *status_out = 200;
            return true;
        }
    }

    std::string full = build_url(url, params);
    int attempts = opt.attempts < 1 ? 1 : opt.attempts;
    if (t_fast && attempts > 1) attempts = 1;
    std::string last_error = "request failed";
    int last_status = 0;

    for (int attempt = 0; attempt < attempts; ++attempt) {
        if (g_stop.load()) {
            err = "stopped by user";
            return false;
        }
        double pause = 0.0;
        if (!opt.pauses.empty()) {
            if (attempt < (int)opt.pauses.size()) pause = opt.pauses[(size_t)attempt];
        } else if (attempt > 0) {
            pause = opt.wait_seconds * std::pow(2.0, attempt - 1);
        }
        if (pause > 0.0 && !nap(pause)) {
            err = "stopped by user";
            return false;
        }

        int status = 0;
        std::string one_error;
        std::string one_body;
        if (http_once(full, opt, one_body, status, one_error)) {
            body = std::move(one_body);
            if (use_cache) cache_write_text(opt.cache_key, body);
            if (status_out) *status_out = status;
            return true;
        }
        last_error = one_error;
        last_status = status;
        if (status == 404) break;
        if (status != 0 && status != 200 && status != 429 && status != 500 && status != 502 &&
            status != 503 && status != 504) {
            break;
        }
    }

    if (status_out) *status_out = last_status;
    err = last_error.empty() ? "request failed" : last_error;
    return false;
}

bool get_json(const std::string& url,
              const std::vector<std::pair<std::string, std::string>>& params,
              const HttpOptions& opt, JVal& out, std::string& err) {
    const bool use_cache = opt.use_cache && !opt.cache_key.empty();
    if (use_cache) {
        std::string cached;
        if (cache_read_text(opt.cache_key, opt.cache_ttl, cached) &&
            parse_json(cached, out, &err)) {
            return true;
        }
    }

    // Only parsed JSON is cached, so a stray HTML error page cannot stick.
    // A 200 reply that is not JSON is retried, because free sources sometimes
    // send a temporary error page in place of the data.
    HttpOptions direct = opt;
    direct.use_cache = false;
    int tries = direct.attempts < 1 ? 1 : direct.attempts;
    if (t_fast && tries > 1) tries = 1;
    direct.attempts = 1;
    std::string last_err;
    for (int attempt = 0; attempt < tries; ++attempt) {
        if (attempt > 0) {
            const double pause = opt.wait_seconds * std::pow(2.0, attempt - 1);
            if (pause > 0.0 && !nap(pause)) {
                err = "stopped by user";
                return false;
            }
        }
        int status = 0;
        std::string body;
        if (!http_get(url, params, direct, body, err, &status)) {
            last_err = err;
            if (status != 0 && status != 429 && status != 500 && status != 502 &&
                status != 503 && status != 504)
                break;
            continue;
        }
        JVal parsed;
        if (parse_json(body, parsed, &last_err)) {
            out = std::move(parsed);
            if (use_cache) cache_write_text(opt.cache_key, body);
            return true;
        }
        last_err = "response was not JSON";
    }
    err = last_err.empty() ? "response was not JSON" : last_err;
    return false;
}

}  // namespace sl
