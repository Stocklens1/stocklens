// HTTP, disk cache and JSON for the native StockLens build.
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "core.h"

namespace sl {

// --------------------------------------------------------------------------
// Minimal JSON value
// --------------------------------------------------------------------------
struct JVal {
    enum Type { Null, Bool, Num, Str, Arr, Obj };
    Type type = Null;
    bool b = false;
    double num = 0.0;
    std::string str;
    std::vector<JVal> arr;
    std::map<std::string, JVal> obj;

    bool is_null() const { return type == Null; }
    bool is_obj() const { return type == Obj; }
    bool is_arr() const { return type == Arr; }
    bool is_str() const { return type == Str; }
    bool is_num() const { return type == Num; }

    size_t size() const;
    const JVal* get(const std::string& key) const;   // object member or null
    const JVal* at(size_t index) const;              // array item or null
    std::string as_str(const std::string& def = "") const;
    double as_num(double def = 0.0) const;
};

bool parse_json(const std::string& text, JVal& out, std::string* err = nullptr);

// --------------------------------------------------------------------------
// HTTP options and calls
// --------------------------------------------------------------------------
struct HttpOptions {
    int attempts = 3;
    double wait_seconds = 4.0;        // doubles after each failed attempt
    int timeout_seconds = 30;         // connect/send/receive
    long long cache_ttl = 1800;       // seconds
    bool use_cache = true;
    std::string cache_key;            // empty -> no cache
    std::vector<double> pauses;       // fixed pause before attempt N (GDELT)
    std::string user_agent;           // empty -> browser user agent
    std::string accept = "application/json, text/plain, */*";
};

// GET with cache and retries. body is the raw (UTF-8) response on success.
// status_out gets the HTTP status when provided (0 on a network failure).
bool http_get(const std::string& url,
              const std::vector<std::pair<std::string, std::string>>& params,
              const HttpOptions& opt, std::string& body, std::string& err,
              int* status_out = nullptr);

// GET plus JSON parse. Cache stores the raw body, so a cached reply still parses.
bool get_json(const std::string& url,
              const std::vector<std::pair<std::string, std::string>>& params,
              const HttpOptions& opt, JVal& out, std::string& err);

std::string url_encode(const std::string& text);

// Raw cache access, used by the GDELT loop that needs its own retry gate.
bool cache_read_text(const std::string& key, long long ttl_seconds, std::string& out);
void cache_write_text(const std::string& key, const std::string& body);

// Stop flag, shared with the user interface.
void request_stop();
bool stop_requested();
void reset_stop();

// Quick mode for the silent tray scanner. It applies to the calling thread
// only: network waits are capped at 8 seconds and requests are not repeated.
void set_fast_mode(bool on);
bool fast_mode();

}  // namespace sl
