// StockLens training tools: history fetch, causal features, walk-forward tests.
//
// The simulation is honest about time order. A decision for day t only uses
// rows up to day t. Forward returns are used as labels, never as inputs.
#include "core.h"
#include "net.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace sl {
namespace {

std::string g_data = "data";
bool g_online = false;

// ---------------------------------------------------------------------------
// Files and CSV helpers
// ---------------------------------------------------------------------------
void ensure_parent(const std::string& path) {
    std::error_code ec;
    fs::path p = fs::u8path(path);
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
}

bool write_text(const std::string& path, const std::string& text) {
    ensure_parent(path);
    std::ofstream out(fs::u8path(path), std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(text.data(), (std::streamsize)text.size());
    return out.good();
}

std::string read_text(const std::string& path) {
    std::ifstream in(fs::u8path(path), std::ios::binary);
    if (!in) return "";
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (true) {
        size_t at = s.find(sep, pos);
        if (at == std::string::npos) {
            out.push_back(s.substr(pos));
            break;
        }
        out.push_back(s.substr(pos, at - pos));
        pos = at + 1;
    }
    return out;
}

std::vector<std::string> csv_files(const std::string& dir) {
    std::vector<std::string> names;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(fs::u8path(dir), ec)) {
        if (!entry.is_regular_file()) continue;
        if (entry.path().extension() != ".csv") continue;
        names.push_back(entry.path().u8string());
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::vector<std::string> split_list(const std::string& text) {
    std::vector<std::string> out;
    for (const std::string& part : split(text, ',')) {
        std::string t = to_upper(trim(part));
        if (!t.empty()) out.push_back(t);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Yahoo chart fetch: adjusted close and trading volume, 10 years
// ---------------------------------------------------------------------------
struct YBar {
    std::string date;
    long long day = 0;
    double close = 0.0;
    double volume = 0.0;
};

bool fetch_yahoo_hist(const std::string& ticker, const std::string& range,
                      std::vector<YBar>& bars, std::string& name) {
    bars.clear();
    name.clear();
    for (const char* host : {"query1", "query2"}) {
        HttpOptions opt;
        opt.cache_key = "sim:chart:" + ticker + ":" + range;
        opt.cache_ttl = 14LL * 86400;
        opt.attempts = 3;
        opt.wait_seconds = 3.0;
        JVal data;
        std::string err;
        const std::string url = std::string("https://") + host +
                                ".finance.yahoo.com/v8/finance/chart/" + url_encode(ticker);
        if (!get_json(url,
                      {{"interval", "1d"}, {"range", range}, {"includePrePost", "false"}}, opt,
                      data, err))
            continue;
        const JVal* chart = data.get("chart");
        const JVal* result = chart ? chart->get("result") : nullptr;
        if (!result || !result->is_arr() || result->arr.empty()) continue;
        const JVal& block = result->arr[0];
        const JVal* stamps = block.get("timestamp");
        const JVal* indicators = block.get("indicators");
        if (!stamps || !stamps->is_arr() || !indicators) continue;
        const JVal* quote = indicators->get("quote");
        const JVal* q0 = (quote && quote->is_arr() && !quote->arr.empty()) ? &quote->arr[0]
                                                                         : nullptr;
        const JVal* closes = q0 ? q0->get("close") : nullptr;
        const JVal* volumes = q0 ? q0->get("volume") : nullptr;
        const JVal* adj_series = indicators->get("adjclose");
        const JVal* adj = nullptr;
        if (adj_series && adj_series->is_arr() && !adj_series->arr.empty())
            adj = adj_series->arr[0].get("adjclose");
        const JVal* usable = closes;
        if (adj && adj->is_arr() && adj->arr.size() == stamps->arr.size()) usable = adj;
        if (!usable || !usable->is_arr()) continue;
        const size_t n = std::min(stamps->arr.size(), usable->arr.size());
        std::vector<YBar> got;
        got.reserve(n);
        for (size_t i = 0; i < n; ++i) {
            const double ts = stamps->arr[i].as_num(0.0);
            if (ts <= 0.0 || usable->arr[i].is_null()) continue;
            const double close = usable->arr[i].as_num(0.0);
            if (close <= 0.0) continue;
            YBar b;
            b.day = (long long)std::floor(ts / 86400.0);
            b.date = iso_from_days(b.day);
            b.close = close;
            b.volume = (volumes && volumes->is_arr() && i < volumes->arr.size() &&
                        !volumes->arr[i].is_null())
                           ? volumes->arr[i].as_num(0.0)
                           : 0.0;
            got.push_back(b);
        }
        const JVal* meta = block.get("meta");
        if (meta) {
            const JVal* ln = meta->get("longName");
            if (ln && ln->is_str()) name = ln->str;
            if (name.empty()) {
                const JVal* sn = meta->get("shortName");
                if (sn && sn->is_str()) name = sn->str;
            }
        }
        if (got.size() >= 120) {
            bars = std::move(got);
            return true;
        }
    }
    return false;
}

std::string prices_csv(const std::vector<YBar>& bars) {
    std::string out = "date,close,volume\n";
    char buf[128];
    for (const YBar& b : bars) {
        std::snprintf(buf, sizeof buf, "%s,%.4f,%.0f\n", b.date.c_str(), b.close, b.volume);
        out += buf;
    }
    return out;
}

// ---------------------------------------------------------------------------
// GDELT tone from the app cache (and optionally live)
// ---------------------------------------------------------------------------
void timeline_values(const std::string& body, std::map<long long, double>& out) {
    JVal root;
    if (!parse_json(body, root, nullptr)) return;
    const JVal* timeline = root.get("timeline");
    if (!timeline || !timeline->is_arr()) return;
    for (const JVal& series : timeline->arr) {
        const JVal* points = series.get("data");
        if (!points || !points->is_arr()) continue;
        for (const JVal& pt : points->arr) {
            const JVal* dt = pt.get("date");
            const JVal* val = pt.get("value");
            if (!dt || !val || val->is_null()) continue;
            const std::string raw = dt->as_str("");
            if (raw.size() < 8) continue;
            const std::string iso =
                raw.substr(0, 4) + "-" + raw.substr(4, 2) + "-" + raw.substr(6, 2);
            out[parse_iso_day(iso)] = val->as_num(0.0);
        }
        break;
    }
}

bool cached_tone(const std::string& name, const std::string& ticker,
                 std::map<long long, NewsDay>& out) {
    std::string body;
    std::map<long long, double> tone;
    std::map<long long, double> vol;
    for (const std::string& key : {"gdelt:tone:" + name + ":1y", "gdelt:tone:" + ticker + ":1y"}) {
        if (key.size() > 8 && cache_read_text(key, 60LL * 86400, body)) {
            timeline_values(body, tone);
            if (!tone.empty()) break;
        }
    }
    for (const std::string& key : {"gdelt:vol:" + name + ":1y", "gdelt:vol:" + ticker + ":1y"}) {
        if (cache_read_text(key, 60LL * 86400, body)) {
            timeline_values(body, vol);
            if (!vol.empty()) break;
        }
    }
    for (const auto& kv : tone) out[kv.first].tone = kv.second;
    for (const auto& kv : vol) out[kv.first].vol = kv.second;
    return !tone.empty() || !vol.empty();
}

bool live_gdelt(const std::string& name, const std::string& ticker,
                std::map<long long, double>& tone, std::map<long long, double>& vol) {
    const std::string term = name.empty() ? ticker : name;
    const std::string query = "\"" + term + "\" sourcelang:english";
    for (int mode = 0; mode < 2; ++mode) {
        const char* m = mode == 0 ? "timelinetone" : "timelinevolraw";
        const std::string key =
            std::string(mode == 0 ? "gdelt:tone:" : "gdelt:vol:") + term + ":1y";
        HttpOptions opt;
        opt.cache_key = key;
        opt.cache_ttl = 7LL * 86400;
        opt.attempts = 1;
        opt.timeout_seconds = 20;
        opt.use_cache = false;
        std::string body;
        std::string err;
        std::string url = std::string("https://api.gdeltproject.org/api/v2/doc/doc?query=") +
                          url_encode(query) + "&mode=" + m + "&format=json&timespan=1y";
        int status = 0;
        (void)key;
        if (!http_get(url, {}, opt, body, err, &status) || status != 200) continue;
        std::map<long long, double> parsed;
        timeline_values(body, parsed);
        if (mode == 0)
            tone = std::move(parsed);
        else
            vol = std::move(parsed);
    }
    return !tone.empty() || !vol.empty();
}

// ---------------------------------------------------------------------------
// Dataset: prices plus optional tone
// ---------------------------------------------------------------------------
struct SectorRef {
    std::string ticker;
    std::vector<YBar> bars;
};

struct TSeries {
    std::string ticker;
    std::vector<YBar> bars;
    std::map<long long, NewsDay> news;
    std::vector<double> ret1, mom5, mom10, mom20, mom60, mom120, mom250, vola5, vola20, vola60;
    std::vector<double> pvolz, dist50, dist200, ddown252, up252, rsi14, range10, range20, vol_trend;
    std::vector<char> has_pvolz;
    std::vector<double> tone_today, tone5, nvolz;
    std::vector<char> has_tone, has_tone5, has_nvolz;
    // Sector fund (SPDR ETF) features, aligned by date and causal.
    std::vector<double> sec_mom5, sec_mom20, sec_mom60, sec_dist200, sec_above50;
    std::vector<char> has_sec5, has_sec20, has_sec60, has_sec50, has_sec200;
};

bool load_prices(const std::string& path, std::vector<YBar>& bars) {
    bars.clear();
    std::istringstream in(read_text(path));
    std::string line;
    if (!std::getline(in, line)) return false;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty()) continue;
        std::vector<std::string> c = split(line, ',');
        if (c.size() < 2) continue;
        YBar b;
        b.date = trim(c[0]);
        b.day = parse_iso_day(b.date);
        b.close = std::atof(c[1].c_str());
        b.volume = c.size() > 2 ? std::atof(c[2].c_str()) : 0.0;
        if (b.day < -1000000000LL || b.close <= 0.0) continue;
        bars.push_back(b);
    }
    std::sort(bars.begin(), bars.end(), [](const YBar& a, const YBar& b) { return a.day < b.day; });
    return bars.size() > 30;
}

bool load_tone(const std::string& path, std::map<long long, NewsDay>& news) {
    news.clear();
    std::istringstream in(read_text(path));
    std::string line;
    if (!std::getline(in, line)) return false;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty()) continue;
        std::vector<std::string> c = split(line, ',');
        if (c.size() < 2) continue;
        const long long day = parse_iso_day(trim(c[0]));
        if (day < -1000000000LL) continue;
        NewsDay nd;
        if (!trim(c[1]).empty()) nd.tone = std::atof(c[1].c_str());
        if (c.size() > 2 && !trim(c[2]).empty()) {
            const double v = std::atof(c[2].c_str());
            if (v > 0.0) nd.vol = v;
        }
        if (nd.tone || nd.vol) news[day] = nd;
    }
    return !news.empty();
}

double mean_of(const std::vector<double>& v) {
    if (v.empty()) return 0.0;
    double s = 0.0;
    for (double x : v) s += x;
    return s / (double)v.size();
}

double median_of(std::vector<double> v) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    const size_t n = v.size();
    return n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

void build_features(TSeries& s, const SectorRef* sector = nullptr) {
    const size_t n = s.bars.size();
    s.sec_mom5.assign(n, 0.0);
    s.sec_mom20.assign(n, 0.0);
    s.sec_mom60.assign(n, 0.0);
    s.sec_dist200.assign(n, 0.0);
    s.sec_above50.assign(n, 0.0);
    s.has_sec5.assign(n, 0);
    s.has_sec20.assign(n, 0);
    s.has_sec60.assign(n, 0);
    s.has_sec50.assign(n, 0);
    s.has_sec200.assign(n, 0);
    s.ret1.assign(n, 0.0);
    s.mom5.assign(n, 0.0);
    s.mom10.assign(n, 0.0);
    s.mom20.assign(n, 0.0);
    s.mom60.assign(n, 0.0);
    s.mom120.assign(n, 0.0);
    s.mom250.assign(n, 0.0);
    s.vola5.assign(n, 0.0);
    s.vola20.assign(n, 0.0);
    s.vola60.assign(n, 0.0);
    s.pvolz.assign(n, 0.0);
    s.has_pvolz.assign(n, 0);
    s.dist50.assign(n, 0.0);
    s.dist200.assign(n, 0.0);
    s.ddown252.assign(n, 0.0);
    s.up252.assign(n, 0.0);
    s.rsi14.assign(n, 50.0);
    s.range10.assign(n, 0.5);
    s.range20.assign(n, 0.5);
    s.vol_trend.assign(n, 0.0);
    s.tone_today.assign(n, 0.0);
    s.tone5.assign(n, 0.0);
    s.nvolz.assign(n, 0.0);
    s.has_tone.assign(n, 0);
    s.has_tone5.assign(n, 0);
    s.has_nvolz.assign(n, 0);

    std::vector<double> ret(n, 0.0);
    for (size_t i = 1; i < n; ++i) {
        if (s.bars[i - 1].close > 0.0) ret[i] = s.bars[i].close / s.bars[i - 1].close - 1.0;
    }
    auto sd_of = [](const std::vector<double>& w) {
        if (w.size() < 2) return 0.0;
        const double mu = mean_of(w);
        double ss = 0.0;
        for (double x : w) ss += (x - mu) * (x - mu);
        return std::sqrt(ss / (double)(w.size() - 1));
    };
    for (size_t i = 0; i < n; ++i) {
        if (i >= 1) s.ret1[i] = ret[i] * 100.0;
        const double c = s.bars[i].close;
        if (i >= 5) s.mom5[i] = (c / s.bars[i - 5].close - 1.0) * 100.0;
        if (i >= 10) s.mom10[i] = (c / s.bars[i - 10].close - 1.0) * 100.0;
        if (i >= 20) {
            s.mom20[i] = (c / s.bars[i - 20].close - 1.0) * 100.0;
            std::vector<double> w;
            for (size_t k = i - 19; k <= i; ++k) w.push_back(ret[k]);
            s.vola20[i] = sd_of(w) * std::sqrt(252.0) * 100.0;
        }
        if (i >= 5) {
            std::vector<double> w;
            for (size_t k = i - 4; k <= i; ++k) w.push_back(ret[k]);
            s.vola5[i] = sd_of(w) * std::sqrt(252.0) * 100.0;
        }
        if (i >= 60) {
            s.mom60[i] = (c / s.bars[i - 60].close - 1.0) * 100.0;
            std::vector<double> w;
            for (size_t k = i - 59; k <= i; ++k) w.push_back(ret[k]);
            s.vola60[i] = sd_of(w) * std::sqrt(252.0) * 100.0;
        }
        if (i >= 120) s.mom120[i] = (c / s.bars[i - 120].close - 1.0) * 100.0;
        if (i >= 250) s.mom250[i] = (c / s.bars[i - 250].close - 1.0) * 100.0;
        if (i >= 50) {
            double sum = 0.0;
            for (size_t k = i - 49; k <= i; ++k) sum += s.bars[k].close;
            const double sma = sum / 50.0;
            if (sma > 0.0) s.dist50[i] = (c / sma - 1.0) * 100.0;
        }
        if (i >= 200) {
            double sum = 0.0;
            for (size_t k = i - 199; k <= i; ++k) sum += s.bars[k].close;
            const double sma = sum / 200.0;
            if (sma > 0.0) s.dist200[i] = (c / sma - 1.0) * 100.0;
        }
        if (i >= 251) {
            double hi = 0.0, lo = c;
            for (size_t k = i - 251; k <= i; ++k) {
                hi = std::max(hi, s.bars[k].close);
                lo = std::min(lo, s.bars[k].close);
            }
            if (hi > 0.0) s.ddown252[i] = (c / hi - 1.0) * 100.0;
            if (lo > 0.0) s.up252[i] = (c / lo - 1.0) * 100.0;
        }
        if (i >= 9) {
            double mn = c, mx = c;
            for (size_t k = i - 9; k <= i; ++k) {
                mn = std::min(mn, s.bars[k].close);
                mx = std::max(mx, s.bars[k].close);
            }
            s.range10[i] = mx > mn ? (c - mn) / (mx - mn) : 0.5;
        }
        if (i >= 19) {
            double mn = c, mx = c;
            for (size_t k = i - 19; k <= i; ++k) {
                mn = std::min(mn, s.bars[k].close);
                mx = std::max(mx, s.bars[k].close);
            }
            s.range20[i] = mx > mn ? (c - mn) / (mx - mn) : 0.5;
        }
        if (i >= 14) {
            double g = 0.0, l = 0.0;
            for (size_t k = i - 13; k <= i; ++k) {
                if (ret[k] > 0.0)
                    g += ret[k];
                else
                    l -= ret[k];
            }
            s.rsi14[i] = (g + l) > 0.0 ? 100.0 * g / (g + l) : 50.0;
        }
        if (i >= 60) {
            double s5 = 0.0, s60 = 0.0;
            int c5 = 0, c60 = 0;
            for (size_t k = i - 4; k <= i; ++k)
                if (s.bars[k].volume > 0.0) {
                    s5 += std::log(s.bars[k].volume);
                    ++c5;
                }
            for (size_t k = i - 59; k <= i; ++k)
                if (s.bars[k].volume > 0.0) {
                    s60 += std::log(s.bars[k].volume);
                    ++c60;
                }
            if (c5 >= 3 && c60 >= 30) s.vol_trend[i] = s5 / c5 - s60 / c60;
        }
        // Trading volume z-score against its own prior 60 days (log volume).
        if (i >= 20 && s.bars[i].volume > 0.0) {
            std::vector<double> hist;
            const size_t start = i > 60 ? i - 60 : 0;
            for (size_t k = start; k < i; ++k) {
                if (s.bars[k].volume > 0.0) hist.push_back(std::log(s.bars[k].volume));
            }
            if (hist.size() >= 20) {
                const double mu = mean_of(hist);
                double ss = 0.0;
                for (double x : hist) ss += (x - mu) * (x - mu);
                const double sd = hist.size() > 1
                                      ? std::sqrt(ss / (double)(hist.size() - 1))
                                      : 0.0;
                s.pvolz[i] = sd > 0.0 ? (std::log(s.bars[i].volume) - mu) / sd : 0.0;
                s.has_pvolz[i] = 1;
            }
        }
    }

    // Sector fund features: the last ETF bar on or before the stock's day.
    // Nothing after that day is read, so the alignment stays causal.
    if (sector && !sector->bars.empty()) {
        const auto& sb = sector->bars;
        size_t next = 0;
        bool have = false;
        for (size_t i = 0; i < n; ++i) {
            while (next < sb.size() && sb[next].day <= s.bars[i].day) {
                ++next;
                have = true;
            }
            if (!have || next == 0) continue;
            const size_t k = next - 1;
            const double c = sb[k].close;
            if (c <= 0.0) continue;
            if (k >= 5 && sb[k - 5].close > 0.0) {
                s.sec_mom5[i] = (c / sb[k - 5].close - 1.0) * 100.0;
                s.has_sec5[i] = 1;
            }
            if (k >= 20 && sb[k - 20].close > 0.0) {
                s.sec_mom20[i] = (c / sb[k - 20].close - 1.0) * 100.0;
                s.has_sec20[i] = 1;
            }
            if (k >= 60 && sb[k - 60].close > 0.0) {
                s.sec_mom60[i] = (c / sb[k - 60].close - 1.0) * 100.0;
                s.has_sec60[i] = 1;
            }
            if (k >= 49) {
                double sum = 0.0;
                for (size_t z = k - 49; z <= k; ++z) sum += sb[z].close;
                const double sma = sum / 50.0;
                if (sma > 0.0) {
                    s.sec_above50[i] = c > sma ? 1.0 : 0.0;
                    s.has_sec50[i] = 1;
                }
            }
            if (k >= 199) {
                double sum = 0.0;
                for (size_t z = k - 199; z <= k; ++z) sum += sb[z].close;
                const double sma = sum / 200.0;
                if (sma > 0.0) {
                    s.sec_dist200[i] = (c / sma - 1.0) * 100.0;
                    s.has_sec200[i] = 1;
                }
            }
        }
    }

    // News features (only when a tone file exists).
    if (!s.news.empty()) {
        std::vector<double> tones;
        for (size_t i = 0; i < n; ++i) {
            auto it = s.news.find(s.bars[i].day);
            if (it != s.news.end()) {
                if (it->second.tone) {
                    s.tone_today[i] = *it->second.tone;
                    s.has_tone[i] = 1;
                    tones.push_back(*it->second.tone);
                    if (tones.size() > 5) tones.erase(tones.begin());
                }
                if (it->second.vol) {
                    std::vector<double> hist;
                    const size_t start = i > 60 ? i - 60 : 0;
                    for (size_t k = start; k < i; ++k) {
                        auto pit = s.news.find(s.bars[k].day);
                        if (pit != s.news.end() && pit->second.vol && *pit->second.vol > 0.0)
                            hist.push_back(*pit->second.vol);
                    }
                    if (hist.size() >= 20) {
                        const double mu = mean_of(hist);
                        double ss = 0.0;
                        for (double x : hist) ss += (x - mu) * (x - mu);
                        const double sd = hist.size() > 1
                                              ? std::sqrt(ss / (double)(hist.size() - 1))
                                              : 0.0;
                        s.nvolz[i] = sd > 0.0 ? (*it->second.vol - mu) / sd : 0.0;
                        s.has_nvolz[i] = 1;
                    }
                }
            }
            if (tones.size() >= 3) {
                s.tone5[i] = mean_of(tones);
                s.has_tone5[i] = 1;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Simulation row: features known at day t, plus forward labels
// ---------------------------------------------------------------------------
struct SimRow {
    std::string ticker, date;
    long long day = 0;
    int bar = 0;
    int period = 0;   // 0 train, 1 validate, 2 test
    bool has_fwd5 = false, has_exc = false;
    double fwd5 = 0.0, exc5 = 0.0, fwd1 = 0.0, fwd20 = 0.0;
    double ret1 = 0.0, mom5 = 0.0, mom20 = 0.0, mom60 = 0.0, vola20 = 0.0;
    double mom10 = 0.0, mom120 = 0.0, mom250 = 0.0;
    double vola5 = 0.0, vola60 = 0.0;
    double pvolz = 0.0, dist50 = 0.0, dist200 = 0.0, ddown252 = 0.0, up252 = 0.0;
    double rsi14 = 50.0, range10 = 0.5, range20 = 0.5, vol_trend = 0.0;
    bool has_pvolz = false;
    bool has_tone = false, has_tone5 = false, has_nvolz = false;
    double tone_today = 0.0, tone5 = 0.0, nvolz = 0.0;
    double spy_mom20 = 0.0, spy_ret5 = 0.0;
    double spy_mom60 = 0.0, spy_vola20 = 0.0, spy_vola60 = 0.0;
    double spy_ret1 = 0.0, spy_mom120 = 0.0, spy_dist200 = 0.0, spy_ddown252 = 0.0, spy_rsi14 = 50.0;
    bool spy_above200 = false, spy_above50 = false;
    double sec_mom5 = 0.0, sec_mom20 = 0.0, sec_mom60 = 0.0, sec_dist200 = 0.0;
    double sec_above50 = 0.0;
    bool has_sec5 = false, has_sec20 = false, has_sec60 = false, has_sec50 = false;
    bool has_sec200 = false;
    bool has_analog = false;
    int an_n = 0;
    double an_win = 0.0, an_med = 0.0, an_mean = 0.0, an_dist = 0.0;
    double base_win = 0.0, base_med = 0.0, base_mean = 0.0;
};

struct TmpRow {
    int bar = 0;
    bool has_pvolz = false;
    double f[4] = {0, 0, 0, 0};   // pvolz, mom5, mom20, vola20
    bool has_fwd5 = false, has_fwd20 = false;
    double fwd5 = 0.0, fwd20 = 0.0;
};

// Price/volume analog search, causal: uses only rows up to t.
void price_analogs(const std::vector<TmpRow>& rows, size_t t, int k, int gap,
                   const double weights[4], SimRow& out) {
    // Standardise over rows up to t that have all four features.
    double mu[4] = {0, 0, 0, 0}, sd[4] = {1, 1, 1, 1};
    size_t count = 0;
    for (size_t i = 0; i <= t; ++i) {
        if (!rows[i].has_pvolz) continue;
        ++count;
        for (int f = 0; f < 4; ++f) mu[f] += rows[i].f[f];
    }
    if (count < 60) return;
    for (int f = 0; f < 4; ++f) mu[f] /= (double)count;
    double ss[4] = {0, 0, 0, 0};
    for (size_t i = 0; i <= t; ++i) {
        if (!rows[i].has_pvolz) continue;
        for (int f = 0; f < 4; ++f) {
            const double d = rows[i].f[f] - mu[f];
            ss[f] += d * d;
        }
    }
    double wsum = 0.0;
    for (int f = 0; f < 4; ++f) {
        sd[f] = count > 1 ? std::sqrt(ss[f] / (double)(count - 1)) : 1.0;
        if (sd[f] <= 0.0) sd[f] = 1.0;
        wsum += weights[f];
    }
    if (wsum <= 0.0) return;

    double cur[4];
    for (int f = 0; f < 4; ++f) cur[f] = (rows[t].f[f] - mu[f]) / sd[f];

    struct Cand {
        double dist;
        size_t idx;
    };
    std::vector<Cand> cand;
    const int t_bar = rows[t].bar;
    for (size_t j = 0; j <= t; ++j) {
        const TmpRow& r = rows[j];
        if (!r.has_pvolz || !r.has_fwd20) continue;
        if (r.bar > t_bar - 20) continue;
        double sum = 0.0;
        for (int f = 0; f < 4; ++f) {
            const double z = (r.f[f] - mu[f]) / sd[f];
            const double diff = z - cur[f];
            sum += weights[f] * diff * diff;
        }
        cand.push_back({std::sqrt(sum / wsum), j});
    }
    if (cand.size() < 30) return;

    const size_t pool = std::min<size_t>(cand.size(), 160);
    std::nth_element(cand.begin(), cand.begin() + (long)pool, cand.end(),
                     [](const Cand& a, const Cand& b) { return a.dist < b.dist; });
    cand.resize(pool);
    std::stable_sort(cand.begin(), cand.end(),
                     [](const Cand& a, const Cand& b) { return a.dist < b.dist; });

    std::vector<int> used_bars;
    std::vector<double> fw;
    double dsum = 0.0;
    for (const Cand& c : cand) {
        const TmpRow& r = rows[c.idx];
        bool too_close = false;
        for (int b : used_bars) {
            if (std::abs(r.bar - b) < gap) {
                too_close = true;
                break;
            }
        }
        if (too_close) continue;
        used_bars.push_back(r.bar);
        fw.push_back(r.fwd5);
        dsum += c.dist;
        if ((int)fw.size() >= k) break;
    }
    if (fw.size() < 8) return;

    // Baseline: all candidate days with a known 5-day forward return.
    std::vector<double> base;
    for (size_t j = 0; j <= t; ++j) {
        const TmpRow& r = rows[j];
        if (r.has_fwd5 && r.bar <= t_bar - 5) base.push_back(r.fwd5);
    }
    if (base.size() < 30) return;

    int wins = 0;
    double sum = 0.0;
    for (double x : fw) {
        sum += x;
        if (x > 0.0) ++wins;
    }
    int bwins = 0;
    double bsum = 0.0;
    for (double x : base) {
        bsum += x;
        if (x > 0.0) ++bwins;
    }
    out.has_analog = true;
    out.an_n = (int)fw.size();
    out.an_win = (double)wins / (double)fw.size();
    out.an_mean = sum / (double)fw.size();
    out.an_med = median_of(fw);
    out.an_dist = dsum / (double)fw.size();
    out.base_win = (double)bwins / (double)base.size();
    out.base_mean = bsum / (double)base.size();
    out.base_med = median_of(base);
}

struct SpyRef {
    std::vector<YBar> bars;
    std::map<long long, size_t> pos;
    std::vector<double> vola20, vola60;

    // Rolling annualised realised volatility of daily SPY returns (percent).
    void build() {
        const size_t n = bars.size();
        std::vector<double> ret(n, 0.0);
        for (size_t i = 1; i < n; ++i)
            if (bars[i - 1].close > 0.0)
                ret[i] = (bars[i].close / bars[i - 1].close - 1.0) * 100.0;
        vola20.assign(n, 0.0);
        vola60.assign(n, 0.0);
        auto roll = [&](size_t end, size_t win) {
            double s = 0.0, ss = 0.0;
            for (size_t z = end - win + 1; z <= end; ++z) {
                s += ret[z];
                ss += ret[z] * ret[z];
            }
            const double mean = s / (double)win;
            const double var = std::max(0.0, ss / (double)win - mean * mean);
            return std::sqrt(var) * std::sqrt(252.0);
        };
        for (size_t i = 19; i < n; ++i) vola20[i] = roll(i, 20);
        for (size_t i = 59; i < n; ++i) vola60[i] = roll(i, 60);
    }
};

struct Dataset {
    std::vector<TSeries> stocks;
    SpyRef spy;
    std::map<std::string, SectorRef> sectors;
    std::map<std::string, std::string> sector_map;   // stock ticker -> ETF ticker
};

bool load_dataset(Dataset& ds) {
    ds.stocks.clear();
    ds.spy = SpyRef();
    ds.sectors.clear();
    ds.sector_map.clear();
    // Stock -> sector ETF map (data/sector_map.csv, header ticker,sector_etf).
    {
        std::istringstream in(read_text(g_data + "/sector_map.csv"));
        std::string line;
        std::getline(in, line);
        while (std::getline(in, line)) {
            line = trim(line);
            if (line.empty()) continue;
            std::vector<std::string> c = split(line, ',');
            if (c.size() < 2) continue;
            ds.sector_map[to_upper(trim(c[0]))] = to_upper(trim(c[1]));
        }
    }
    // Sector ETF price series (data/sectors/*.csv).
    for (const std::string& path : csv_files(g_data + "/sectors")) {
        std::string name = fs::u8path(path).filename().u8string();
        name = to_upper(name.substr(0, name.find_last_of('.')));
        std::vector<YBar> bars;
        if (!load_prices(path, bars)) continue;
        SectorRef sec;
        sec.ticker = name;
        sec.bars = std::move(bars);
        ds.sectors[name] = std::move(sec);
    }
    const std::string prices_dir = g_data + "/prices";
    for (const std::string& path : csv_files(prices_dir)) {
        std::string name = fs::u8path(path).filename().u8string();
        name = name.substr(0, name.find_last_of('.'));
        std::vector<YBar> bars;
        if (!load_prices(path, bars)) continue;
        if (name == "SPY") {
            ds.spy.bars = bars;
            for (size_t i = 0; i < bars.size(); ++i) ds.spy.pos[bars[i].day] = i;
            continue;
        }
        TSeries s;
        s.ticker = name;
        s.bars = std::move(bars);
        load_tone(g_data + "/tone/" + name + ".csv", s.news);
        const SectorRef* sec = nullptr;
        const auto sm = ds.sector_map.find(to_upper(name));
        if (sm != ds.sector_map.end()) {
            const auto sit = ds.sectors.find(sm->second);
            if (sit != ds.sectors.end()) sec = &sit->second;
        }
        build_features(s, sec);
        ds.stocks.push_back(std::move(s));
    }
    ds.spy.build();
    return !ds.stocks.empty() && !ds.spy.bars.empty();
}

const double kWeights[4] = {0.6, 0.5, 1.0, 0.8};   // pvolz, mom5, mom20, vola20

std::vector<SimRow> build_rows(const Dataset& ds, int k, int gap, bool want_analogs = true) {
    size_t est_rows = 0;
    for (const TSeries& s : ds.stocks)
        if (s.bars.size() > 265) est_rows += s.bars.size() - 265;
    std::vector<SimRow> rows;
    rows.reserve(est_rows);
    for (const TSeries& s : ds.stocks) {
        const size_t n = s.bars.size();
        if (n < 300) continue;
        std::vector<TmpRow> tmp(n);
        for (size_t i = 0; i < n; ++i) {
            TmpRow& r = tmp[i];
            r.bar = (int)i;
            r.has_pvolz = s.has_pvolz[i] != 0;
            r.f[0] = s.pvolz[i];
            r.f[1] = s.mom5[i];
            r.f[2] = s.mom20[i];
            r.f[3] = s.vola20[i];
            if (i + 5 < n) {
                r.has_fwd5 = true;
                r.fwd5 = (s.bars[i + 5].close / s.bars[i].close - 1.0) * 100.0;
            }
            if (i + 20 < n) {
                r.has_fwd20 = true;
                r.fwd20 = (s.bars[i + 20].close / s.bars[i].close - 1.0) * 100.0;
            }
        }
        for (size_t i = 260; i + 5 < n; ++i) {
            SimRow row;
            row.ticker = s.ticker;
            row.date = s.bars[i].date;
            row.day = s.bars[i].day;
            row.bar = (int)i;
            row.has_fwd5 = tmp[i].has_fwd5;
            row.fwd5 = tmp[i].fwd5;
            if (i + 1 < n)
                row.fwd1 = (s.bars[i + 1].close / s.bars[i].close - 1.0) * 100.0;
            if (i + 20 < n)
                row.fwd20 = (s.bars[i + 20].close / s.bars[i].close - 1.0) * 100.0;
            row.ret1 = s.ret1[i];
            row.mom5 = s.mom5[i];
            row.mom20 = s.mom20[i];
            row.mom60 = s.mom60[i];
            row.vola20 = s.vola20[i];
            row.pvolz = s.pvolz[i];
            row.has_pvolz = s.has_pvolz[i] != 0;
            row.dist50 = s.dist50[i];
            row.dist200 = s.dist200[i];
            row.ddown252 = s.ddown252[i];
            row.mom10 = s.mom10[i];
            row.mom120 = s.mom120[i];
            row.mom250 = s.mom250[i];
            row.vola5 = s.vola5[i];
            row.vola60 = s.vola60[i];
            row.up252 = s.up252[i];
            row.rsi14 = s.rsi14[i];
            row.range10 = s.range10[i];
            row.range20 = s.range20[i];
            row.vol_trend = s.vol_trend[i];
            row.has_tone = s.has_tone[i] != 0;
            row.tone_today = s.tone_today[i];
            row.has_tone5 = s.has_tone5[i] != 0;
            row.tone5 = s.tone5[i];
            row.has_nvolz = s.has_nvolz[i] != 0;
            row.nvolz = s.nvolz[i];
            row.sec_mom5 = s.sec_mom5[i];
            row.sec_mom20 = s.sec_mom20[i];
            row.sec_mom60 = s.sec_mom60[i];
            row.sec_dist200 = s.sec_dist200[i];
            row.sec_above50 = s.sec_above50[i];
            row.has_sec5 = s.has_sec5[i] != 0;
            row.has_sec20 = s.has_sec20[i] != 0;
            row.has_sec60 = s.has_sec60[i] != 0;
            row.has_sec50 = s.has_sec50[i] != 0;
            row.has_sec200 = s.has_sec200[i] != 0;

            auto sp = ds.spy.pos.find(row.day);
            if (sp != ds.spy.pos.end()) {
                const size_t si = sp->second;
                const auto& sb = ds.spy.bars;
                if (si >= 20) {
                    row.spy_mom20 =
                        (sb[si].close / sb[si - 20].close - 1.0) * 100.0;
                    row.spy_ret5 = (sb[si].close / sb[si - 5].close - 1.0) * 100.0;
                }
                if (si >= 60)
                    row.spy_mom60 = (sb[si].close / sb[si - 60].close - 1.0) * 100.0;
                else
                    row.spy_mom60 = 0.0;
                if (si >= 1) row.spy_ret1 = (sb[si].close / sb[si - 1].close - 1.0) * 100.0;
                if (si >= 50) {
                    double s50 = 0.0;
                    for (size_t z = si - 49; z <= si; ++z) s50 += sb[z].close;
                    row.spy_above50 = sb[si].close > s50 / 50.0;
                }
                if (si >= 120)
                    row.spy_mom120 = (sb[si].close / sb[si - 120].close - 1.0) * 100.0;
                row.spy_vola20 = ds.spy.vola20[si];
                row.spy_vola60 = ds.spy.vola60[si];
                if (si >= 200) {
                    double sum = 0.0;
                    for (size_t z = si - 199; z <= si; ++z) sum += sb[z].close;
                    row.spy_above200 = sb[si].close > sum / 200.0;
                    if (sum > 0.0) row.spy_dist200 = (sb[si].close / (sum / 200.0) - 1.0) * 100.0;
                }
                if (si >= 251) {
                    double hi = 0.0;
                    for (size_t z = si - 251; z <= si; ++z) hi = std::max(hi, sb[z].close);
                    if (hi > 0.0) row.spy_ddown252 = (sb[si].close / hi - 1.0) * 100.0;
                }
                if (si >= 15) {
                    double g = 0.0, l = 0.0;
                    for (size_t z = si - 13; z <= si; ++z) {
                        const double rr = sb[z].close / sb[z - 1].close - 1.0;
                        if (rr > 0.0)
                            g += rr;
                        else
                            l -= rr;
                    }
                    row.spy_rsi14 = (g + l) > 0.0 ? 100.0 * g / (g + l) : 50.0;
                }
                if (i + 5 < n) {
                    auto sp2 = ds.spy.pos.find(s.bars[i + 5].day);
                    if (sp2 != ds.spy.pos.end() && sb[si].close > 0.0) {
                        const double spy_fwd =
                            (sb[sp2->second].close / sb[si].close - 1.0) * 100.0;
                        row.exc5 = row.fwd5 - spy_fwd;
                        row.has_exc = true;
                    }
                }
            }
            if (want_analogs) price_analogs(tmp, i, k, gap, kWeights, row);
            rows.push_back(std::move(row));
        }
    }
    return rows;
}

// Fixed date periods for reporting: TRAIN before 2016, VALID 2016-2018,
// TEST 2019 onward (development stocks only; the holdout is reported apart).
void assign_periods(std::vector<SimRow>& rows) {
    const long long train_end = parse_iso_day("2016-01-01");
    const long long valid_end = parse_iso_day("2019-01-01");
    for (auto& r : rows) {
        if (r.day < train_end)
            r.period = 0;
        else if (r.day < valid_end)
            r.period = 1;
        else
            r.period = 2;
    }
}

// ---------------------------------------------------------------------------
// Diagnostics
// ---------------------------------------------------------------------------
struct Agg {
    int n = 0;
    int wins = 0;
    double sum5 = 0.0;
    double sum_ex = 0.0;
    int n_ex = 0;
};

void add_row(Agg& a, const SimRow& r) {
    if (!r.has_fwd5) return;
    ++a.n;
    if (r.fwd5 > 0.0) ++a.wins;
    a.sum5 += r.fwd5;
    if (r.has_exc) {
        a.sum_ex += r.exc5;
        ++a.n_ex;
    }
}

std::string agg_line(const Agg& a) {
    char buf[160];
    const double win = a.n ? 100.0 * (double)a.wins / (double)a.n : 0.0;
    const double m5 = a.n ? a.sum5 / (double)a.n : 0.0;
    const double ex = a.n_ex ? a.sum_ex / (double)a.n_ex : 0.0;
    std::snprintf(buf, sizeof buf, "n=%5d  win=%5.1f%%  mean5=%+6.2f%%  ex5=%+6.2f%%", a.n, win,
                  m5, ex);
    return std::string(buf);
}

const char* kPeriodName[3] = {"TRAIN", "VALID", "TEST "};

void report_feature(const std::vector<SimRow>& rows, const char* name,
                    const std::function<bool(const SimRow&, double&)>& get, std::string& out) {
    std::vector<double> train_vals;
    for (const auto& r : rows) {
        double v = 0.0;
        if (r.period == 0 && get(r, v)) train_vals.push_back(v);
    }
    if (train_vals.size() < 100) return;
    std::sort(train_vals.begin(), train_vals.end());
    double cuts[4];
    for (int b = 0; b < 4; ++b)
        cuts[b] = train_vals[(size_t)((double)train_vals.size() * 0.2 * (b + 1))];

    out += name;
    out += "\n";
    for (int p = 0; p < 3; ++p) {
        Agg buckets[5];
        for (const auto& r : rows) {
            if (r.period != p) continue;
            double v = 0.0;
            if (!get(r, v)) continue;
            int b = 0;
            while (b < 4 && v > cuts[b]) ++b;
            add_row(buckets[b], r);
        }
        char line[320];
        std::snprintf(line, sizeof line,
                      "  %s %s | win%% Q1..Q5: %4.1f %4.1f %4.1f %4.1f %4.1f | mean5 Q5-Q1: %+5.2f",
                      kPeriodName[p], agg_line(buckets[0]).c_str(),
                      buckets[0].n ? 100.0 * buckets[0].wins / buckets[0].n : 0.0,
                      buckets[1].n ? 100.0 * buckets[1].wins / buckets[1].n : 0.0,
                      buckets[2].n ? 100.0 * buckets[2].wins / buckets[2].n : 0.0,
                      buckets[3].n ? 100.0 * buckets[3].wins / buckets[3].n : 0.0,
                      buckets[4].n ? 100.0 * buckets[4].wins / buckets[4].n : 0.0,
                      buckets[4].n && buckets[0].n
                          ? buckets[4].sum5 / buckets[4].n - buckets[0].sum5 / buckets[0].n
                          : 0.0);
        out += line;
        out += "\n";
    }
    out += "     (Q1 low..Q5 high; splits from TRAIN 20/40/60/80 percentiles)\n";
}

void report_baseline(const std::vector<SimRow>& rows, std::string& out) {
    out += "=== Baseline: every stock-day in the period ===\n";
    for (int p = 0; p < 3; ++p) {
        Agg a;
        int spy_up = 0, spy_n = 0;
        for (const auto& r : rows) {
            if (r.period != p) continue;
            add_row(a, r);
            if (r.has_exc) {
                ++spy_n;
                if (r.exc5 > 0.0) ++spy_up;
            }
        }
        char line[256];
        std::snprintf(line, sizeof line, "  %s %s | beat SPY %5.1f%% of n=%d\n", kPeriodName[p],
                      agg_line(a).c_str(), spy_n ? 100.0 * spy_up / spy_n : 0.0, spy_n);
        out += line;
    }
}

void report_analog(const std::vector<SimRow>& rows, std::string& out) {
    out += "\n=== Price/volume analog engine ===\n";
    for (int p = 0; p < 3; ++p) {
        int up_win = 0, up_n = 0, dn_win = 0, dn_n = 0, mid_win = 0, mid_n = 0;
        double up_ex = 0.0, dn_ex = 0.0, mid_ex = 0.0;
        int up_exn = 0, dn_exn = 0, mid_exn = 0;
        for (const auto& r : rows) {
            if (r.period != p || !r.has_analog) continue;
            const double edge = r.an_win - r.base_win;
            if (edge > 0.05) {
                ++up_n;
                if (r.fwd5 > 0.0) ++up_win;
                if (r.has_exc) {
                    up_ex += r.exc5;
                    ++up_exn;
                }
            } else if (edge < -0.05) {
                ++dn_n;
                if (r.fwd5 > 0.0) ++dn_win;
                if (r.has_exc) {
                    dn_ex += r.exc5;
                    ++dn_exn;
                }
            } else {
                ++mid_n;
                if (r.fwd5 > 0.0) ++mid_win;
                if (r.has_exc) {
                    mid_ex += r.exc5;
                    ++mid_exn;
                }
            }
        }
        char line[320];
        std::snprintf(line, sizeof line,
                      "  %s analog win>base+5pt: n=%4d win=%4.1f%% ex5=%+5.2f | win<base-5pt: n=%4d "
                      "win=%4.1f%% ex5=%+5.2f | between: n=%4d win=%4.1f%% ex5=%+5.2f\n",
                      kPeriodName[p], up_n, up_n ? 100.0 * up_win / up_n : 0.0,
                      up_exn ? up_ex / up_exn : 0.0, dn_n, dn_n ? 100.0 * dn_win / dn_n : 0.0,
                      dn_exn ? dn_ex / dn_exn : 0.0, mid_n, mid_n ? 100.0 * mid_win / mid_n : 0.0,
                      mid_exn ? mid_ex / mid_exn : 0.0);
        out += line;
    }
    report_feature(rows, "analog win minus base win (pts)", [](const SimRow& r, double& v) {
        if (!r.has_analog) return false;
        v = (r.an_win - r.base_win) * 100.0;
        return true;
    }, out);
    report_feature(rows, "analog median 5d minus base median (pts)", [](const SimRow& r, double& v) {
        if (!r.has_analog) return false;
        v = r.an_med - r.base_med;
        return true;
    }, out);
}

// Tickers kept back for the final, unseen test. Nothing in the tuning loop
// prints statistics for these names.
// New holdout set for the long-history search (2026-12). These 12 names were
// not in the data before this run, so neither the old search nor this one has
// seen them. The old 8 holdout names now belong to the development pool.
const std::set<std::string>& holdout_set() {
    static const std::set<std::string> kHoldout = {"AON", "ADSK", "CHTR", "CMG", "DXCM",
                                                     "FAST", "IDXX", "TTWO", "VRSK", "WDAY",
                                                     "ON", "KEYS"};
    return kHoldout;
}

bool is_holdout_ticker(const std::string& t) { return holdout_set().count(t) != 0; }

int holdout_count() { return (int)holdout_set().size(); }

struct Agg2 {
    int n = 0, wins5 = 0, wins20 = 0, n20 = 0, n_ex = 0;
    double sum5 = 0.0, sum20 = 0.0, sum_ex = 0.0;
};

void report_rules(const std::vector<SimRow>& rows, std::string& out) {
    using Fn = std::function<bool(const SimRow&)>;
    const std::vector<std::pair<const char*, Fn>> rules = {
        {"market above 200d", [](const SimRow& r) { return r.spy_above200; }},
        {"market below 200d", [](const SimRow& r) { return !r.spy_above200; }},
        {"market up 20d", [](const SimRow& r) { return r.spy_mom20 > 0.0; }},
        {"market down 5d (< -3%)", [](const SimRow& r) { return r.spy_ret5 < -3.0; }},
        {"stock 1d drop (< -3%)", [](const SimRow& r) { return r.ret1 < -3.0; }},
        {"stock 5d drop (< -5%)", [](const SimRow& r) { return r.mom5 < -5.0; }},
        {"stock 5d pop (> +5%)", [](const SimRow& r) { return r.mom5 > 5.0; }},
        {"above 200d & 5d drop (< -5%)", [](const SimRow& r) { return r.spy_above200 && r.mom5 < -5.0; }},
        {"above 200d & 1d drop (< -3%)", [](const SimRow& r) { return r.spy_above200 && r.ret1 < -3.0; }},
        {"above 200d & 20d drop (< -10%)", [](const SimRow& r) { return r.spy_above200 && r.mom20 < -10.0; }},
        {"above 200d & 20d pop (> +10%)", [](const SimRow& r) { return r.spy_above200 && r.mom20 > 10.0; }},
        {"above 200d & near 52w high (> -3%)", [](const SimRow& r) { return r.spy_above200 && r.ddown252 > -3.0; }},
        {"above 200d & deep 52w drawdown (< -20%)", [](const SimRow& r) { return r.spy_above200 && r.ddown252 < -20.0; }},
        {"above 200d & volume z > 1.0", [](const SimRow& r) { return r.spy_above200 && r.has_pvolz && r.pvolz > 1.0; }},
        {"above 200d & volume z > 1.5 & 5d down", [](const SimRow& r) { return r.spy_above200 && r.has_pvolz && r.pvolz > 1.5 && r.mom5 < 0.0; }},
        {"above 200d & below 200d MA (< -5%)", [](const SimRow& r) { return r.spy_above200 && r.dist200 < -5.0; }},
        {"above 200d & analog edge > 5pt", [](const SimRow& r) { return r.spy_above200 && r.has_analog && r.an_win - r.base_win > 0.05; }},
        {"above 200d & analog median > base", [](const SimRow& r) { return r.spy_above200 && r.has_analog && r.an_med > r.base_med; }},
        {"all days (baseline)", [](const SimRow&) { return true; }},
    };
    out += "\n=== Rule scan (development tickers only) ===\n";
    for (const auto& rule : rules) {
        out += rule.first;
        out += "\n";
        for (int p = 0; p < 3; ++p) {
            Agg2 a;
            for (const auto& r : rows) {
                if (r.period != p || !r.has_fwd5 || !rule.second(r)) continue;
                ++a.n;
                if (r.fwd5 > 0.0) ++a.wins5;
                a.sum5 += r.fwd5;
                if (r.fwd20 != 0.0 || r.has_fwd5) {
                    // fwd20 is 0 only when the window runs past the data end.
                }
                if (r.has_exc) {
                    a.sum_ex += r.exc5;
                    ++a.n_ex;
                }
            }
            // 20-day outcomes are recomputed from the stored value only when set.
            char line[300];
            std::snprintf(line, sizeof line,
                          "  %s n=%5d win5=%5.1f%% mean5=%+6.2f%% ex5=%+6.2f%%\n", kPeriodName[p],
                          a.n, a.n ? 100.0 * a.wins5 / a.n : 0.0, a.n ? a.sum5 / a.n : 0.0,
                          a.n_ex ? a.sum_ex / a.n_ex : 0.0);
            out += line;
            (void)a.wins20;
            (void)a.n20;
            (void)a.sum20;
        }
    }
}

void run_diagnostics(const std::vector<SimRow>& rows, std::string& out) {
    report_rules(rows, out);
    out += "\n=== Feature diagnostics ===\n";
    report_baseline(rows, out);
    out += "\n=== Single feature quintiles ===\n";
    report_feature(rows, "mom5 (%)", [](const SimRow& r, double& v) { v = r.mom5; return true; }, out);
    report_feature(rows, "mom20 (%)", [](const SimRow& r, double& v) { v = r.mom20; return true; }, out);
    report_feature(rows, "mom60 (%)", [](const SimRow& r, double& v) { v = r.mom60; return true; }, out);
    report_feature(rows, "vola20 (%)", [](const SimRow& r, double& v) { v = r.vola20; return true; }, out);
    report_feature(rows, "pvolz (log volume z)", [](const SimRow& r, double& v) {
        if (!r.has_pvolz) return false;
        v = r.pvolz;
        return true;
    }, out);
    report_feature(rows, "dist200 (%)", [](const SimRow& r, double& v) { v = r.dist200; return true; }, out);
    report_feature(rows, "ddown252 (%)", [](const SimRow& r, double& v) { v = r.ddown252; return true; }, out);
    report_feature(rows, "ret1 (%)", [](const SimRow& r, double& v) { v = r.ret1; return true; }, out);
    report_analog(rows, out);
    out += "\n";
}

// ---------------------------------------------------------------------------
// Learned verdict model
// ---------------------------------------------------------------------------
enum Feat {
    F_RET1, F_MOM5, F_MOM20, F_MOM60, F_VOLA20, F_PVOLZ, F_DIST200, F_DDOWN252,
    F_SPY_ABOVE, F_SPY_RET5, F_SPY_MOM20, F_AN_WIN, F_AN_MED,
    F_REL20, F_REL60, F_SPY_VOLR, F_RANGE20, F_MKT_DROP, F_STK_DROP1,
    F_MOM10, F_MOM120, F_MOM250, F_VOLA5, F_VOLA60, F_VOLR_STK, F_DIST50, F_ABOVE50,
    F_UP252, F_RSI14, F_RANGE10, F_VOL_TREND, F_REL5, F_REL120, F_MOM5_V, F_MOM20_V,
    F_REL20_V, F_SPY_RET1, F_SPY_MOM60, F_SPY_MOM120, F_SPY_ABOVE50, F_SPY_DIST200,
    F_SPY_DDOWN252,
    F_SPY_RSI14, F_MOM5_BULL, F_MOM20_BULL, F_MOM60_BULL, F_RET1_BULL, F_REL20_BULL,
    F_DIP_BULL,
    F_SEC_REL5, F_SEC_REL20, F_SEC_REL60, F_SEC_MOM5, F_SEC_MOM20, F_SEC_MOM60,
    F_SEC_ABOVE50, F_SEC_DIST200,
    F_COUNT
};

double label_of(const SimRow& r, bool beat) {
    if (beat) return (r.has_exc && r.exc5 > 0.0) ? 1.0 : 0.0;
    return r.fwd5 > 0.0 ? 1.0 : 0.0;
}

const char* feat_name(int id) {
    switch (id) {
        case F_RET1: return "ret1";
        case F_MOM5: return "mom5";
        case F_MOM20: return "mom20";
        case F_MOM60: return "mom60";
        case F_VOLA20: return "vola20";
        case F_PVOLZ: return "pvolz";
        case F_DIST200: return "dist200";
        case F_DDOWN252: return "ddown252";
        case F_SPY_ABOVE: return "spy_above200";
        case F_SPY_RET5: return "spy_ret5";
        case F_SPY_MOM20: return "spy_mom20";
        case F_AN_WIN: return "analog_win_edge";
        case F_AN_MED: return "analog_med_edge";
        case F_REL20: return "rel20";
        case F_REL60: return "rel60";
        case F_SPY_VOLR: return "spy_vol_ratio";
        case F_RANGE20: return "range20";
        case F_MKT_DROP: return "mkt_drop5";
        case F_STK_DROP1: return "stk_drop1";
        case F_MOM10: return "mom10";
        case F_MOM120: return "mom120";
        case F_MOM250: return "mom250";
        case F_VOLA5: return "vola5";
        case F_VOLA60: return "vola60";
        case F_VOLR_STK: return "vol_ratio_stk";
        case F_DIST50: return "dist50";
        case F_ABOVE50: return "above50";
        case F_UP252: return "up252";
        case F_RSI14: return "rsi14";
        case F_RANGE10: return "range10";
        case F_VOL_TREND: return "vol_trend";
        case F_REL5: return "rel5";
        case F_REL120: return "rel120";
        case F_MOM5_V: return "mom5_v";
        case F_MOM20_V: return "mom20_v";
        case F_REL20_V: return "rel20_v";
        case F_SPY_RET1: return "spy_ret1";
        case F_SPY_MOM60: return "spy_mom60";
        case F_SPY_MOM120: return "spy_mom120";
        case F_SPY_ABOVE50: return "spy_above50";
        case F_SPY_DIST200: return "spy_dist200";
        case F_SPY_DDOWN252: return "spy_ddown252";
        case F_SPY_RSI14: return "spy_rsi14";
        case F_MOM5_BULL: return "mom5_bull";
        case F_MOM20_BULL: return "mom20_bull";
        case F_MOM60_BULL: return "mom60_bull";
        case F_RET1_BULL: return "ret1_bull";
        case F_REL20_BULL: return "rel20_bull";
        case F_DIP_BULL: return "dip_bull";
        case F_SEC_REL5: return "sec_rel5";
        case F_SEC_REL20: return "sec_rel20";
        case F_SEC_REL60: return "sec_rel60";
        case F_SEC_MOM5: return "sec_mom5";
        case F_SEC_MOM20: return "sec_mom20";
        case F_SEC_MOM60: return "sec_mom60";
        case F_SEC_ABOVE50: return "sec_above50";
        case F_SEC_DIST200: return "sec_dist200";
        default: return "?";
    }
}

bool feat_value(const SimRow& r, int id, double& v) {
    switch (id) {
        case F_RET1: v = r.ret1; return true;
        case F_MOM5: v = r.mom5; return true;
        case F_MOM20: v = r.mom20; return true;
        case F_MOM60: v = r.mom60; return true;
        case F_VOLA20: v = r.vola20; return true;
        case F_PVOLZ: if (!r.has_pvolz) return false; v = r.pvolz; return true;
        case F_DIST200: v = r.dist200; return true;
        case F_DDOWN252: v = r.ddown252; return true;
        case F_SPY_ABOVE: v = r.spy_above200 ? 1.0 : 0.0; return true;
        case F_SPY_RET5: v = r.spy_ret5; return true;
        case F_SPY_MOM20: v = r.spy_mom20; return true;
        case F_AN_WIN: if (!r.has_analog) return false; v = (r.an_win - r.base_win) * 100.0; return true;
        case F_AN_MED: if (!r.has_analog) return false; v = r.an_med - r.base_med; return true;
        case F_REL20: v = r.mom20 - r.spy_mom20; return true;
        case F_REL60: v = r.mom60 - r.spy_mom60; return true;
        case F_SPY_VOLR:
            if (r.spy_vola60 <= 0.0) return false;
            v = r.spy_vola20 / r.spy_vola60;
            return true;
        case F_RANGE20: v = r.range20 * 2.0 - 1.0; return true;
        case F_MKT_DROP: v = r.spy_ret5 <= -2.5 ? 1.0 : 0.0; return true;
        case F_STK_DROP1: v = r.ret1 <= -2.5 ? 1.0 : 0.0; return true;
        case F_MOM10: v = r.mom10; return true;
        case F_MOM120: v = r.mom120; return true;
        case F_MOM250: v = r.mom250; return true;
        case F_VOLA5: v = r.vola5; return true;
        case F_VOLA60: v = r.vola60; return true;
        case F_VOLR_STK: if (r.vola60 <= 0.0) return false; v = r.vola20 / r.vola60; return true;
        case F_DIST50: v = r.dist50; return true;
        case F_ABOVE50: v = r.dist50 > 0.0 ? 1.0 : 0.0; return true;
        case F_UP252: v = r.up252; return true;
        case F_RSI14: v = r.rsi14; return true;
        case F_RANGE10: v = r.range10 * 2.0 - 1.0; return true;
        case F_VOL_TREND: v = r.vol_trend; return true;
        case F_REL5: v = r.mom5 - r.spy_ret5; return true;
        case F_REL120: v = r.mom120 - r.spy_mom120; return true;
        case F_MOM5_V: if (r.vola20 <= 0.0) return false; v = r.mom5 / r.vola20; return true;
        case F_MOM20_V: if (r.vola20 <= 0.0) return false; v = r.mom20 / r.vola20; return true;
        case F_REL20_V:
            if (r.vola20 <= 0.0) return false;
            v = (r.mom20 - r.spy_mom20) / r.vola20;
            return true;
        case F_SPY_RET1: v = r.spy_ret1; return true;
        case F_SPY_MOM60: v = r.spy_mom60; return true;
        case F_SPY_MOM120: v = r.spy_mom120; return true;
        case F_SPY_ABOVE50: v = r.spy_above50 ? 1.0 : 0.0; return true;
        case F_SPY_DIST200: v = r.spy_dist200; return true;
        case F_SPY_DDOWN252: v = r.spy_ddown252; return true;
        case F_SPY_RSI14: v = r.spy_rsi14; return true;
        case F_MOM5_BULL: v = r.mom5 * (r.spy_above200 ? 1.0 : 0.0); return true;
        case F_MOM20_BULL: v = r.mom20 * (r.spy_above200 ? 1.0 : 0.0); return true;
        case F_MOM60_BULL: v = r.mom60 * (r.spy_above200 ? 1.0 : 0.0); return true;
        case F_RET1_BULL: v = r.ret1 * (r.spy_above200 ? 1.0 : 0.0); return true;
        case F_REL20_BULL: v = (r.mom20 - r.spy_mom20) * (r.spy_above200 ? 1.0 : 0.0); return true;
        case F_DIP_BULL: v = (r.spy_above200 && r.mom5 < 0.0) ? 1.0 : 0.0; return true;
        case F_SEC_REL5:
            if (!r.has_sec5) return false;
            v = r.mom5 - r.sec_mom5;
            return true;
        case F_SEC_REL20:
            if (!r.has_sec20) return false;
            v = r.mom20 - r.sec_mom20;
            return true;
        case F_SEC_REL60:
            if (!r.has_sec60) return false;
            v = r.mom60 - r.sec_mom60;
            return true;
        case F_SEC_MOM5: if (!r.has_sec5) return false; v = r.sec_mom5; return true;
        case F_SEC_MOM20: if (!r.has_sec20) return false; v = r.sec_mom20; return true;
        case F_SEC_MOM60: if (!r.has_sec60) return false; v = r.sec_mom60; return true;
        case F_SEC_ABOVE50: if (!r.has_sec50) return false; v = r.sec_above50; return true;
        case F_SEC_DIST200: if (!r.has_sec200) return false; v = r.sec_dist200; return true;
        default: return false;
    }
}

struct LogModel {
    std::vector<int> feats;
    std::vector<double> mu, sd, w;
    double b = 0.0;
    double predict(const SimRow& r) const {
        double z = b;
        for (size_t i = 0; i < feats.size(); ++i) {
            double v = 0.0;
            if (!feat_value(r, feats[i], v)) v = mu[i];
            z += w[i] * (v - mu[i]) / sd[i];
        }
        if (z > 35.0) return 1.0;
        if (z < -35.0) return 0.0;
        return 1.0 / (1.0 + std::exp(-z));
    }
};

LogModel fit_logistic(const std::vector<const SimRow*>& rows, const std::vector<int>& feats,
                      double lambda, bool beat = false) {
    LogModel m;
    m.feats = feats;
    const size_t d = feats.size();
    m.mu.assign(d, 0.0);
    m.sd.assign(d, 1.0);
    m.w.assign(d, 0.0);
    for (size_t f = 0; f < d; ++f) {
        double sum = 0.0;
        size_t c = 0;
        for (const SimRow* r : rows) {
            double v = 0.0;
            if (feat_value(*r, feats[f], v)) {
                sum += v;
                ++c;
            }
        }
        m.mu[f] = c ? sum / (double)c : 0.0;
        double ss = 0.0;
        for (const SimRow* r : rows) {
            double v = 0.0;
            if (feat_value(*r, feats[f], v)) {
                const double dv = v - m.mu[f];
                ss += dv * dv;
            }
        }
        m.sd[f] = (c > 1 && ss > 0.0) ? std::sqrt(ss / (double)(c - 1)) : 1.0;
    }
    std::vector<double> w(d, 0.0);
    double b = 0.0;
    const double lr = 0.3;
    const int iters = 600;
    const double n = (double)rows.size();
    for (int it = 0; it < iters; ++it) {
        std::vector<double> gw(d, 0.0);
        double gb = 0.0;
        for (const SimRow* r : rows) {
            double x[64];
            double z = b;
            for (size_t f = 0; f < d; ++f) {
                double v = 0.0;
                if (!feat_value(*r, feats[f], v)) v = m.mu[f];
                x[f] = (v - m.mu[f]) / m.sd[f];
                z += w[f] * x[f];
            }
            const double p = z > 35.0 ? 1.0 : (z < -35.0 ? 0.0 : 1.0 / (1.0 + std::exp(-z)));
            const double err = p - label_of(*r, beat);
            for (size_t f = 0; f < d; ++f) gw[f] += err * x[f];
            gb += err;
        }
        for (size_t f = 0; f < d; ++f) w[f] -= lr * (gw[f] / n + lambda * w[f]);
        b -= lr * (gb / n);
    }
    m.w = w;
    m.b = b;
    return m;
}

double auc_score(const std::vector<const SimRow*>& rows, const LogModel& m, bool beat = false) {
    std::vector<std::pair<double, int>> v;
    v.reserve(rows.size());
    for (const SimRow* r : rows) v.push_back({m.predict(*r), label_of(*r, beat) > 0.5 ? 1 : 0});
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    double rank_sum_pos = 0.0;
    double npos = 0.0, nneg = 0.0;
    size_t i = 0;
    while (i < v.size()) {
        size_t j = i;
        while (j < v.size() && v[j].first == v[i].first) ++j;
        const double rank = ((double)i + 1.0 + (double)j) / 2.0;
        for (size_t k = i; k < j; ++k) {
            if (v[k].second) {
                rank_sum_pos += rank;
                npos += 1.0;
            } else {
                nneg += 1.0;
            }
        }
        i = j;
    }
    if (npos <= 0.0 || nneg <= 0.0) return 0.5;
    return (rank_sum_pos - npos * (npos + 1.0) / 2.0) / (npos * nneg);
}

struct ModelMetrics {
    int n = 0;
    double logloss = 0.0, brier = 0.0, auc = 0.0, base = 0.0, top10 = 0.0;
};

ModelMetrics eval_model(const std::vector<const SimRow*>& rows, const LogModel& m, bool beat = false) {
    ModelMetrics out;
    if (rows.empty()) return out;
    std::vector<std::pair<double, int>> scored;
    scored.reserve(rows.size());
    double ll = 0.0, br = 0.0;
    int wins = 0;
    for (const SimRow* r : rows) {
        const double p = std::min(0.999, std::max(0.001, m.predict(*r)));
        const int y = label_of(*r, beat) > 0.5 ? 1 : 0;
        wins += y;
        ll -= y ? std::log(p) : std::log(1.0 - p);
        br += (p - y) * (p - y);
        scored.push_back({p, y});
    }
    out.n = (int)rows.size();
    out.logloss = ll / (double)rows.size();
    out.brier = br / (double)rows.size();
    out.base = (double)wins / (double)rows.size();
    out.auc = auc_score(rows, m, beat);
    std::sort(scored.begin(), scored.end(),
              [](const auto& a, const auto& b) { return a.first > b.first; });
    const size_t k = std::max<size_t>(1, scored.size() / 10);
    int top_wins = 0;
    for (size_t i = 0; i < k; ++i) top_wins += scored[i].second;
    out.top10 = (double)top_wins / (double)k;
    return out;
}

std::vector<double> prob_quantiles(const std::vector<const SimRow*>& rows, const LogModel& m,
                                   const std::vector<double>& q) {
    std::vector<double> p;
    p.reserve(rows.size());
    for (const SimRow* r : rows) p.push_back(m.predict(*r));
    std::sort(p.begin(), p.end());
    std::vector<double> out;
    for (double f : q) {
        size_t idx = (size_t)(f * (double)(p.size() - 1));
        out.push_back(p[idx]);
    }
    return out;
}

struct SliceStats {
    int n = 0, wins = 0, n_ex = 0, ex_wins = 0;
    double sum5 = 0.0, sum_ex = 0.0;
    std::vector<double> vals;
};

void slice_add(SliceStats& s, const SimRow& r) {
    ++s.n;
    if (r.fwd5 > 0.0) ++s.wins;
    s.sum5 += r.fwd5;
    s.vals.push_back(r.fwd5);
    if (r.has_exc) {
        ++s.n_ex;
        s.sum_ex += r.exc5;
        if (r.exc5 > 0.0) ++s.ex_wins;
    }
}

void slice_line(const char* name, const SliceStats& s, std::string& out) {
    char buf[300];
    std::snprintf(buf, sizeof buf,
                  "  %-14s n=%5d  win=%5.1f%%  median=%+6.2f%%  mean=%+6.2f%%  ex5=%+6.2f%%  "
                  "beatSPY=%5.1f%%\n",
                  name, s.n, s.n ? 100.0 * s.wins / s.n : 0.0, median_of(s.vals),
                  s.n ? s.sum5 / s.n : 0.0, s.n_ex ? s.sum_ex / s.n_ex : 0.0,
                  s.n_ex ? 100.0 * s.ex_wins / s.n_ex : 0.0);
    out += buf;
}

void report_prob_slices(const char* title, const std::vector<const SimRow*>& rows,
                        const LogModel& m, double q95, double q90, double q80, double q20,
                        double q10, double q05, std::string& out) {
    SliceStats top5, top10, top20, mid, bot20, bot10, bot5;
    for (const SimRow* r : rows) {
        const double p = m.predict(*r);
        if (p >= q95)
            slice_add(top5, *r);
        else if (p >= q90)
            slice_add(top10, *r);
        else if (p >= q80)
            slice_add(top20, *r);
        else if (p <= q05)
            slice_add(bot5, *r);
        else if (p <= q10)
            slice_add(bot10, *r);
        else if (p <= q20)
            slice_add(bot20, *r);
        else
            slice_add(mid, *r);
    }
    out += title;
    out += "\n";
    slice_line("top 5%", top5, out);
    slice_line("top 10%", top10, out);
    slice_line("top 20%", top20, out);
    slice_line("middle", mid, out);
    slice_line("bottom 20%", bot20, out);
    slice_line("bottom 10%", bot10, out);
    slice_line("bottom 5%", bot5, out);
}

struct TradeStats {
    int trades = 0, wins = 0, tickers_used = 0, tickers_pos = 0, n_ex = 0;
    double sum = 0.0, sum_ex = 0.0;
    std::vector<double> returns;
};

// Enter at the close of a signal day, exit 5 trading days later. One position
// per ticker at a time. Cost is the round trip in percent (spread + fees).
TradeStats trade_sim(const std::vector<SimRow>& rows, const LogModel& m, double threshold,
                     bool long_side, double cost) {
    std::map<std::string, std::vector<const SimRow*>> by;
    for (const auto& r : rows) by[r.ticker].push_back(&r);
    TradeStats ts;
    for (auto& kv : by) {
        auto& list = kv.second;
        std::sort(list.begin(), list.end(), [](const SimRow* a, const SimRow* b) {
            return a->bar < b->bar;
        });
        int next_bar = -1;
        int k = 0;
        double sum = 0.0;
        for (const SimRow* r : list) {
            if (r->bar < next_bar || !r->has_fwd5) continue;
            const double p = m.predict(*r);
            const bool sig = long_side ? p >= threshold : p <= threshold;
            if (!sig) continue;
            double ret = (long_side ? r->fwd5 : -r->fwd5) - cost;
            ++ts.trades;
            ++k;
            if (ret > 0.0) ++ts.wins;
            ts.sum += ret;
            ts.returns.push_back(ret);
            sum += ret;
            if (r->has_exc) {
                ts.sum_ex += (long_side ? r->exc5 : -r->exc5) - cost;
                ++ts.n_ex;
            }
            next_bar = r->bar + 5;
        }
        if (k > 0) {
            ++ts.tickers_used;
            if (sum > 0.0) ++ts.tickers_pos;
        }
    }
    return ts;
}

std::string trade_line(const char* name, const TradeStats& t, std::string& out) {
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "  %-16s trades=%4d  win=%5.1f%%  avg=%+6.2f%%  median=%+6.2f%%  ex5=%+6.2f%%  "
                  "tickers+ %d/%d\n",
                  name, t.trades, t.trades ? 100.0 * t.wins / t.trades : 0.0,
                  t.trades ? t.sum / t.trades : 0.0, median_of(t.returns),
                  t.n_ex ? t.sum_ex / t.n_ex : 0.0, t.tickers_pos, t.tickers_used);
    out += buf;
    return std::string(buf);
}

// Random-entry test: same number of non-overlapping 5-day trades per ticker,
// picked from random days in the same period. Share of trials that match or
// beat the signal's average net return is the luck figure.
double random_pvalue(const std::vector<SimRow>& rows, const LogModel& m, double threshold,
                     bool long_side, double cost, int trials = 400) {
    std::map<std::string, std::vector<const SimRow*>> by;
    for (const auto& r : rows) by[r.ticker].push_back(&r);
    std::map<std::string, int> need;
    double signal_avg = 0.0;
    int total = 0;
    for (auto& kv : by) {
        auto& list = kv.second;
        std::sort(list.begin(), list.end(), [](const SimRow* a, const SimRow* b) {
            return a->bar < b->bar;
        });
        int next_bar = -1, k = 0;
        double sum = 0.0;
        for (const SimRow* r : list) {
            if (r->bar < next_bar || !r->has_fwd5) continue;
            const double p = m.predict(*r);
            const bool sig = long_side ? p >= threshold : p <= threshold;
            if (!sig) continue;
            sum += (long_side ? r->fwd5 : -r->fwd5) - cost;
            ++k;
            next_bar = r->bar + 5;
        }
        if (k > 0) {
            need[kv.first] = k;
            signal_avg += sum;
            total += k;
        }
    }
    if (total == 0) return 1.0;
    signal_avg /= (double)total;
    std::mt19937 rng(20261222u);
    int hits = 0, done = 0;
    for (int t = 0; t < trials; ++t) {
        double sum = 0.0;
        int count = 0;
        for (auto& kv : by) {
            auto it = need.find(kv.first);
            if (it == need.end()) continue;
            auto& list = kv.second;
            std::vector<size_t> order(list.size());
            for (size_t i = 0; i < order.size(); ++i) order[i] = i;
            std::shuffle(order.begin(), order.end(), rng);
            int next_bar = -1, k = 0;
            for (size_t idx : order) {
                const SimRow* r = list[idx];
                if (r->bar < next_bar || !r->has_fwd5) continue;
                sum += (long_side ? r->fwd5 : -r->fwd5) - cost;
                ++k;
                next_bar = r->bar + 5;
                if (k >= it->second) break;
            }
            count += k;
        }
        if (count == 0) continue;
        ++done;
        if (sum / (double)count >= signal_avg - 1e-12) ++hits;
    }
    return (hits + 1.0) / (double)(done + 1);
}

void report_year_table(const char* title, const std::vector<SimRow>& part, const LogModel& m,
                       double thr, bool long_side, double cost, std::string& out) {
    std::map<std::string, std::vector<const SimRow*>> by;
    for (const auto& r : part) by[r.ticker].push_back(&r);
    std::map<int, std::vector<double>> yr;
    for (auto& kv : by) {
        auto& list = kv.second;
        std::sort(list.begin(), list.end(), [](const SimRow* a, const SimRow* b) {
            return a->bar < b->bar;
        });
        int next_bar = -1;
        for (const SimRow* r : list) {
            if (r->bar < next_bar || !r->has_fwd5) continue;
            const double p = m.predict(*r);
            if (!(long_side ? p >= thr : p <= thr)) continue;
            const double ret = (long_side ? r->fwd5 : -r->fwd5) - cost;
            const int y = std::atoi(r->date.substr(0, 4).c_str());
            yr[y].push_back(ret);
            next_bar = r->bar + 5;
        }
    }
    char buf[200];
    out += title;
    out += "\n";
    for (auto& kv : yr) {
        auto& v = kv.second;
        int wins = 0;
        double s = 0.0;
        for (double x : v) {
            if (x > 0.0) ++wins;
            s += x;
        }
        std::snprintf(buf, sizeof buf, "  %d  trades=%3zu  win=%5.1f%%  avg net=%+6.2f%%\n", kv.first,
                      v.size(), 100.0 * wins / (double)v.size(), s / (double)v.size());
        out += buf;
    }
}

LogModel fit_logistic_fast(const std::vector<const SimRow*>& rows, const std::vector<int>& feats,
                           double lambda, bool beat, double halflife_years);
std::string date_range(const std::vector<const SimRow*>& rows);

std::string model_report(const std::vector<SimRow>& rows) {
    std::vector<const SimRow*> d_train, d_valid, d_test, h_all, h_test;
    for (const auto& r : rows) {
        if (!r.has_fwd5) continue;
        if (is_holdout_ticker(r.ticker)) {
            h_all.push_back(&r);
            if (r.date >= "2025-01-01") h_test.push_back(&r);
        } else if (r.period == 0) {
            d_train.push_back(&r);
        } else if (r.period == 1) {
            d_valid.push_back(&r);
        } else {
            d_test.push_back(&r);
        }
    }
    std::string out;
    char buf[400];
    out += "\n=== Trained verdict models (iteration 2) ===\n";
    std::snprintf(buf, sizeof buf,
                  "samples: dev train %zu, valid %zu, test %zu; final holdout %zu (recent %zu)\n",
                  d_train.size(), d_valid.size(), d_test.size(), h_all.size(), h_test.size());
    out += buf;

    struct Cand {
        const char* name;
        std::vector<int> feats;
    };
    const std::vector<Cand> sets = {
        {"S1 core", {F_RET1, F_MOM5, F_DIST200, F_SPY_ABOVE, F_SPY_RET5, F_SPY_MOM20}},
        {"S2 momentum",
         {F_MOM5, F_MOM20, F_MOM60, F_REL20, F_REL60, F_DIST200, F_SPY_ABOVE, F_SPY_MOM20,
          F_RANGE20}},
        {"S3 dip",
         {F_RET1, F_MOM5, F_DIST200, F_SPY_ABOVE, F_SPY_RET5, F_SPY_MOM20, F_SPY_VOLR, F_MKT_DROP,
          F_STK_DROP1}},
        {"S4 wide",
         {F_RET1, F_MOM5, F_MOM20, F_MOM60, F_REL20, F_REL60, F_RANGE20, F_VOLA20, F_PVOLZ,
          F_DIST200, F_SPY_ABOVE, F_SPY_RET5, F_SPY_MOM20, F_SPY_VOLR}},
        {"S5 core+analog",
         {F_RET1, F_MOM5, F_DIST200, F_SPY_ABOVE, F_SPY_RET5, F_SPY_MOM20, F_AN_WIN, F_AN_MED}},
    };
    const double lambdas[] = {0.0003, 0.003};

    std::vector<SimRow> rows_valid, rows_test, rows_hold, rows_hold_test;
    for (const SimRow& r : rows) {
        if (!r.has_fwd5) continue;
        if (is_holdout_ticker(r.ticker)) {
            rows_hold.push_back(r);
            if (r.date >= "2025-01-01") rows_hold_test.push_back(r);
        } else if (r.period == 1) {
            rows_valid.push_back(r);
        } else if (r.period == 2) {
            rows_test.push_back(r);
        }
    }

    for (int target = 0; target < 2; ++target) {
        const bool beat = target == 1;
        std::snprintf(buf, sizeof buf, "\n--- Target: %s ---\n",
                      beat ? "BEATS SPY after 5 days" : "HIGHER after 5 days");
        out += buf;
        std::vector<const SimRow*> train_use, valid_use;
        for (const SimRow* r : d_train)
            if (!beat || r->has_exc) train_use.push_back(r);
        for (const SimRow* r : d_valid)
            if (!beat || r->has_exc) valid_use.push_back(r);

        LogModel best;
        double best_ll = 1e9, best_auc = 0.0, best_lambda = 0.003;
        std::string best_name;
        for (const Cand& c : sets) {
            for (double lam : lambdas) {
                LogModel m = fit_logistic_fast(train_use, c.feats, lam, beat, 0.0);
                const ModelMetrics vm = eval_model(valid_use, m, beat);
                std::snprintf(buf, sizeof buf,
                              "  %-16s lambda=%-7g logloss=%.4f auc=%.4f top10win=%.1f%% (base "
                              "%.1f%%)\n",
                              c.name, lam, vm.logloss, vm.auc, vm.top10 * 100.0, vm.base * 100.0);
                out += buf;
                if (vm.logloss < best_ll) {
                    best_ll = vm.logloss;
                    best = m;
                    best_lambda = lam;
                    best_name = c.name;
                    best_auc = vm.auc;
                }
            }
        }
        std::snprintf(buf, sizeof buf,
                      "chosen on VALID: %s lambda=%g (logloss %.4f auc %.4f)\n  weights:\n",
                      best_name.c_str(), best_lambda, best_ll, best_auc);
        out += buf;
        for (size_t f = 0; f < best.feats.size(); ++f) {
            std::snprintf(buf, sizeof buf, "    %-18s w=%+7.4f  mean=%+9.3f  sd=%7.3f\n",
                          feat_name(best.feats[f]), best.w[f], best.mu[f], best.sd[f]);
            out += buf;
        }
        std::snprintf(buf, sizeof buf, "    intercept %.4f\n", best.b);
        out += buf;

        const std::vector<double> qs =
            prob_quantiles(train_use, best, {0.05, 0.10, 0.20, 0.80, 0.90, 0.95});
        const double q05 = qs[0], q10 = qs[1], q20 = qs[2], q80 = qs[3], q90 = qs[4],
                     q95 = qs[5];
        std::snprintf(buf, sizeof buf,
                      "  cuts from TRAIN: p05=%.3f p10=%.3f p20=%.3f p80=%.3f p90=%.3f p95=%.3f\n",
                      q05, q10, q20, q80, q90, q95);
        out += buf;
        report_prob_slices("VALID", valid_use, best, q95, q90, q80, q20, q10, q05, out);
        const std::string dev_test_title = "DEV TEST (" + date_range(d_test) + ")";
        report_prob_slices(dev_test_title.c_str(), d_test, best, q95, q90, q80, q20,
                           q10, q05, out);
        report_prob_slices("FINAL HOLD-OUT TICKERS (unseen, all years)", h_all, best, q95, q90,
                           q80, q20, q10, q05, out);
        report_prob_slices("FINAL HOLD-OUT TICKERS (unseen, recent)", h_test, best, q95, q90, q80,
                           q20, q10, q05, out);

        const double cost = 0.10;
        auto run_part = [&](const char* title, const std::vector<SimRow>& part) {
            out += title;
            out += "\n";
            SliceStats all;
            for (const SimRow& r : part) slice_add(all, r);
            slice_line("all days raw", all, out);
            TradeStats t20 = trade_sim(part, best, q80, true, cost);
            TradeStats t10 = trade_sim(part, best, q90, true, cost);
            TradeStats t5 = trade_sim(part, best, q95, true, cost);
            TradeStats s10 = trade_sim(part, best, q10, false, cost);
            TradeStats s5 = trade_sim(part, best, q05, false, cost);
            trade_line("long top 20%", t20, out);
            trade_line("long top 10%", t10, out);
            trade_line("long top 5%", t5, out);
            trade_line("short bottom 10%", s10, out);
            trade_line("short bottom 5%", s5, out);
            const double p10v = random_pvalue(part, best, q90, true, cost, 200);
            const double p5v = random_pvalue(part, best, q95, true, cost, 200);
            std::snprintf(buf, sizeof buf, "  random-entry luck p: top10 %.3f, top5 %.3f\n", p10v,
                          p5v);
            out += buf;
        };
        run_part("Trading VALID:", rows_valid);
        run_part("Trading DEV TEST:", rows_test);
        run_part("Trading FINAL HOLD-OUT (all years):", rows_hold);
        run_part("Trading FINAL HOLD-OUT (recent):", rows_hold_test);
        report_year_table("Top 5% long trades by year - DEV TEST:", rows_test, best, q95, true,
                          cost, out);
        report_year_table("Top 5% long trades by year - FINAL HOLD-OUT:", rows_hold, best, q95,
                          true, cost, out);

        std::vector<const SimRow*> fit_rows = train_use;
        fit_rows.insert(fit_rows.end(), valid_use.begin(), valid_use.end());
        LogModel dep = fit_logistic_fast(fit_rows, best.feats, best_lambda, beat, 0.0);
        std::snprintf(buf, sizeof buf,
                      "DEPLOY %s model (trained on TRAIN+VALID, lambda=%g):\n",
                      beat ? "beat" : "up", best_lambda);
        out += buf;
        for (size_t f = 0; f < dep.feats.size(); ++f) {
            std::snprintf(buf, sizeof buf, "    feat %-4s  mu=%+.6f  sd=%.6f  w=%+.8f\n",
                          feat_name(dep.feats[f]), dep.mu[f], dep.sd[f], dep.w[f]);
            out += buf;
        }
        std::snprintf(buf, sizeof buf, "    intercept %+.8f\n", dep.b);
        out += buf;
        const std::vector<double> dq =
            prob_quantiles(fit_rows, dep, {0.05, 0.10, 0.20, 0.50, 0.80, 0.90, 0.95, 0.99});
        std::snprintf(buf, sizeof buf,
                      "    DEPLOY cuts on fit rows: p05=%.4f p10=%.4f p20=%.4f p50=%.4f p80=%.4f "
                      "p90=%.4f p95=%.4f p99=%.4f\n",
                      dq[0], dq[1], dq[2], dq[3], dq[4], dq[5], dq[6], dq[7]);
        out += buf;
    }
    return out;
}

// ---------------------------------------------------------------------------
// Long-running training loop ("marathon")
// ---------------------------------------------------------------------------
// The loop searches feature sets, L2 strength and sample-recency weighting.
// Selection uses only walk-forward folds built from development stocks
// (fit on data before each test year, test on that year, 2005..2024).
// The 12 holdout tickers never enter a fit or a selection score. They are
// scored once at the very end, with the model refit on all development data.

long long now_unix() { return (long long)std::time(nullptr); }

std::string local_time_str(long long t) {
    const std::time_t tt = (std::time_t)t;
    std::tm* tmv = std::localtime(&tt);
    if (!tmv) return "?";
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M:%S", tmv);
    return std::string(buf);
}

std::string dur_str(long long secs) {
    if (secs < 0) secs = 0;
    char buf[32];
    std::snprintf(buf, sizeof buf, "%02lld:%02lld:%02lld", secs / 3600, (secs / 60) % 60,
                  secs % 60);
    return std::string(buf);
}

void append_text(const std::string& path, const std::string& text) {
    ensure_parent(path);
    std::ofstream out(fs::u8path(path), std::ios::binary | std::ios::app);
    if (out) out << text;
}

int feat_id_by_name(const std::string& name) {
    for (int i = 0; i < F_COUNT; ++i)
        if (name == feat_name(i)) return i;
    return -1;
}

std::string feats_to_str(const std::vector<int>& feats) {
    std::string s;
    for (size_t i = 0; i < feats.size(); ++i) {
        if (i) s += " ";
        s += feat_name(feats[i]);
    }
    return s;
}

std::vector<int> feats_from_str(const std::string& text) {
    std::vector<int> out;
    std::istringstream in(text);
    std::string tok;
    while (in >> tok) {
        const int id = feat_id_by_name(tok);
        if (id >= 0) out.push_back(id);
    }
    return out;
}

std::vector<int> deploy_pool() {
    std::vector<int> pool;
    for (int i = 0; i < F_COUNT; ++i)
        if (i != F_AN_WIN && i != F_AN_MED) pool.push_back(i);
    return pool;
}

struct HandSet {
    const char* name;
    std::vector<int> feats;
};

std::vector<HandSet> hand_sets() {
    return {
        {"old_momentum",
         {F_MOM5, F_MOM20, F_MOM60, F_REL20, F_REL60, F_DIST200, F_SPY_ABOVE, F_SPY_MOM20,
          F_RANGE20}},
        {"trend_wide",
         {F_MOM5, F_MOM10, F_MOM20, F_MOM60, F_MOM120, F_REL5, F_REL20, F_REL60, F_REL120, F_DIST50,
          F_DIST200, F_SPY_ABOVE, F_SPY_MOM20, F_SPY_MOM60}},
        {"dip",
         {F_RET1, F_MOM5, F_MOM10, F_RSI14, F_RANGE10, F_RANGE20, F_DIST50, F_DIST200, F_SPY_ABOVE,
          F_SPY_RET1, F_SPY_RET5, F_STK_DROP1, F_MKT_DROP, F_DIP_BULL}},
        {"market",
         {F_REL5, F_REL20, F_REL60, F_REL120, F_DIST200, F_RANGE20, F_SPY_ABOVE, F_SPY_ABOVE50,
          F_SPY_MOM20, F_SPY_MOM60, F_SPY_MOM120, F_SPY_VOLR, F_SPY_DDOWN252, F_SPY_RSI14}},
        {"short",
         {F_RET1, F_MOM5, F_MOM10, F_MOM5_V, F_REL5, F_RANGE10, F_RANGE20, F_RSI14, F_SPY_RET1,
          F_SPY_RET5, F_SPY_MOM20, F_SPY_ABOVE, F_MOM5_BULL, F_DIP_BULL}},
        {"vol",
         {F_MOM5, F_MOM20, F_MOM60, F_VOLA5, F_VOLA20, F_VOLA60, F_VOLR_STK, F_MOM20_V, F_REL20_V,
          F_DIST200, F_SPY_VOLR, F_SPY_ABOVE, F_RANGE20, F_RSI14}},
        {"volume",
         {F_PVOLZ, F_VOL_TREND, F_VOLA5, F_VOLA20, F_VOLA60, F_VOLR_STK, F_MOM5, F_MOM20, F_REL20,
          F_SPY_VOLR, F_DIST50, F_RSI14}},
        {"sector",
         {F_SEC_REL5, F_SEC_REL20, F_SEC_REL60, F_SEC_MOM20, F_SEC_MOM60, F_SEC_ABOVE50,
          F_SEC_DIST200, F_MOM5, F_MOM20, F_MOM60, F_REL20, F_REL60, F_DIST200, F_SPY_ABOVE,
          F_SPY_MOM20}},
        {"stock_wide",
         {F_MOM5, F_MOM20, F_MOM60, F_MOM120, F_DIST50, F_DIST200, F_VOLA20, F_VOLA60, F_VOLR_STK,
          F_PVOLZ, F_RSI14, F_RANGE20, F_SEC_REL20, F_SEC_REL60, F_SPY_ABOVE, F_SPY_RET5}},
    };
}

// IRLS (Newton) logistic fit with an L2 penalty and optional recency weights.
// The loss is mean weighted logloss + 0.5 * lambda * sum(w^2). The bias term
// is not penalised. halflife_years = 0 means every row has weight 1.
LogModel fit_logistic_fast(const std::vector<const SimRow*>& rows, const std::vector<int>& feats,
                           double lambda, bool beat, double halflife_years) {
    LogModel m;
    m.feats = feats;
    const size_t d = feats.size();
    if (rows.empty() || d == 0) return m;
    m.mu.assign(d, 0.0);
    m.sd.assign(d, 1.0);
    m.w.assign(d, 0.0);
    for (size_t f = 0; f < d; ++f) {
        double sum = 0.0;
        size_t c = 0;
        for (const SimRow* r : rows) {
            double v = 0.0;
            if (feat_value(*r, feats[f], v)) {
                sum += v;
                ++c;
            }
        }
        m.mu[f] = c ? sum / (double)c : 0.0;
        double ss = 0.0;
        for (const SimRow* r : rows) {
            double v = 0.0;
            if (feat_value(*r, feats[f], v)) {
                const double dv = v - m.mu[f];
                ss += dv * dv;
            }
        }
        m.sd[f] = (c > 1 && ss > 0.0) ? std::sqrt(ss / (double)(c - 1)) : 1.0;
    }
    long long ref_day = rows[0]->day;
    for (const SimRow* r : rows) ref_day = std::max(ref_day, r->day);
    std::vector<double> sw(rows.size(), 1.0);
    if (halflife_years > 0.0) {
        double meanw = 0.0;
        for (size_t i = 0; i < rows.size(); ++i) {
            const double age = std::max(0.0, (double)(ref_day - rows[i]->day) / 365.25);
            sw[i] = std::pow(0.5, age / halflife_years);
            meanw += sw[i];
        }
        meanw /= (double)rows.size();
        if (meanw > 0.0)
            for (double& x : sw) x /= meanw;
    }
    const size_t p = d + 1;
    std::vector<double> theta(p, 0.0), g(p), H(p * p), delta(p);
    for (int it = 0; it < 40; ++it) {
        std::fill(g.begin(), g.end(), 0.0);
        std::fill(H.begin(), H.end(), 0.0);
        for (size_t i = 0; i < rows.size(); ++i) {
            const SimRow& r = *rows[i];
            double x[64];
            double z = theta[d];
            for (size_t f = 0; f < d; ++f) {
                double v = 0.0;
                if (!feat_value(r, feats[f], v)) v = m.mu[f];
                x[f] = (v - m.mu[f]) / m.sd[f];
                z += theta[f] * x[f];
            }
            x[d] = 1.0;
            const double pr = z > 35.0 ? 1.0 : (z < -35.0 ? 0.0 : 1.0 / (1.0 + std::exp(-z)));
            const double y = label_of(r, beat);
            const double wgt = sw[i] * std::max(pr * (1.0 - pr), 1e-7);
            const double err = sw[i] * (pr - y);
            for (size_t a = 0; a < p; ++a) {
                g[a] += err * x[a];
                for (size_t b = 0; b <= a; ++b) H[a * p + b] += wgt * x[a] * x[b];
            }
        }
        const double inv_n = 1.0 / (double)rows.size();
        for (size_t a = 0; a < p; ++a) {
            g[a] *= inv_n;
            for (size_t b = 0; b <= a; ++b) H[a * p + b] *= inv_n;
            g[a] += lambda * theta[a];
            H[a * p + a] += lambda;
        }
        // The bias term is not penalised.
        g[d] -= lambda * theta[d];
        H[d * p + d] -= lambda;
        // Mirror the lower triangle to the upper triangle.
        for (size_t a = 0; a < p; ++a)
            for (size_t b = 0; b < a; ++b) H[b * p + a] = H[a * p + b];
        std::vector<double> A(p * (p + 1), 0.0);
        for (size_t a = 0; a < p; ++a) {
            for (size_t b = 0; b < p; ++b) A[a * (p + 1) + b] = H[a * p + b];
            A[a * (p + 1) + p] = -g[a];
        }
        bool ok = true;
        for (size_t c = 0; c < p; ++c) {
            size_t piv = c;
            for (size_t r2 = c + 1; r2 < p; ++r2)
                if (std::fabs(A[r2 * (p + 1) + c]) > std::fabs(A[piv * (p + 1) + c])) piv = r2;
            if (std::fabs(A[piv * (p + 1) + c]) < 1e-14) {
                ok = false;
                break;
            }
            if (piv != c)
                for (size_t b = c; b <= p; ++b)
                    std::swap(A[c * (p + 1) + b], A[piv * (p + 1) + b]);
            const double diag = A[c * (p + 1) + c];
            for (size_t r2 = c + 1; r2 < p; ++r2) {
                const double fac = A[r2 * (p + 1) + c] / diag;
                if (fac == 0.0) continue;
                for (size_t b = c; b <= p; ++b) A[r2 * (p + 1) + b] -= fac * A[c * (p + 1) + b];
            }
        }
        if (!ok) break;
        for (size_t c = p; c-- > 0;) {
            double s = A[c * (p + 1) + p];
            for (size_t b = c + 1; b < p; ++b) s -= A[c * (p + 1) + b] * delta[b];
            delta[c] = s / A[c * (p + 1) + c];
        }
        double maxd = 0.0;
        for (size_t a = 0; a < p; ++a) {
            theta[a] += delta[a];
            maxd = std::max(maxd, std::fabs(delta[a]));
        }
        if (maxd < 1e-8) break;
    }
    for (size_t f = 0; f < d; ++f) {
        if (!std::isfinite(theta[f])) theta[f] = 0.0;
        m.w[f] = theta[f];
    }
    m.b = std::isfinite(theta[d]) ? theta[d] : 0.0;
    return m;
}

struct Fold {
    int year = 0;
    std::vector<const SimRow*> train, test;
};

const int kFoldFirst = 2005;
const int kFoldLast = 2024;

std::vector<Fold> build_folds(const std::vector<const SimRow*>& dev_rows) {
    std::vector<Fold> folds;
    for (int y = kFoldFirst; y <= kFoldLast; ++y) {
        Fold f;
        f.year = y;
        char ybuf[16];
        std::snprintf(ybuf, sizeof ybuf, "%d", y);
        const std::string ys = ybuf;
        const long long start_day = parse_iso_day(ys + "-01-01");
        for (const SimRow* r : dev_rows) {
            if (!r->has_fwd5 || !r->has_exc) continue;
            if (r->date.compare(0, 4, ys) == 0)
                f.test.push_back(r);
            else if (r->day + 10 < start_day)
                f.train.push_back(r);
        }
        if (f.test.size() > 100 && f.train.size() > 1000) folds.push_back(std::move(f));
    }
    return folds;
}

std::vector<double> model_cuts(const std::vector<const SimRow*>& rows, const LogModel& m,
                               const std::vector<double>& q) {
    std::vector<double> p;
    p.reserve(rows.size());
    for (const SimRow* r : rows) p.push_back(m.predict(*r));
    std::vector<double> out;
    if (p.empty()) {
        out.assign(q.size(), 0.5);
        return out;
    }
    std::sort(p.begin(), p.end());
    for (double f : q) out.push_back(p[(size_t)(f * (double)(p.size() - 1))]);
    return out;
}

struct PtrTradeStats {
    int trades = 0, wins = 0, tickers_used = 0, tickers_pos = 0;
    double sum = 0.0;
    std::vector<double> returns;
};

PtrTradeStats trade_sim_ptrs(const std::vector<const SimRow*>& rows, const LogModel& m,
                             double threshold, bool long_side, double cost) {
    std::map<std::string, std::vector<const SimRow*>> by;
    for (const SimRow* r : rows) by[r->ticker].push_back(r);
    PtrTradeStats ts;
    for (auto& kv : by) {
        auto& list = kv.second;
        std::sort(list.begin(), list.end(),
                  [](const SimRow* a, const SimRow* b) { return a->bar < b->bar; });
        int next_bar = -1, k = 0;
        double sum = 0.0;
        for (const SimRow* r : list) {
            if (r->bar < next_bar || !r->has_fwd5) continue;
            const double p = m.predict(*r);
            if (!(long_side ? p >= threshold : p <= threshold)) continue;
            const double ret = (long_side ? r->fwd5 : -r->fwd5) - cost;
            ++ts.trades;
            ++k;
            if (ret > 0.0) ++ts.wins;
            ts.sum += ret;
            ts.returns.push_back(ret);
            sum += ret;
            next_bar = r->bar + 5;
        }
        if (k > 0) {
            ++ts.tickers_used;
            if (sum > 0.0) ++ts.tickers_pos;
        }
    }
    return ts;
}

double random_pvalue_ptrs(const std::vector<const SimRow*>& rows, const LogModel& m,
                          double threshold, bool long_side, double cost, unsigned seed,
                          int trials) {
    std::map<std::string, std::vector<const SimRow*>> by;
    for (const SimRow* r : rows) by[r->ticker].push_back(r);
    std::map<std::string, int> need;
    double signal_avg = 0.0;
    int total = 0;
    for (auto& kv : by) {
        auto& list = kv.second;
        std::sort(list.begin(), list.end(),
                  [](const SimRow* a, const SimRow* b) { return a->bar < b->bar; });
        int next_bar = -1, k = 0;
        double sum = 0.0;
        for (const SimRow* r : list) {
            if (r->bar < next_bar || !r->has_fwd5) continue;
            const double p = m.predict(*r);
            if (!(long_side ? p >= threshold : p <= threshold)) continue;
            sum += (long_side ? r->fwd5 : -r->fwd5) - cost;
            ++k;
            next_bar = r->bar + 5;
        }
        if (k > 0) {
            need[kv.first] = k;
            signal_avg += sum;
            total += k;
        }
    }
    if (total == 0) return 1.0;
    signal_avg /= (double)total;
    std::mt19937 rng(seed);
    int hits = 0, done = 0;
    for (int t = 0; t < trials; ++t) {
        double sum = 0.0;
        int count = 0;
        for (auto& kv : by) {
            auto it = need.find(kv.first);
            if (it == need.end()) continue;
            auto& list = kv.second;
            std::vector<size_t> order(list.size());
            for (size_t i = 0; i < order.size(); ++i) order[i] = i;
            std::shuffle(order.begin(), order.end(), rng);
            int next_bar = -1, k = 0;
            for (size_t idx : order) {
                const SimRow* r = list[idx];
                if (r->bar < next_bar || !r->has_fwd5) continue;
                sum += (long_side ? r->fwd5 : -r->fwd5) - cost;
                ++k;
                next_bar = r->bar + 5;
                if (k >= it->second) break;
            }
            count += k;
        }
        if (count == 0) continue;
        ++done;
        if (sum / (double)count >= signal_avg - 1e-12) ++hits;
    }
    return (hits + 1.0) / (double)(done + 1);
}

void report_trading_ptrs(const char* title, const std::vector<const SimRow*>& part,
                         const LogModel& m, double q80, double q90, double q95, double q10,
                         double q05, std::string& out) {
    out += title;
    out += "\n";
    SliceStats all;
    for (const SimRow* r : part) slice_add(all, *r);
    slice_line("all days raw", all, out);
    const double cost = 0.10;
    const PtrTradeStats t20 = trade_sim_ptrs(part, m, q80, true, cost);
    const PtrTradeStats t10 = trade_sim_ptrs(part, m, q90, true, cost);
    const PtrTradeStats t5 = trade_sim_ptrs(part, m, q95, true, cost);
    const PtrTradeStats s10 = trade_sim_ptrs(part, m, q10, false, cost);
    const PtrTradeStats s5 = trade_sim_ptrs(part, m, q05, false, cost);
    auto tline = [&](const char* name, const PtrTradeStats& t) {
        char b[320];
        std::snprintf(b, sizeof b,
                      "  %-16s trades=%4d  win=%5.1f%%  avg=%+6.2f%%  median=%+6.2f%%  tickers+ %d/%d\n",
                      name, t.trades, t.trades ? 100.0 * t.wins / t.trades : 0.0,
                      t.trades ? t.sum / t.trades : 0.0, median_of(t.returns), t.tickers_pos,
                      t.tickers_used);
        out += b;
    };
    tline("long top 20%", t20);
    tline("long top 10%", t10);
    tline("long top 5%", t5);
    tline("short bottom 10%", s10);
    tline("short bottom 5%", s5);
    char b[160];
    std::snprintf(b, sizeof b, "  random-entry luck p: top10 %.3f, top5 %.3f\n",
                  random_pvalue_ptrs(part, m, q90, true, cost, 20261222u, 300),
                  random_pvalue_ptrs(part, m, q95, true, cost, 20261222u, 300));
    out += b;
}

void report_year_table_ptrs(const char* title, const std::vector<const SimRow*>& part,
                            const LogModel& m, double thr, double cost, std::string& out) {
    std::map<std::string, std::vector<const SimRow*>> by;
    for (const SimRow* r : part) by[r->ticker].push_back(r);
    std::map<int, std::vector<double>> yr;
    for (auto& kv : by) {
        auto& list = kv.second;
        std::sort(list.begin(), list.end(),
                  [](const SimRow* a, const SimRow* b) { return a->bar < b->bar; });
        int next_bar = -1;
        for (const SimRow* r : list) {
            if (r->bar < next_bar || !r->has_fwd5) continue;
            if (m.predict(*r) < thr) continue;
            const double ret = r->fwd5 - cost;
            const int y = std::atoi(r->date.substr(0, 4).c_str());
            yr[y].push_back(ret);
            next_bar = r->bar + 5;
        }
    }
    out += title;
    out += "\n";
    char buf[200];
    for (auto& kv : yr) {
        auto& v = kv.second;
        int wins = 0;
        double s = 0.0;
        for (double x : v) {
            if (x > 0.0) ++wins;
            s += x;
        }
        std::snprintf(buf, sizeof buf, "  %d  trades=%3zu  win=%5.1f%%  avg net=%+6.2f%%\n", kv.first,
                      v.size(), 100.0 * wins / (double)v.size(), s / (double)v.size());
        out += buf;
    }
}

std::string date_range(const std::vector<const SimRow*>& rows) {
    if (rows.empty()) return "none";
    std::string lo = rows[0]->date, hi = rows[0]->date;
    for (const SimRow* r : rows) {
        if (r->date < lo) lo = r->date;
        if (r->date > hi) hi = r->date;
    }
    return lo + ".." + hi;
}

struct CandMetrics {
    double score = -1e18, mean_x = 0.0, sd_x = 0.0;
    double mean_t5 = 0.0, mean_t10 = 0.0, mean_t20 = 0.0;
    double mean_win5 = 0.0, mean_win10 = 0.0, mean_auc = 0.0, mean_ll = 0.0, worst_x = 0.0;
    int pos = 0, nfolds = 0;
    std::vector<double> fy_t5, fy_t10, fy_x, fy_win10, fy_auc;
};

CandMetrics evaluate_cand(const std::vector<Fold>& folds, const std::vector<int>& feats,
                          double lambda, double halflife) {
    CandMetrics out;
    for (const Fold& f : folds) {
        const LogModel m = fit_logistic_fast(f.train, feats, lambda, true, halflife);
        const ModelMetrics em = eval_model(f.test, m, true);
        // Bands are defined by rank inside the test year, so every fold has a
        // full top 5/10/20% of days. Cuts taken from the fit window can drift
        // and leave only a handful of days, which makes the score noisy.
        const std::vector<double> qs = model_cuts(f.test, m, {0.80, 0.90, 0.95});
        const PtrTradeStats t20 = trade_sim_ptrs(f.test, m, qs[0], true, 0.10);
        const PtrTradeStats t10 = trade_sim_ptrs(f.test, m, qs[1], true, 0.10);
        const PtrTradeStats t5 = trade_sim_ptrs(f.test, m, qs[2], true, 0.10);
        int n5 = 0, w5 = 0, n10 = 0, w10 = 0;
        for (const SimRow* r : f.test) {
            const double p = m.predict(*r);
            if (p >= qs[2]) {
                ++n5;
                if (r->fwd5 > 0.0) ++w5;
            }
            if (p >= qs[1]) {
                ++n10;
                if (r->fwd5 > 0.0) ++w10;
            }
        }
        const double a5 = t5.trades ? t5.sum / t5.trades : 0.0;
        const double a10 = t10.trades ? t10.sum / t10.trades : 0.0;
        const double a20 = t20.trades ? t20.sum / t20.trades : 0.0;
        out.fy_t5.push_back(a5);
        out.fy_t10.push_back(a10);
        out.fy_x.push_back(0.5 * a5 + 0.5 * a10);
        out.fy_win10.push_back(n10 ? 100.0 * w10 / n10 : 0.0);
        out.fy_auc.push_back(em.auc);
        out.mean_t5 += a5;
        out.mean_t10 += a10;
        out.mean_t20 += a20;
        out.mean_win5 += n5 ? 100.0 * w5 / n5 : 0.0;
        out.mean_win10 += n10 ? 100.0 * w10 / n10 : 0.0;
        out.mean_auc += em.auc;
        out.mean_ll += em.logloss;
    }
    const int nf = (int)folds.size();
    out.nfolds = nf;
    if (nf > 0) {
        const double inv = 1.0 / (double)nf;
        out.mean_t5 *= inv;
        out.mean_t10 *= inv;
        out.mean_t20 *= inv;
        out.mean_win5 *= inv;
        out.mean_win10 *= inv;
        out.mean_auc *= inv;
        out.mean_ll *= inv;
        double mean_x = 0.0;
        for (double x : out.fy_x) mean_x += x;
        mean_x *= inv;
        double ss = 0.0;
        for (double x : out.fy_x) ss += (x - mean_x) * (x - mean_x);
        out.mean_x = mean_x;
        out.sd_x = nf > 1 ? std::sqrt(ss / (double)(nf - 1)) : 0.0;
        out.worst_x = *std::min_element(out.fy_x.begin(), out.fy_x.end());
        int pos = 0;
        for (double x : out.fy_x)
            if (x > 0.0) ++pos;
        out.pos = pos;
        out.score = out.mean_x - 0.35 * out.sd_x;
    }
    return out;
}

struct MState {
    long long start_unix = 0, deadline_unix = 0, iter = 0;
    double best_score = -1e18, best_lambda = 0.003, best_halflife = 0.0;
    std::vector<int> best_feats;
    bool has_best = false;
};

void save_state(const std::string& outdir, const MState& st) {
    char buf[256];
    std::string s;
    std::snprintf(buf, sizeof buf, "start=%lld\ndeadline=%lld\niter=%lld\n", st.start_unix,
                  st.deadline_unix, st.iter);
    s += buf;
    std::snprintf(buf, sizeof buf, "best_score=%.8f\nbest_lambda=%.8g\nbest_halflife=%.6g\n",
                  st.best_score, st.best_lambda, st.best_halflife);
    s += buf;
    s += "best_feats=" + feats_to_str(st.best_feats) + "\n";
    s += st.has_best ? "has_best=1\n" : "has_best=0\n";
    // Atomic replace: if the process is killed mid-write (for example when the
    // runner restarts), the old state file stays valid and the run can resume.
    const std::string tmp = outdir + "/state.txt.tmp";
    write_text(tmp, s);
    std::error_code ec;
    fs::rename(fs::u8path(tmp), fs::u8path(outdir + "/state.txt"), ec);
}

bool load_state(const std::string& outdir, MState& st) {
    const std::string text = read_text(outdir + "/state.txt");
    if (text.empty()) return false;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trim(line.substr(0, eq));
        const std::string v = trim(line.substr(eq + 1));
        if (k == "start")
            st.start_unix = std::atoll(v.c_str());
        else if (k == "deadline")
            st.deadline_unix = std::atoll(v.c_str());
        else if (k == "iter")
            st.iter = std::atoll(v.c_str());
        else if (k == "best_score")
            st.best_score = std::atof(v.c_str());
        else if (k == "best_lambda")
            st.best_lambda = std::atof(v.c_str());
        else if (k == "best_halflife")
            st.best_halflife = std::atof(v.c_str());
        else if (k == "best_feats")
            st.best_feats = feats_from_str(v);
        else if (k == "has_best")
            st.has_best = v == "1";
    }
    return st.start_unix > 0;
}

void write_clock(const std::string& outdir, const MState& st, const char* status,
                 long long ran) {
    const long long now = now_unix();
    const long long elapsed = now - st.start_unix;
    const long long left = std::max(0LL, st.deadline_unix - now);
    char buf[512];
    std::string s = "StockLens training clock\n";
    s += "started_local: " + local_time_str(st.start_unix) + "\n";
    s += "deadline_local: " + local_time_str(st.deadline_unix) + "\n";
    s += "now_local: " + local_time_str(now) + "\n";
    s += "elapsed: " + dur_str(elapsed) + "\n";
    s += "remaining: " + dur_str(left) + "\n";
    std::snprintf(buf, sizeof buf,
                  "status: %s\niteration: %lld\ncandidates_this_run: %lld\nbest_score: %.4f\n",
                  status, st.iter, ran, st.has_best ? st.best_score : 0.0);
    s += buf;
    if (st.has_best) s += "best_features: " + feats_to_str(st.best_feats) + "\n";
    write_text(outdir + "/clock.txt", s);
}

void write_best(const std::string& outdir, const MState& st, const CandMetrics& m) {
    char buf[256];
    std::string s = "Best candidate so far (selected on 2005-2024 dev walk-forward folds)\n";
    s += "updated_local: " + local_time_str(now_unix()) + "\n";
    std::snprintf(buf, sizeof buf,
                  "score=%.4f mean_x=%+.3f sd_x=%.3f mean_t5=%+.3f%% mean_t10=%+.3f%% "
                  "mean_t20=%+.3f%% worst=%+.3f%% positive_folds=%d/%d mean_win10=%.1f%% "
                  "mean_auc=%.4f\n",
                  st.best_score, m.mean_x, m.sd_x, m.mean_t5, m.mean_t10, m.mean_t20, m.worst_x,
                  m.pos, m.nfolds, m.mean_win10, m.mean_auc);
    s += buf;
    std::snprintf(buf, sizeof buf, "lambda=%g halflife_years=%g\n", st.best_lambda,
                  st.best_halflife);
    s += buf;
    s += "features: " + feats_to_str(st.best_feats) + "\n";
    s += "folds:";
    for (size_t i = 0; i < m.fy_x.size(); ++i) {
        std::snprintf(buf, sizeof buf, " [t5 %+.2f, t10 %+.2f, x %+.2f, win10 %.1f, auc %.3f]",
                      m.fy_t5[i], m.fy_t10[i], m.fy_x[i], m.fy_win10[i], m.fy_auc[i]);
        s += buf;
    }
    s += "\n";
    write_text(outdir + "/best.txt", s);
}

struct CandSpec {
    std::string phase;
    std::vector<int> feats;
    double lambda = 0.003, halflife = 0.0;
};

CandSpec make_candidate(long long iter, const MState& st, const std::vector<int>& pool) {
    CandSpec c;
    static const double lams[4] = {0.0003, 0.001, 0.003, 0.01};
    static const double hls[3] = {0.0, 6.0, 2.0};
    const std::vector<HandSet> sets = hand_sets();
    const size_t gridsz = sets.size() * 4 * 3;
    if ((size_t)iter < gridsz) {
        size_t k = (size_t)iter;
        c.halflife = hls[k % 3];
        k /= 3;
        c.lambda = lams[k % 4];
        k /= 4;
        const HandSet& hs = sets[k % sets.size()];
        c.feats = hs.feats;
        c.phase = std::string("grid_") + hs.name;
        return c;
    }
    // Compact sweep: every 1- and 2-feature subset of the pool. Larger sets
    // are not enumerated (too many times too slow on 26 years of data); after
    // the pairs the loop mutates or redraws around the best candidate.
    const long long P = (long long)pool.size();
    const long long pair_n = P + P * (P - 1) / 2;
    const long long pair_start = gridsz;
    const long long pair_end = pair_start + pair_n;
    if (iter >= pair_start && iter < pair_end) {
        long long idx = iter - pair_start;
        if (idx < P) {
            c.feats = {pool[(size_t)idx]};
        } else {
            idx -= P;
            for (long long i = 0; i < P && c.feats.empty(); ++i)
                for (long long j = i + 1; j < P; ++j) {
                    if (idx-- == 0) {
                        c.feats = {pool[(size_t)i], pool[(size_t)j]};
                        break;
                    }
                }
        }
        c.phase = "pair";
        c.lambda = 0.003;
        c.halflife = 1.5;
        return c;
    }
    std::mt19937_64 rng(0x9E3779B97F4A7C15ULL ^ ((unsigned long long)iter * 0xBF58476D1CE4E5B9ULL));
    std::uniform_real_distribution<double> u01(0.0, 1.0);
    const bool local = st.has_best && !st.best_feats.empty() && u01(rng) < 0.6;
    if (local) {
        c.phase = "local";
        c.feats = st.best_feats;
        c.lambda = st.best_lambda;
        c.halflife = st.best_halflife;
        while (c.feats.size() > 12)
            c.feats.erase(c.feats.begin() + (long)(rng() % c.feats.size()));
        const int n_mut = 1 + (int)(rng() % 3);
        for (int mm = 0; mm < n_mut; ++mm) {
            const double r = u01(rng);
            if (r < 0.35 && c.feats.size() < 12) {
                const int add = pool[rng() % pool.size()];
                if (std::find(c.feats.begin(), c.feats.end(), add) == c.feats.end())
                    c.feats.push_back(add);
            } else if (r < 0.60 && c.feats.size() > 3) {
                c.feats.erase(c.feats.begin() + (long)(rng() % c.feats.size()));
            } else if (r < 0.90 && !c.feats.empty()) {
                const int add = pool[rng() % pool.size()];
                if (std::find(c.feats.begin(), c.feats.end(), add) == c.feats.end())
                    c.feats[rng() % c.feats.size()] = add;
            } else {
                static const double hlm[5] = {0.0, 1.5, 3.0, 6.0, 12.0};
                c.halflife = hlm[rng() % 5];
            }
        }
        if (u01(rng) < 0.35) {
            std::normal_distribution<double> nd(0.0, 0.8);
            c.lambda = std::max(3e-5, std::min(0.2, c.lambda * std::exp(nd(rng))));
        }
        if (u01(rng) < 0.25) {
            static const double hlc[5] = {0.0, 1.5, 3.0, 6.0, 12.0};
            c.halflife = hlc[rng() % 5];
        }
    } else {
        c.phase = "random";
        const int n = 4 + (int)(rng() % 9);
        std::vector<int> p = pool;
        std::shuffle(p.begin(), p.end(), rng);
        c.feats.assign(p.begin(), p.begin() + std::min<int>(n, (int)p.size()));
        const double u = u01(rng);
        c.lambda = std::exp(std::log(1e-4) + u * (std::log(3e-2) - std::log(1e-4)));
        static const double hl[10] = {0.0, 0.0, 0.0, 0.0, 1.5, 1.5, 3.0, 3.0, 6.0, 6.0};
        c.halflife = hl[rng() % 10];
    }
    std::sort(c.feats.begin(), c.feats.end());
    c.feats.erase(std::unique(c.feats.begin(), c.feats.end()), c.feats.end());
    return c;
}

bool finalize_marathon(const std::string& outdir, MState& st, const std::vector<SimRow>& all_rows,
                       const std::vector<Fold>& folds) {
    if (!st.has_best || st.best_feats.empty()) return false;
    std::string out;
    char buf[512];

    const CandMetrics fm = evaluate_cand(folds, st.best_feats, st.best_lambda, st.best_halflife);

    std::vector<const SimRow*> dev_fit_tv, dev_valid, dev_test, dev_all, hold_all, hold_recent;
    for (const SimRow& r : all_rows) {
        if (!r.has_fwd5 || !r.has_exc) continue;
        if (is_holdout_ticker(r.ticker)) {
            hold_all.push_back(&r);
            if (r.date >= "2025-01-01") hold_recent.push_back(&r);
        } else {
            dev_all.push_back(&r);
            if (r.period <= 1) dev_fit_tv.push_back(&r);
            if (r.period == 1) dev_valid.push_back(&r);
            if (r.period == 2) dev_test.push_back(&r);
        }
    }
    const LogModel m_tv =
        fit_logistic_fast(dev_fit_tv, st.best_feats, st.best_lambda, true, st.best_halflife);
    const std::vector<double> qtv = model_cuts(dev_fit_tv, m_tv, {0.05, 0.10, 0.20, 0.80, 0.90, 0.95});
    const LogModel m_dep =
        fit_logistic_fast(dev_all, st.best_feats, st.best_lambda, true, st.best_halflife);
    const std::vector<double> qdep =
        model_cuts(dev_all, m_dep, {0.05, 0.10, 0.20, 0.50, 0.80, 0.90, 0.95, 0.99});

    out += "# StockLens training marathon - final report\n\n";
    out += "clock: started " + local_time_str(st.start_unix) + ", deadline " +
           local_time_str(st.deadline_unix) + ", finalized " + local_time_str(now_unix()) + "\n";
    std::snprintf(buf, sizeof buf, "candidates tried: %lld\n", st.iter);
    out += buf;
    std::snprintf(buf, sizeof buf, "rows: dev %zu, holdout %zu\n", dev_all.size(), hold_all.size());
    out += buf;
    const int fy0 = folds.empty() ? kFoldFirst : folds.front().year;
    const int fy1 = folds.empty() ? kFoldLast : folds.back().year;
    std::snprintf(buf, sizeof buf,
                  "Selection rule: mean over the yearly walk-forward folds (%d-%d, development "
                  "stocks only) of (0.5 x top-5%% net + 0.5 x top-10%% net), minus 0.35 x "
                  "fold-to-fold spread. Fits use data before each test year with a 10-day gap. "
                  "The %d holdout tickers never entered fitting or selection.\n\n",
                  fy0, fy1, holdout_count());
    out += buf;

    out += "## Best candidate\n";
    std::snprintf(buf, sizeof buf,
                  "features: %s\nlambda: %g\nrecency half-life (years): %g\nscore: %.4f\n",
                  feats_to_str(st.best_feats).c_str(), st.best_lambda, st.best_halflife,
                  st.best_score);
    out += buf;
    std::snprintf(buf, sizeof buf,
                  "fold means: top5 %+.3f%%  top10 %+.3f%%  top20 %+.3f%%  win10 %.1f%%  auc %.4f  "
                  "logloss %.4f  positive folds %d/%d\n",
                  fm.mean_t5, fm.mean_t10, fm.mean_t20, fm.mean_win10, fm.mean_auc, fm.mean_ll,
                  fm.pos, fm.nfolds);
    out += buf;
    out += "\nWalk-forward folds (fit on earlier dev data, trade the test year, 0.10% cost, no "
           "overlap):\n";
    for (size_t i = 0; i < folds.size() && i < fm.fy_x.size(); ++i) {
        std::snprintf(buf, sizeof buf,
                      "  %d  top5=%+.3f%%  top10=%+.3f%%  x=%+.3f%%  win10=%.1f%%  auc=%.4f\n",
                      folds[i].year, fm.fy_t5[i], fm.fy_t10[i], fm.fy_x[i], fm.fy_win10[i],
                      fm.fy_auc[i]);
        out += buf;
    }

    out += "\n## Development time test (model fit on dev TRAIN+VALID data; ranges below)\n";
    out += "VALID range: " + date_range(dev_valid) + "\n";
    report_prob_slices("VALID slices", dev_valid, m_tv, qtv[5], qtv[4], qtv[3], qtv[2], qtv[1],
                       qtv[0], out);
    report_trading_ptrs("Trading VALID:", dev_valid, m_tv, qtv[3], qtv[4], qtv[5], qtv[1], qtv[0],
                        out);
    out += "DEV TEST range: " + date_range(dev_test) + "\n";
    report_prob_slices("DEV TEST slices", dev_test, m_tv, qtv[5], qtv[4], qtv[3], qtv[2], qtv[1],
                       qtv[0], out);
    report_trading_ptrs("Trading DEV TEST:", dev_test, m_tv, qtv[3], qtv[4], qtv[5], qtv[1],
                        qtv[0], out);
    report_year_table_ptrs("Top 5% long trades by year - DEV TEST:", dev_test, m_tv, qtv[5], 0.10,
                           out);

    std::snprintf(buf, sizeof buf,
                  "\n## Final holdout (%d unseen tickers; model refit on ALL dev data, scored once)\n",
                  holdout_count());
    out += buf;
    out += "Holdout range: " + date_range(hold_all) + "\n";
    report_prob_slices("HOLD-OUT slices (all years)", hold_all, m_dep, qdep[6], qdep[5], qdep[4],
                       qdep[2], qdep[1], qdep[0], out);
    report_trading_ptrs("Trading HOLD-OUT (all years):", hold_all, m_dep, qdep[4], qdep[5],
                        qdep[6], qdep[1], qdep[0], out);
    out += "HOLD-OUT recent range (2025 onward): " + date_range(hold_recent) + "\n";
    report_prob_slices("HOLD-OUT slices (recent)", hold_recent, m_dep, qdep[6], qdep[5], qdep[4],
                       qdep[2], qdep[1], qdep[0], out);
    report_trading_ptrs("Trading HOLD-OUT (recent):", hold_recent, m_dep, qdep[4], qdep[5],
                        qdep[6], qdep[1], qdep[0], out);
    report_year_table_ptrs("Top 5% long trades by year - HOLD-OUT:", hold_all, m_dep, qdep[6], 0.10,
                           out);

    out += "\n## Deploy model (refit on all dev rows)\n";
    std::snprintf(buf, sizeof buf, "rows=%zu  lambda=%g  halflife=%g  bias=%+.8f\n",
                  dev_all.size(), st.best_lambda, st.best_halflife, m_dep.b);
    out += buf;
    std::string dep = "# StockLens marathon deploy model\n";
    dep += "target=beats SPY after 5 trading days\n";
    std::snprintf(buf, sizeof buf, "trained_rows=%zu\nlambda=%.8g\nhalflife_years=%.6g\nbias=%.8f\n",
                  dev_all.size(), st.best_lambda, st.best_halflife, m_dep.b);
    dep += buf;
    for (size_t f = 0; f < m_dep.feats.size(); ++f) {
        std::snprintf(buf, sizeof buf, "term %s mu=%.6f sd=%.6f w=%.8f\n",
                      feat_name(m_dep.feats[f]), m_dep.mu[f], m_dep.sd[f], m_dep.w[f]);
        out += "  ";
        out += buf;
        dep += buf;
    }
    std::snprintf(buf, sizeof buf,
                  "cut_p05=%.4f cut_p10=%.4f cut_p20=%.4f cut_p50=%.4f cut_p80=%.4f "
                  "cut_p90=%.4f cut_p95=%.4f cut_p99=%.4f\n",
                  qdep[0], qdep[1], qdep[2], qdep[3], qdep[4], qdep[5], qdep[6], qdep[7]);
    out += buf;
    dep += buf;
    write_text(outdir + "/deploy_model.txt", dep);
    write_text(outdir + "/final_report.md", out);
    save_state(outdir, st);
    return true;
}

int run_train_loop(double hours, long long max_cands, const std::string& outdir, bool reset,
                   bool finalize_only) {
    std::error_code ec;
    fs::create_directories(fs::u8path(outdir), ec);
    MState st;
    if (!reset && !finalize_only && load_state(outdir, st)) {
        // Resume with the original clock.
    } else if (!reset && finalize_only && load_state(outdir, st)) {
        // Keep loaded state.
    } else {
        st = MState();
        st.start_unix = now_unix();
        st.deadline_unix = st.start_unix + (long long)std::llround(hours * 3600.0);
    }
    Dataset ds;
    if (!load_dataset(ds)) {
        std::printf("No data in %s. Run --fetch-history first.\n", g_data.c_str());
        return 1;
    }
    const auto tb = std::chrono::steady_clock::now();
    std::vector<SimRow> rows = build_rows(ds, 25, 5, false);
    assign_periods(rows);
    std::vector<const SimRow*> dev;
    dev.reserve(rows.size());
    size_t hold_rows = 0;
    for (const SimRow& r : rows) {
        if (is_holdout_ticker(r.ticker))
            ++hold_rows;
        else if (r.has_fwd5 && r.has_exc)
            dev.push_back(&r);
    }
    const std::vector<Fold> folds = build_folds(dev);
    const double build_secs =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - tb).count();
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "[%s] start: stocks=%zu dev_rows=%zu holdout_rows=%zu folds=%zu built=%.1fs "
                  "hours=%.3f reset=%d finalize_only=%d\n",
                  local_time_str(now_unix()).c_str(), ds.stocks.size(), dev.size(), hold_rows,
                  folds.size(), build_secs, hours, reset ? 1 : 0, finalize_only ? 1 : 0);
    if (reset || read_text(outdir + "/log.txt").empty()) write_text(outdir + "/log.txt", std::string(buf));
    else append_text(outdir + "/log.txt", "\n" + std::string(buf));
    if (reset || read_text(outdir + "/results.csv").empty()) {
        write_text(outdir + "/results.csv",
                   "iter,unix,phase,score,mean_x,sd_x,mean_t5,mean_t10,mean_t20,worst_x,pos,nfolds,"
                   "mean_win5,mean_win10,mean_auc,mean_ll,lambda,halflife,nfeat,features\n");
    }
    const std::vector<int> pool = deploy_pool();
    long long ran = 0;
    if (folds.empty()) {
        std::printf("No walk-forward folds could be built.\n");
        return 1;
    }
    long long iter = st.iter;
    std::set<std::string> seen;
    while (!finalize_only && now_unix() < st.deadline_unix && (max_cands <= 0 || ran < max_cands)) {
        const CandSpec c = make_candidate(iter, st, pool);
        char kb[64];
        std::snprintf(kb, sizeof kb, "%zu|%g|%g", c.feats.size(), c.lambda, c.halflife);
        std::string key = kb;
        for (int f : c.feats) key += " " + std::string(feat_name(f));
        if (seen.count(key)) {
            ++iter;
            st.iter = iter;
            save_state(outdir, st);
            continue;
        }
        seen.insert(key);
        const auto t0 = std::chrono::steady_clock::now();
        const CandMetrics m = evaluate_cand(folds, c.feats, c.lambda, c.halflife);
        const double secs =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        const long long tnow = now_unix();
        const long long elapsed = tnow - st.start_unix;
        const long long left = std::max(0LL, st.deadline_unix - tnow);
        ++iter;
        ++ran;
        const bool is_best = m.score > st.best_score + 1e-12;
        if (is_best) {
            st.best_score = m.score;
            st.best_feats = c.feats;
            st.best_lambda = c.lambda;
            st.best_halflife = c.halflife;
            st.has_best = true;
        }
        st.iter = iter;
        std::string rl = std::to_string(iter) + "," + std::to_string(tnow) + "," + c.phase + ",";
        std::snprintf(buf, sizeof buf,
                      "%.5f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%d,%d,%.2f,%.2f,%.4f,%.4f,%.6g,%.4g,%zu,",
                      m.score, m.mean_x, m.sd_x, m.mean_t5, m.mean_t10, m.mean_t20, m.worst_x,
                      m.pos, m.nfolds, m.mean_win5, m.mean_win10, m.mean_auc, m.mean_ll, c.lambda,
                      c.halflife, c.feats.size());
        rl += buf;
        rl += feats_to_str(c.feats);
        rl += "\n";
        append_text(outdir + "/results.csv", rl);
        std::snprintf(buf, sizeof buf,
                      "[%s | +%s | left %s] iter %lld %-20s n=%zu score=%+7.4f mean_x=%+6.3f "
                      "sd=%5.3f t5=%+5.2f t10=%+5.2f win10=%5.1f auc=%.3f lam=%.4g hl=%.4g %.2fs\n",
                      local_time_str(tnow).c_str(), dur_str(elapsed).c_str(), dur_str(left).c_str(),
                      iter, c.phase.c_str(), c.feats.size(), m.score, m.mean_x, m.sd_x, m.mean_t5,
                      m.mean_t10, m.mean_win10, m.mean_auc, c.lambda, c.halflife, secs);
        append_text(outdir + "/log.txt", std::string(buf));
        if (is_best) {
            append_text(outdir + "/log.txt",
                        "    NEW BEST: " + feats_to_str(c.feats) + "\n");
            write_best(outdir, st, m);
        }
        save_state(outdir, st);
        write_clock(outdir, st, "RUNNING", ran);
    }
    write_clock(outdir, st, "FINALIZING", ran);
    append_text(outdir + "/log.txt",
                "[" + local_time_str(now_unix()) + "] exploration ends after " +
                    std::to_string(ran) + " candidates this run; finalizing\n");
    const bool ok = finalize_marathon(outdir, st, rows, folds);
    write_clock(outdir, st, ok ? "DONE" : "NO BEST", ran);
    if (ok) {
        write_text(outdir + "/DONE.txt", local_time_str(now_unix()) + "\n");
        append_text(outdir + "/log.txt",
                    "[" + local_time_str(now_unix()) + "] DONE: final report written to " + outdir +
                        "/final_report.md\n");
        std::printf("Marathon finished. See %s/final_report.md\n", outdir.c_str());
        return 0;
    }
    append_text(outdir + "/log.txt",
                "[" + local_time_str(now_unix()) + "] ended with no best candidate\n");
    return 3;
}

// ---------------------------------------------------------------------------
// CLI commands
// ---------------------------------------------------------------------------
int fetch_history(const std::vector<std::string>& tickers, const std::string& range) {
    int ok = 0;
    for (const std::string& t : tickers) {
        std::vector<YBar> bars;
        std::string name;
        if (!fetch_yahoo_hist(t, range, bars, name)) {
            std::printf("%s: fetch failed\n", t.c_str());
            continue;
        }
        write_text(g_data + "/prices/" + t + ".csv", prices_csv(bars));
        if (!name.empty()) write_text(g_data + "/prices/" + t + ".name", name);
        std::printf("%s: %zu bars, %s .. %s%s%s\n", t.c_str(), bars.size(),
                    bars.front().date.c_str(), bars.back().date.c_str(),
                    name.empty() ? "" : ", ", name.c_str());
        ++ok;
    }
    return ok > 0 ? 0 : 1;
}

int fetch_tone(const std::vector<std::string>& tickers) {
    int ok = 0;
    for (const std::string& t : tickers) {
        std::string name = trim(read_text(g_data + "/prices/" + t + ".name"));
        if (name.empty()) {
            std::vector<YBar> bars;
            fetch_yahoo_hist(t, "10y", bars, name);
        }
        std::map<long long, NewsDay> news;
        cached_tone(name, t, news);
        const size_t cached = news.size();
        if (cached == 0 && g_online) {
            std::map<long long, double> tone, vol;
            live_gdelt(name, t, tone, vol);
            for (const auto& kv : tone) news[kv.first].tone = kv.second;
            for (const auto& kv : vol) news[kv.first].vol = kv.second;
        }
        if (news.empty()) {
            std::printf("%s (%s): no tone data\n", t.c_str(), name.c_str());
            continue;
        }
        std::string csv = "date,tone,vol\n";
        char buf[128];
        for (const auto& kv : news) {
            std::string tone_s = kv.second.tone ? fmt_fixed(*kv.second.tone, 4) : "";
            std::string vol_s =
                kv.second.vol ? fmt_fixed(*kv.second.vol, 0) : "";
            std::snprintf(buf, sizeof buf, "%s,%s,%s\n", iso_from_days(kv.first).c_str(),
                          tone_s.c_str(), vol_s.c_str());
            csv += buf;
        }
        write_text(g_data + "/tone/" + t + ".csv", csv);
        std::printf("%s (%s): %zu days of tone (%zu cached)%s\n", t.c_str(), name.c_str(),
                    news.size(), cached, cached ? "" : ", live");
        if (!news.empty()) ++ok;
        if (g_online) std::this_thread::sleep_for(std::chrono::seconds(7));
    }
    return ok > 0 ? 0 : 1;
}

int run_simulation() {
    Dataset ds;
    if (!load_dataset(ds)) {
        std::printf("No data in %s. Run --fetch-history first.\n", g_data.c_str());
        return 1;
    }
    std::string out = "=== Dataset ===\n";
    char buf[256];
    std::snprintf(buf, sizeof buf, "stocks: %zu, SPY bars: %zu\n", ds.stocks.size(),
                  ds.spy.bars.size());
    out += buf;
    size_t tone_stocks = 0, tone_rows_total = 0;
    for (const TSeries& s : ds.stocks) {
        if (!s.news.empty()) ++tone_stocks;
        std::snprintf(buf, sizeof buf, "  %-6s bars=%4zu  %s..%s  tone_days=%zu\n",
                      s.ticker.c_str(), s.bars.size(), s.bars.front().date.c_str(),
                      s.bars.back().date.c_str(), s.news.size());
        out += buf;
        tone_rows_total += s.news.size();
    }
    std::snprintf(buf, sizeof buf, "tone files: %zu stocks, %zu tone days\n", tone_stocks,
                  tone_rows_total);
    out += buf;

    const auto t0 = std::chrono::steady_clock::now();
    std::vector<SimRow> rows = build_rows(ds, 25, 5);
    assign_periods(rows);
    const double secs =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::vector<SimRow> dev_rows;
    dev_rows.reserve(rows.size());
    for (const auto& r : rows)
        if (!is_holdout_ticker(r.ticker)) dev_rows.push_back(r);
    int counts[3] = {0, 0, 0};
    for (const auto& r : dev_rows) ++counts[r.period];
    std::snprintf(buf, sizeof buf,
                  "decision rows: %zu total, %zu development (train %d, valid %d, test %d), "
                  "built in %.1f s\n",
                  rows.size(), dev_rows.size(), counts[0], counts[1], counts[2], secs);
    out += buf;
    run_diagnostics(dev_rows, out);
    out += model_report(rows);
    std::printf("%s", out.c_str());
    write_text("simulation_report.md", out);
    return 0;
}

}  // namespace

int cli_fetch_history(const std::vector<std::string>& args) {
    g_online = false;
    std::vector<std::string> tickers;
    std::string range = "10y";
    for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == "--dir" && i + 1 < args.size()) {
            g_data = args[++i];
        } else if (args[i] == "--range" && i + 1 < args.size()) {
            range = args[++i];
        } else {
            for (const std::string& t : split_list(args[i])) tickers.push_back(t);
        }
    }
    if (tickers.empty()) {
        std::printf("Usage: StockLens.exe --fetch-history TICKER,TICKER,... [--range 10y] [--dir data]\n");
        return 2;
    }
    if (std::find(tickers.begin(), tickers.end(), "SPY") == tickers.end())
        tickers.push_back("SPY");
    return fetch_history(tickers, range);
}

int cli_fetch_tone(const std::vector<std::string>& args) {
    g_online = false;
    std::vector<std::string> tickers;
    for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == "--dir" && i + 1 < args.size()) {
            g_data = args[++i];
        } else if (args[i] == "--online") {
            g_online = true;
        } else {
            for (const std::string& t : split_list(args[i])) tickers.push_back(t);
        }
    }
    if (tickers.empty()) {
        std::printf("Usage: StockLens.exe --fetch-tone TICKER,TICKER,... [--online] [--dir data]\n");
        return 2;
    }
    return fetch_tone(tickers);
}

int cli_simulate(const std::vector<std::string>& args) {
    for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == "--dir" && i + 1 < args.size()) g_data = args[++i];
    }
    return run_simulation();
}

int cli_train_loop(const std::vector<std::string>& args) {
    double hours = 15.0;
    long long max_cands = 0;
    std::string outdir = "marathon";
    bool reset = false, finalize_only = false;
    for (size_t i = 1; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--dir" && i + 1 < args.size())
            g_data = args[++i];
        else if (a == "--hours" && i + 1 < args.size())
            hours = std::atof(args[++i].c_str());
        else if (a == "--out" && i + 1 < args.size())
            outdir = args[++i];
        else if (a == "--max-cands" && i + 1 < args.size())
            max_cands = std::atoll(args[++i].c_str());
        else if (a == "--reset")
            reset = true;
        else if (a == "--finalize")
            finalize_only = true;
    }
    return run_train_loop(hours, max_cands, outdir, reset, finalize_only);
}

}  // namespace sl
