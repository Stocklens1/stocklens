#include "net.h"
#include "core.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace sl {
namespace {

const char* kSecUA =
    "StockLens/1.0 (desktop research helper; contact stocklens@example.com)";
const char* kSecTickersUrl = "https://www.sec.gov/files/company_tickers.json";
const char* kGdeltUrl = "https://api.gdeltproject.org/api/v2/doc/doc";
const double kGdeltGap = 8.0;
const long long kSecTtl = 86400;

const char* const kRedditSubs[] = {"stocks", "wallstreetbets", "investing",
                                   "StockMarket"};

const std::set<std::string> kNameStopwords = {
    "inc",    "inc.",   "corp",      "corp.",      "corporation",
    "co",     "co.",    "plc",       "ltd",        "ltd.",
    "the",    "group",  "holdings",  "company",    "class",
    "common", "stock",  "and",       "general",    "american",
    "united", "first",  "new",       "international", "global",
    "national", "advanced", "applied", "standard", "public",
    "service", "services", "financial", "energy",  "health",
    "technology", "industries", "systems", "solutions"};

struct SicRange {
    int low;
    int high;
    const char* etf;
};

// The first range that matches wins, so narrow groups come first.
const SicRange kSicSectors[] = {
    {3674, 3674, "SMH"}, {2830, 2836, "XLV"}, {3841, 3845, "XLV"},
    {8000, 8099, "XLV"}, {3570, 3579, "XLK"}, {3660, 3699, "XLK"},
    {7370, 7379, "XLK"}, {3826, 3827, "XLK"}, {6798, 6798, "XLRE"},
    {6500, 6599, "XLRE"}, {6000, 6411, "XLF"}, {6700, 6799, "XLF"},
    {4900, 4941, "XLU"}, {1300, 1389, "XLE"}, {2900, 2999, "XLE"},
    {1000, 1099, "XLB"}, {2600, 2699, "XLB"}, {2800, 2829, "XLB"},
    {3300, 3399, "XLB"}, {2000, 2199, "XLP"}, {2840, 2844, "XLP"},
    {5300, 5499, "XLP"}, {3711, 3711, "XLY"}, {3710, 3719, "XLI"},
    {3720, 3729, "XLI"}, {3700, 3799, "XLY"}, {1520, 1529, "XLY"},
    {5200, 5299, "XLY"}, {5500, 5999, "XLY"}, {7000, 7299, "XLY"},
    {2710, 2799, "XLC"}, {4813, 4813, "XLC"}, {7800, 7999, "XLC"},
    {4000, 4799, "XLI"}, {3500, 3569, "XLI"}, {4950, 4999, "XLI"},
};

double now_seconds() {
    return std::chrono::duration<double>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string utc_date_compact(long long days) {
    std::string iso = iso_from_days(days);
    return iso.substr(0, 4) + iso.substr(5, 2) + iso.substr(8, 2);
}

std::string date_from_epoch(double seconds) {
    long long day = (long long)std::floor(seconds / 86400.0);
    return iso_from_days(day);
}

std::string str_member(const JVal& obj, const char* key) {
    const JVal* v = obj.get(key);
    return (v && v->type == JVal::Str) ? v->str : "";
}

double num_member(const JVal& obj, const char* key, double def = 0.0) {
    const JVal* v = obj.get(key);
    return v ? v->as_num(def) : def;
}

std::string strip_chars(std::string text, const std::string& chars) {
    size_t a = 0, b = text.size();
    while (a < b && chars.find(text[a]) != std::string::npos) ++a;
    while (b > a && chars.find(text[b - 1]) != std::string::npos) --b;
    return text.substr(a, b - a);
}

// --------------------------------------------------------------------------
// Yahoo Finance: identity and prices
// --------------------------------------------------------------------------
struct Identity {
    std::string name;
    std::string exchange;
    std::string sector;
    std::string industry;
    std::string type = "EQUITY";
};

struct PriceBlock {
    std::vector<PriceDay> prices;
    std::string currency = "USD";
    std::string name;
};

Identity get_identity(const std::string& ticker) {
    Identity id;
    id.name = ticker;
    HttpOptions opt;
    opt.cache_key = "search:" + ticker;
    opt.cache_ttl = 86400;
    opt.attempts = 3;
    opt.wait_seconds = 2.0;
    JVal data;
    std::string err;
    if (!get_json("https://query1.finance.yahoo.com/v1/finance/search",
                  {{"q", ticker}, {"quotesCount", "3"}, {"newsCount", "0"}}, opt,
                  data, err)) {
        return id;
    }
    const JVal* quotes = data.get("quotes");
    if (!quotes || !quotes->is_arr()) return id;
    for (const JVal& quote : quotes->arr) {
        if (!quote.is_obj()) continue;
        if (to_upper(str_member(quote, "symbol")) != to_upper(ticker)) continue;
        std::string name = str_member(quote, "longname");
        if (name.empty()) name = str_member(quote, "shortname");
        if (name.empty()) name = ticker;
        id.name = name;
        id.exchange = str_member(quote, "exchDisp");
        if (id.exchange.empty()) id.exchange = str_member(quote, "exchange");
        id.sector = str_member(quote, "sector");
        id.industry = str_member(quote, "industry");
        std::string type = str_member(quote, "quoteType");
        id.type = type.empty() ? "EQUITY" : type;
        break;
    }
    return id;
}

bool get_prices(const std::string& ticker, const std::string& range, bool warm,
                long long ttl, PriceBlock& out, std::string& err) {
    if (warm && !fast_mode()) {
        HttpOptions w;
        w.attempts = 1;
        w.use_cache = false;
        w.timeout_seconds = 15;
        std::string body;
        std::string ignored;
        http_get("https://finance.yahoo.com/quote/" + url_encode(ticker) + "/", {}, w,
                 body, ignored);
    }

    err.clear();
    for (const char* host : {"query1", "query2"}) {
        HttpOptions opt;
        opt.cache_key = "chart:" + ticker + ":" + range;
        opt.cache_ttl = ttl;
        opt.attempts = 2;
        opt.wait_seconds = 3.0;
        JVal data;
        std::string one_error;
        std::string url = std::string("https://") + host +
                          ".finance.yahoo.com/v8/finance/chart/" + url_encode(ticker);
        bool got = get_json(url,
                            {{"interval", "1d"},
                             {"range", range},
                             {"includePrePost", "false"}},
                            opt, data, one_error);
        if (got) {
            const JVal* chart = data.get("chart");
            const JVal* result = chart ? chart->get("result") : nullptr;
            if (result && result->is_arr() && !result->arr.empty()) {
                const JVal& block = result->arr[0];
                const JVal* stamps = block.get("timestamp");
                const JVal* indicators = block.get("indicators");
                const JVal* quote =
                    indicators ? indicators->get("quote") : nullptr;
                const JVal* q0 =
                    (quote && quote->is_arr() && !quote->arr.empty())
                        ? &quote->arr[0]
                        : nullptr;
                const JVal* closes = q0 ? q0->get("close") : nullptr;
                const JVal* volumes = q0 ? q0->get("volume") : nullptr;
                const JVal* adj_series =
                    indicators ? indicators->get("adjclose") : nullptr;
                const JVal* adj = nullptr;
                if (adj_series && adj_series->is_arr() && !adj_series->arr.empty()) {
                    adj = adj_series->arr[0].get("adjclose");
                }
                const JVal* usable = closes;
                if (adj && adj->is_arr() && stamps && stamps->is_arr() &&
                    adj->arr.size() == stamps->arr.size()) {
                    usable = adj;
                }
                if (stamps && usable && stamps->is_arr() && usable->is_arr()) {
                    size_t n = std::min(stamps->arr.size(), usable->arr.size());
                    const bool have_vol = volumes && volumes->is_arr() &&
                                          volumes->arr.size() == stamps->arr.size();
                    PriceBlock block_out;
                    for (size_t i = 0; i < n; ++i) {
                        const JVal& close = usable->arr[i];
                        double ts = stamps->arr[i].as_num(0.0);
                        if (close.is_null() || ts <= 0.0) continue;
                        double value = close.as_num(0.0);
                        if (value <= 0.0) continue;
                        PriceDay day;
                        day.date = date_from_epoch(ts);
                        day.close = value;
                        if (have_vol && !volumes->arr[i].is_null()) {
                            day.volume = std::max(0.0, volumes->arr[i].as_num(0.0));
                        }
                        block_out.prices.push_back(day);
                    }
                    if (block_out.prices.size() >= 60) {
                        const JVal* meta = block.get("meta");
                        if (meta) {
                            block_out.currency = str_member(*meta, "currency");
                            if (block_out.currency.empty()) block_out.currency = "USD";
                            block_out.name = str_member(*meta, "longName");
                        }
                        out = std::move(block_out);
                        return true;
                    }
                    one_error = "only " + std::to_string(block_out.prices.size()) +
                                " price bars";
                } else {
                    one_error = "no close series";
                }
            } else {
                one_error = "no chart data";
            }
        }
        err = one_error;
        std::this_thread::sleep_for(std::chrono::seconds(2));
    }
    return false;
}

std::optional<std::vector<PriceDay>> etf_prices(const std::string& ticker) {
    PriceBlock block;
    std::string err;
    if (!get_prices(ticker, "2y", false, 43200, block, err)) return std::nullopt;
    return block.prices;
}

// --------------------------------------------------------------------------
// Market and sector comparison
// --------------------------------------------------------------------------
std::map<std::string, double> return_map(const std::vector<PriceDay>& prices) {
    std::map<std::string, double> out;
    double prev = 0.0;
    for (const PriceDay& day : prices) {
        if (prev != 0.0) out[day.date] = day.close / prev - 1.0;
        prev = day.close;
    }
    return out;
}

std::optional<double> correlation(const std::map<std::string, double>& a,
                                  const std::map<std::string, double>& b) {
    std::vector<std::string> days;
    for (const auto& kv : a) {
        if (b.find(kv.first) != b.end()) days.push_back(kv.first);
    }
    std::sort(days.begin(), days.end());
    if (days.size() > 250) days.erase(days.begin(), days.end() - 250);
    if (days.size() < 60) return std::nullopt;

    double mx = 0.0, my = 0.0;
    for (const std::string& day : days) {
        mx += a.at(day);
        my += b.at(day);
    }
    mx /= (double)days.size();
    my /= (double)days.size();

    double cov = 0.0, vx = 0.0, vy = 0.0;
    for (const std::string& day : days) {
        double x = a.at(day) - mx;
        double y = b.at(day) - my;
        cov += x * y;
        vx += x * x;
        vy += y * y;
    }
    if (vx <= 0.0 || vy <= 0.0) return std::nullopt;
    return cov / std::sqrt(vx * vy);
}

const char* sic_etf(int code) {
    for (const SicRange& range : kSicSectors) {
        if (code >= range.low && code <= range.high) return range.etf;
    }
    return nullptr;
}

std::optional<SectorBlock> sector_for(std::optional<int> sic,
                                      const std::vector<PriceDay>& prices,
                                      const std::string& description) {
    if (!sic) return std::nullopt;
    const char* etf = sic_etf(*sic);
    if (!etf) return std::nullopt;
    auto series = etf_prices(etf);
    if (!series) return std::nullopt;

    SectorBlock block;
    block.ok = true;
    block.ticker = etf;
    block.prices = *series;
    block.sic = *sic;
    block.sic_desc = description;
    auto corr = correlation(return_map(prices), return_map(*series));
    if (corr) block.corr = std::round(*corr * 1000.0) / 1000.0;
    return block;
}

// --------------------------------------------------------------------------
// SEC EDGAR: quarterly result dates and industry code
// --------------------------------------------------------------------------
struct Edgar {
    std::vector<std::string> dates;
    std::optional<int> sic;
    std::string sic_desc;
    std::string note;
};

Edgar get_edgar(const std::string& ticker) {
    Edgar out;
    HttpOptions table_opt;
    table_opt.cache_key = "sec:tickers";
    table_opt.cache_ttl = kSecTtl;
    table_opt.attempts = 2;
    table_opt.wait_seconds = 2.0;
    table_opt.user_agent = kSecUA;

    JVal table;
    std::string err;
    if (!get_json(kSecTickersUrl, {}, table_opt, table, err)) {
        out.note = "SEC EDGAR did not answer, so earnings dates are unknown this run.";
        return out;
    }

    long long cik = 0;
    if (table.is_obj()) {
        for (const auto& kv : table.obj) {
            const JVal& row = kv.second;
            if (!row.is_obj()) continue;
            if (to_upper(str_member(row, "ticker")) == to_upper(ticker)) {
                cik = (long long)num_member(row, "cik_str", 0.0);
                break;
            }
        }
    }
    if (cik <= 0) {
        out.note = "No SEC filing record for " + ticker +
                   "; earnings dates are unknown.";
        return out;
    }

    char cik_text[16];
    std::snprintf(cik_text, sizeof cik_text, "%010lld", cik);
    HttpOptions sub_opt;
    sub_opt.cache_key = "sec:sub:" + ticker;
    sub_opt.cache_ttl = kSecTtl;
    sub_opt.attempts = 2;
    sub_opt.wait_seconds = 2.0;
    sub_opt.user_agent = kSecUA;

    JVal data;
    std::string sub_error;
    if (!get_json(std::string("https://data.sec.gov/submissions/CIK") + cik_text +
                      ".json",
                  {}, sub_opt, data, sub_error)) {
        out.note = "The SEC filing list could not be read; earnings dates are unknown.";
        return out;
    }

    const JVal* sic_value = data.get("sic");
    if (sic_value) {
        int code = (int)sic_value->as_num(0.0);
        if (code > 0) out.sic = code;
    }
    out.sic_desc = str_member(data, "sicDescription");

    const JVal* filings = data.get("filings");
    const JVal* recent = filings ? filings->get("recent") : nullptr;
    const JVal* forms = recent ? recent->get("form") : nullptr;
    const JVal* items = recent ? recent->get("items") : nullptr;
    const JVal* dates = recent ? recent->get("filingDate") : nullptr;
    const std::string cutoff = iso_from_days(today_days() - 800);
    if (forms && forms->is_arr() && dates && dates->is_arr()) {
        for (size_t i = 0; i < forms->arr.size(); ++i) {
            const JVal& form = forms->arr[i];
            if (!form.is_str() || form.str != "8-K") continue;
            if (i >= dates->arr.size()) continue;
            std::string item;
            if (items && items->is_arr() && i < items->arr.size())
                item = items->arr[i].as_str("");
            if (item.find("2.02") == std::string::npos) continue;
            std::string day = dates->arr[i].as_str("");
            if (!day.empty()) out.dates.push_back(day);
        }
    }
    out.dates.erase(
        std::remove_if(out.dates.begin(), out.dates.end(),
                       [&](const std::string& d) { return d < cutoff; }),
        out.dates.end());
    std::sort(out.dates.begin(), out.dates.end());
    if (out.dates.empty()) {
        out.note = "No quarterly-result filings found on SEC EDGAR for this ticker.";
    }
    return out;
}

// --------------------------------------------------------------------------
// Yahoo headlines
// --------------------------------------------------------------------------
std::vector<Headline> get_yahoo_news(const std::string& ticker) {
    std::vector<Headline> items;
    HttpOptions opt;
    opt.cache_key = "ynews:" + ticker;
    opt.cache_ttl = 900;
    opt.attempts = 2;
    opt.wait_seconds = 2.0;
    JVal data;
    std::string err;
    if (!get_json("https://query1.finance.yahoo.com/v1/finance/search",
                  {{"q", ticker}, {"quotesCount", "1"}, {"newsCount", "30"}}, opt,
                  data, err)) {
        return items;
    }
    const JVal* news = data.get("news");
    if (!news || !news->is_arr()) return items;
    for (const JVal& item : news->arr) {
        std::string url = str_member(item, "link");
        std::string title = str_member(item, "title");
        if (url.empty() || title.empty()) continue;
        double stamp = num_member(item, "providerPublishTime", 0.0);
        Headline h;
        h.title = title;
        h.url = url;
        h.date = stamp > 0.0 ? date_from_epoch(stamp) : "";
        h.domain = str_member(item, "publisher");
        h.source = "Yahoo News";
        items.push_back(h);
    }
    return items;
}

// --------------------------------------------------------------------------
// GDELT: daily tone and volume, plus recent headlines
// --------------------------------------------------------------------------
std::mutex g_gate_mutex;
std::chrono::steady_clock::time_point g_gate_last =
    std::chrono::steady_clock::now() - std::chrono::seconds(60);

void gdelt_gate() {
    std::lock_guard<std::mutex> lock(g_gate_mutex);
    auto now = std::chrono::steady_clock::now();
    double elapsed =
        std::chrono::duration<double>(now - g_gate_last).count();
    if (elapsed < kGdeltGap) {
        double wait = kGdeltGap - elapsed;
        auto until = now + std::chrono::milliseconds((long long)(wait * 1000.0));
        while (std::chrono::steady_clock::now() < until) {
            if (stop_requested()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    g_gate_last = std::chrono::steady_clock::now();
}

std::optional<JVal> gdelt_request(
    const std::vector<std::pair<std::string, std::string>>& params,
    const std::string& cache_key, int tries) {
    std::string cached;
    if (cache_read_text(cache_key, 7200, cached)) {
        JVal value;
        if (parse_json(cached, value, nullptr)) return value;
    }
    if (fast_mode() && tries > 1) tries = 1;
    static const double pauses[] = {0.0, 6.0, 12.0};
    for (int attempt = 0; attempt < tries && attempt < 3; ++attempt) {
        if (stop_requested()) return std::nullopt;
        if (pauses[attempt] > 0.0) {
            auto until = std::chrono::steady_clock::now() +
                         std::chrono::milliseconds((long long)(pauses[attempt] * 1000.0));
            while (std::chrono::steady_clock::now() < until) {
                if (stop_requested()) return std::nullopt;
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
        gdelt_gate();
        HttpOptions opt;
        opt.attempts = 1;
        opt.use_cache = false;
        std::string body;
        std::string error;
        int status = 0;
        if (!http_get(kGdeltUrl, params, opt, body, error, &status)) {
            if (status == 404) return std::nullopt;
            continue;
        }
        JVal value;
        if (!parse_json(body, value, nullptr)) continue;
        cache_write_text(cache_key, body);
        return value;
    }
    // An older tone series is better than no tone when the service is busy.
    std::string stale;
    if (cache_read_text(cache_key, 30LL * 86400, stale)) {
        JVal value;
        if (parse_json(stale, value, nullptr)) return value;
    }
    return std::nullopt;
}

std::map<std::string, double> timeline_points(const std::optional<JVal>& data) {
    std::map<std::string, double> out;
    if (!data) return out;
    const JVal* timeline = data->get("timeline");
    if (!timeline || !timeline->is_arr()) return out;
    for (const JVal& series : timeline->arr) {
        const JVal* points = series.get("data");
        if (!points || !points->is_arr()) continue;
        for (const JVal& point : points->arr) {
            std::string raw = str_member(point, "date");
            if (raw.size() < 8) continue;
            const JVal* value = point.get("value");
            if (!value || value->is_null()) continue;
            std::string day = raw.substr(0, 4) + "-" + raw.substr(4, 2) + "-" +
                              raw.substr(6, 2);
            out[day] = value->as_num(0.0);
        }
    }
    return out;
}

std::string gdelt_phrase(const std::string& term) {
    std::string clean = trim(term);
    return clean.find(' ') != std::string::npos ? "\"" + clean + "\"" : clean;
}

struct DailyResult {
    NewsDaily daily;
    std::vector<std::string> notes;
    bool wiki = false;
};

std::map<std::string, double> get_wikipedia_attention(const std::string& term) {
    std::map<std::string, double> out;
    HttpOptions opt;
    opt.use_cache = false;
    opt.attempts = 1;
    opt.user_agent = "StockLens/1.0 (desktop research helper)";

    std::string title = term;
    JVal reply;
    std::string err;
    if (!get_json("https://en.wikipedia.org/w/api.php",
                  {{"action", "query"},
                   {"format", "json"},
                   {"redirects", "1"},
                   {"titles", term},
                   {"prop", "info"}},
                  opt, reply, err)) {
        return out;
    }

    bool found = false;
    const JVal* query = reply.get("query");
    const JVal* pages = query ? query->get("pages") : nullptr;
    if (pages && pages->is_obj()) {
        for (const auto& kv : pages->obj) {
            const JVal& page = kv.second;
            if (page.get("missing") == nullptr) {
                std::string page_title = str_member(page, "title");
                if (!page_title.empty()) {
                    title = page_title;
                    found = true;
                    break;
                }
            }
        }
    }
    if (!found) {
        JVal search;
        if (!get_json("https://en.wikipedia.org/w/api.php",
                      {{"action", "query"},
                       {"format", "json"},
                       {"list", "search"},
                       {"srsearch", term},
                       {"srlimit", "1"}},
                      opt, search, err)) {
            return out;
        }
        const JVal* sq = search.get("query");
        const JVal* hits = sq ? sq->get("search") : nullptr;
        if (!hits || !hits->is_arr() || hits->arr.empty()) return out;
        title = str_member(hits->arr[0], "title");
        if (title.empty()) return out;
    }

    std::string slug = replace_all(title, " ", "_");
    std::string end = utc_date_compact(today_days());
    std::string start = utc_date_compact(today_days() - 400);
    std::string url =
        "https://wikimedia.org/api/rest_v1/metrics/pageviews/per-article/"
        "en.wikipedia/all-access/user/" +
        url_encode(slug) + "/daily/" + start + "/" + end;

    HttpOptions views_opt;
    views_opt.use_cache = false;
    views_opt.attempts = 1;
    views_opt.user_agent = "StockLens/1.0 (desktop research helper)";
    std::string body;
    std::string view_error;
    int status = 0;
    if (!http_get(url, {}, views_opt, body, view_error, &status) || status != 200)
        return out;

    JVal data;
    if (!parse_json(body, data, nullptr)) return out;
    const JVal* items = data.get("items");
    if (!items || !items->is_arr()) return out;
    for (const JVal& item : items->arr) {
        std::string stamp = item.get("timestamp") ? item.get("timestamp")->as_str("") : "";
        if (stamp.size() < 8) continue;
        std::string day =
            stamp.substr(0, 4) + "-" + stamp.substr(4, 2) + "-" + stamp.substr(6, 2);
        out[day] = num_member(item, "views", 0.0);
    }
    return out;
}

DailyResult get_gdelt_daily(const std::string& term, const std::string& ticker) {
    DailyResult out;
    std::string query = gdelt_phrase(term) + " sourcelang:english";
    auto tone = timeline_points(gdelt_request(
        {{"query", query}, {"mode", "timelinetone"}, {"format", "json"},
         {"timespan", "1y"}},
        "gdelt:tone:" + term + ":1y", 3));
    auto vol = timeline_points(gdelt_request(
        {{"query", query}, {"mode", "timelinevolraw"}, {"format", "json"},
         {"timespan", "1y"}},
        "gdelt:vol:" + term + ":1y", 3));

    if (tone.empty() && fast_mode()) {
        // Quick scan: do not spend more time on a busy service.
        out.notes.push_back("GDELT was not available for the quick scan.");
        return out;
    }
    if (tone.empty() && !ticker.empty() && ticker != term) {
        out.notes.push_back("GDELT returned nothing for '" + term +
                            "'; the ticker was used instead.");
        query = ticker + " sourcelang:english";
        tone = timeline_points(gdelt_request(
            {{"query", query}, {"mode", "timelinetone"}, {"format", "json"},
             {"timespan", "1y"}},
            "gdelt:tone:" + ticker + ":1y", 3));
        vol = timeline_points(gdelt_request(
            {{"query", query}, {"mode", "timelinevolraw"}, {"format", "json"},
             {"timespan", "1y"}},
            "gdelt:vol:" + ticker + ":1y", 3));
    }

    for (const auto& kv : tone) out.daily[kv.first].tone = kv.second;
    for (const auto& kv : vol) out.daily[kv.first].vol = kv.second;

    if (tone.empty()) {
        out.notes.push_back(
            "GDELT refused or timed out, so there is no news-tone history this "
            "run. Try again in a minute; results are cached when it works.");
    }
    if (!tone.empty() && vol.empty() && !fast_mode()) {
        out.notes.push_back(
            "GDELT returned tone but not article counts, so public attention is "
            "measured with Wikipedia page views instead.");
        auto wiki = get_wikipedia_attention(term);
        if (!wiki.empty()) {
            for (const auto& kv : wiki) {
                NewsDay& day = out.daily[kv.first];
                if (!day.vol) day.vol = kv.second;
            }
            out.wiki = true;
        }
    }
    return out;
}

bool whole_word(const std::string& low, const std::string& word, bool alnum) {
    if (word.empty()) return false;
    size_t pos = 0;
    while ((pos = low.find(word, pos)) != std::string::npos) {
        bool left_ok = true, right_ok = true;
        if (pos > 0) {
            unsigned char c = (unsigned char)low[pos - 1];
            bool bad = alnum ? (std::isalnum(c) != 0)
                             : (c >= 'a' && c <= 'z');
            if (bad) left_ok = false;
        }
        size_t after = pos + word.size();
        if (after < low.size()) {
            unsigned char c = (unsigned char)low[after];
            bool bad = alnum ? (std::isalnum(c) != 0)
                             : (c >= 'a' && c <= 'z');
            if (bad) right_ok = false;
        }
        if (left_ok && right_ok) return true;
        pos += word.size();
    }
    return false;
}

bool relevant_title(const std::string& title, const std::string& term,
                    const std::string& ticker) {
    std::string low = to_lower(title);
    if (low.empty()) return false;
    std::string tick = to_lower(ticker);
    if (tick.size() >= 3) {
        if (low.find(tick) != std::string::npos) return true;
        if (!term.empty() && low.find(to_lower(term)) != std::string::npos)
            return true;
    } else if (!tick.empty() && whole_word(low, tick, true)) {
        // Short tickers (AI, ON, IT) would otherwise match almost every title.
        return true;
    }

    std::string brand;
    std::string cleaned = replace_all(term, ",", " ");
    std::istringstream stream(cleaned);
    std::string token;
    while (stream >> token) {
        token = strip_chars(to_lower(token), ".,;:()[]'\"");
        if (token.size() >= 3 && kNameStopwords.find(token) == kNameStopwords.end()) {
            brand = token;
            break;
        }
    }
    if (brand.empty() || brand.size() < 4) return false;
    return whole_word(low, brand, false);
}

std::vector<Headline> get_gdelt_articles(const std::string& term,
                                         const std::string& ticker) {
    std::vector<Headline> items;
    auto data = gdelt_request(
        {{"query", gdelt_phrase(term) + " sourcelang:english"},
         {"mode", "artlist"},
         {"format", "json"},
         {"maxrecords", "250"},
         {"timespan", "1m"},
         {"sort", "datedesc"}},
        "gdelt:art:" + term + ":1m", 2);
    const JVal* articles = data ? data->get("articles") : nullptr;
    if ((!articles || !articles->is_arr() || articles->arr.empty()) &&
        !ticker.empty() && ticker != term) {
        data = gdelt_request(
            {{"query", ticker + " sourcelang:english"},
             {"mode", "artlist"},
             {"format", "json"},
             {"maxrecords", "250"},
             {"timespan", "1m"},
             {"sort", "datedesc"}},
            "gdelt:art:" + ticker + ":1m", 2);
        articles = data ? data->get("articles") : nullptr;
    }
    if (!articles || !articles->is_arr()) return items;

    for (const JVal& article : articles->arr) {
        std::string title = str_member(article, "title");
        if (!relevant_title(title, term, ticker)) continue;
        std::string raw = str_member(article, "seendate");
        Headline h;
        h.title = title;
        h.url = str_member(article, "url");
        h.date = raw.size() >= 8
                     ? raw.substr(0, 4) + "-" + raw.substr(4, 2) + "-" + raw.substr(6, 2)
                     : "";
        h.domain = str_member(article, "domain");
        h.source = "GDELT";
        h.language = str_member(article, "language");
        if (!h.title.empty() && !h.url.empty()) items.push_back(h);
    }
    return items;
}

// --------------------------------------------------------------------------
// Reddit: PullPush and Arctic Shift
// --------------------------------------------------------------------------
struct RedditResult {
    std::vector<RedditPost> posts;
    std::vector<std::string> notes;
};

std::optional<RedditPost> post_record(const JVal& item, const std::string& sub) {
    std::string title = trim(str_member(item, "title"));
    if (title.empty()) return std::nullopt;
    if (to_lower(title).find("daily discussion") != std::string::npos)
        return std::nullopt;

    std::string permalink = str_member(item, "permalink");
    std::string link;
    if (starts_with(permalink, "/")) {
        link = "https://www.reddit.com" + permalink;
    } else {
        std::string id = str_member(item, "id");
        link = "https://www.reddit.com/r/" + sub + "/comments/" + id + "/";
    }

    const JVal* created = item.get("created_utc");
    if (!created) return std::nullopt;
    double stamp = 0.0;
    if (created->is_num()) {
        stamp = created->num;
    } else if (created->is_str()) {
        try {
            stamp = std::stod(created->str);
        } catch (...) {
            return std::nullopt;
        }
    } else {
        return std::nullopt;
    }
    if (stamp <= 0.0) return std::nullopt;
    RedditPost post;
    post.title = title;
    post.url = link;
    post.subreddit = "r/" + sub;
    post.date = date_from_epoch(stamp);
    post.score = (long long)num_member(item, "score", 0.0);
    post.comments = (long long)num_member(item, "num_comments", 0.0);
    post.text = str_member(item, "selftext").substr(0, 400);
    return post;
}

RedditResult get_reddit(const std::string& ticker) {
    RedditResult out;
    std::vector<RedditPost> posts;
    bool ok_pullpush = false;
    bool ok_arctic = false;
    int failed = 0;

    long long after_epoch = (long long)(now_seconds() - 120.0 * 86400.0);
    std::string after_arctic = iso_from_days(today_days() - 45);

    bool pullpush_dead = false;
    for (const char* sub : kRedditSubs) {
        if (!pullpush_dead) {
            HttpOptions pull;
            pull.cache_key = std::string("pullpush:") + ticker + ":" + sub;
            pull.cache_ttl = 900;
            pull.attempts = 1;
            pull.timeout_seconds = 12;
            pull.wait_seconds = 2.0;
            JVal data;
            std::string err;
            if (get_json("https://api.pullpush.io/reddit/search/submission/",
                         {{"title", ticker},
                          {"subreddit", sub},
                          {"size", "100"},
                          {"sort", "desc"},
                          {"after", std::to_string(after_epoch)}},
                         pull, data, err)) {
                const JVal* rows = data.get("data");
                if (rows && rows->is_arr()) {
                    for (const JVal& item : rows->arr) {
                        auto record = post_record(item, sub);
                        if (record) posts.push_back(*record);
                    }
                }
                ok_pullpush = true;
            } else {
                ++failed;
                pullpush_dead = true;
            }
        }

        HttpOptions arctic;
        arctic.cache_key = std::string("arctic:") + ticker + ":" + sub;
        arctic.cache_ttl = 900;
        arctic.attempts = 1;
        arctic.timeout_seconds = 12;
        JVal arctic_data;
        std::string arctic_error;
        if (get_json("https://arctic-shift.photon-reddit.com/api/posts/search",
                     {{"subreddit", sub},
                      {"query", ticker},
                      {"after", after_arctic},
                      {"limit", "100"},
                      {"sort", "desc"},
                      {"fields", "id,title,selftext,created_utc,score,num_comments,subreddit"}},
                     arctic, arctic_data, arctic_error)) {
            const JVal* rows = arctic_data.get("data");
            if (rows && rows->is_arr()) {
                for (const JVal& item : rows->arr) {
                    auto record = post_record(item, sub);
                    if (record) posts.push_back(*record);
                }
            }
            ok_arctic = true;
        } else {
            ++failed;
        }
    }

    std::stable_sort(posts.begin(), posts.end(),
                     [](const RedditPost& a, const RedditPost& b) {
                         return a.date > b.date;
                     });
    std::set<std::string> seen;
    std::vector<RedditPost> unique;
    std::string tick_low = to_lower(ticker);
    for (const RedditPost& post : posts) {
        if (seen.count(post.url)) continue;
        if (to_lower(post.title).find(tick_low) == std::string::npos) continue;
        seen.insert(post.url);
        unique.push_back(post);
    }

    if (!ok_pullpush && !ok_arctic) {
        out.notes.push_back(
            "Both Reddit archives refused the request this run (they are free "
            "services that get overloaded).");
    } else if (failed > 0) {
        out.notes.push_back("Part of the Reddit lookup failed; the rest was used.");
    }
    if (unique.empty()) {
        out.notes.push_back("No Reddit posts mention this ticker in the available window.");
    } else {
        out.notes.push_back(
            "Reddit posts come from the public archives and can lag by weeks; the "
            "newest one here is from " +
            unique[0].date + ".");
    }
    if (unique.size() > 80) unique.resize(80);
    out.posts = std::move(unique);
    return out;
}

// --------------------------------------------------------------------------
// StockTwits
// --------------------------------------------------------------------------
SocialBlock get_stocktwits(const std::string& ticker) {
    SocialBlock out;
    out.url = "https://stocktwits.com/symbol/" + ticker;
    HttpOptions opt;
    opt.cache_key = "stocktwits:" + ticker;
    opt.cache_ttl = 600;
    opt.attempts = 1;
    opt.timeout_seconds = 12;
    opt.wait_seconds = 2.0;
    JVal data;
    std::string err;
    if (!get_json("https://api.stocktwits.com/api/2/streams/symbol/" +
                      url_encode(ticker) + ".json",
                  {}, opt, data, err)) {
        return out;
    }
    const JVal* messages = data.get("messages");
    if (!messages || !messages->is_arr()) return out;
    for (const JVal& message : messages->arr) {
        std::string body = trim(str_member(message, "body"));
        if (body.empty()) continue;
        TwitMsg msg;
        msg.body = body.substr(0, 400);
        std::string created = str_member(message, "created_at");
        msg.date = created.size() >= 10 ? created.substr(0, 10) : created;
        const JVal* entities = message.get("entities");
        const JVal* sentiment = entities ? entities->get("sentiment") : nullptr;
        if (sentiment) msg.sentiment = str_member(*sentiment, "basic");
        msg.url = out.url;
        const JVal* user = message.get("user");
        if (user) msg.user = str_member(*user, "username");
        out.messages.push_back(msg);
    }
    return out;
}

}  // namespace

// --------------------------------------------------------------------------
// Orchestration
// --------------------------------------------------------------------------
CollectResult collect(const std::string& raw_ticker,
                      const std::function<void(const std::string&)>& progress,
                      bool light) {
    const double started = now_seconds();
    std::string ticker = to_upper(trim(raw_ticker));
    while (!ticker.empty() && ticker[0] == '$') ticker.erase(ticker.begin());
    if (ticker.empty() || ticker.size() > 12) {
        throw std::runtime_error("Enter a ticker such as AAPL, MSFT or TSLA.");
    }

    auto report = [&progress](const std::string& message) {
        if (progress) progress(message);
    };

    report("Loading price history from Yahoo Finance...");
    Identity identity = get_identity(ticker);
    PriceBlock price_block;
    std::string price_error;
    if (!get_prices(ticker, "2y", true, 900, price_block, price_error)) {
        throw std::runtime_error("Could not load prices for " + ticker + ": " +
                                 price_error);
    }

    std::string term = identity.name.empty() ? ticker : identity.name;
    if (to_upper(term) == ticker) {
        term = price_block.name.empty() ? ticker : price_block.name;
    }
    std::string name = !identity.name.empty()
                           ? identity.name
                           : (!price_block.name.empty() ? price_block.name : ticker);

    report("Found " + name + (name.empty() || name.back() != '.' ? ". " : " ") +
           "Reading news tone for the past year (GDELT)...");

    DailyResult gdelt;
    Edgar edgar;
    std::vector<Headline> yahoo_news;
    SocialBlock stocktwits;
    stocktwits.url = "https://stocktwits.com/symbol/" + ticker;
    RedditResult reddit;
    std::vector<PriceDay> spy;

    std::vector<std::thread> threads;
    // Worker threads do not inherit quick mode, so pass it on by hand.
    const bool quick = fast_mode();
    auto inherit_quick = [quick]() {
        if (quick) set_fast_mode(true);
    };
    threads.emplace_back([&] {
        inherit_quick();
        try {
            gdelt = get_gdelt_daily(term, ticker);
        } catch (...) {
            gdelt = DailyResult();
        }
    });
    threads.emplace_back([&] {
        inherit_quick();
        try {
            edgar = get_edgar(ticker);
        } catch (...) {
            edgar = Edgar();
            edgar.note = "The SEC filing list could not be read; earnings dates are unknown.";
        }
    });
    if (!light) {
        threads.emplace_back([&] {
        inherit_quick();
            try {
                yahoo_news = get_yahoo_news(ticker);
            } catch (...) {
                yahoo_news.clear();
            }
        });
        threads.emplace_back([&] {
        inherit_quick();
            try {
                stocktwits = get_stocktwits(ticker);
            } catch (...) {
                stocktwits = SocialBlock();
                stocktwits.url = "https://stocktwits.com/symbol/" + ticker;
            }
        });
        threads.emplace_back([&] {
        inherit_quick();
            try {
                reddit = get_reddit(ticker);
            } catch (...) {
                reddit = RedditResult();
            }
        });
    }
    // SPY is needed by the trained verdict model even in light scan mode.
    threads.emplace_back([&] {
        inherit_quick();
        try {
            auto prices = etf_prices("SPY");
            if (prices) spy = *prices;
        } catch (...) {
            spy.clear();
        }
    });
    report("Fetching recent headlines and social posts...");
    for (std::thread& thread : threads) thread.join();

    if (stop_requested()) throw std::runtime_error("Stopped.");

    // The sector fund is read in light mode too, so the watchlist can show it.
    SectorBlock sector;
    bool have_sector = false;
    {
        auto picked = sector_for(edgar.sic, price_block.prices, edgar.sic_desc);
        if (picked) {
            sector = *picked;
            have_sector = true;
        }
    }

    std::vector<std::string> notes = gdelt.notes;
    notes.insert(notes.end(), reddit.notes.begin(), reddit.notes.end());
    if (!edgar.note.empty()) notes.push_back(edgar.note);
    if (spy.empty()) {
        notes.push_back(
            "The market benchmark (SPY) could not be loaded, so the trained "
            "verdict model and the market comparison are missing this run.");
    }
    if (!light && !have_sector) {
        notes.push_back(
            "No sector fund could be picked (the SEC industry code is missing or "
            "no fund covers it), so only the market comparison is shown.");
    }

    std::vector<Headline> gdelt_news;
    if (!light) {
        if (now_seconds() - started < 150.0) {
            report("Fetching recent articles (GDELT)...");
            gdelt_news = get_gdelt_articles(term, ticker);
        } else {
            notes.push_back(
                "Skipped the extra GDELT headline call to keep the run short; "
                "Yahoo headlines are still included.");
        }
    }

    std::vector<Headline> headlines;
    std::set<std::string> seen_titles;
    for (const auto& list : {std::cref(gdelt_news), std::cref(yahoo_news)}) {
        for (const Headline& item : list.get()) {
            std::string title = trim(item.title);
            if (title.empty()) continue;
            std::string key = to_lower(title);
            if (key.size() > 90) key.resize(90);
            if (!seen_titles.insert(key).second) continue;
            headlines.push_back(item);
        }
    }
    std::stable_sort(headlines.begin(), headlines.end(),
                     [](const Headline& a, const Headline& b) {
                         return a.date > b.date;
                     });
    if (headlines.size() > 120) headlines.resize(120);

    std::string sector_detail;
    if (have_sector) {
        sector_detail = sector.ticker + " for SEC code " +
                        std::to_string(sector.sic.value_or(0));
        if (sector.corr) sector_detail += ", fit " + fmt_fixed(*sector.corr, 2);
    } else {
        sector_detail = "no match for the SEC industry code";
    }

    CollectResult out;
    out.ticker = ticker;
    out.name = name;
    out.exchange = identity.exchange;
    out.sector = !identity.sector.empty() ? identity.sector : edgar.sic_desc;
    out.industry = identity.industry;
    out.currency = price_block.currency.empty() ? "USD" : price_block.currency;
    out.prices = std::move(price_block.prices);

    for (const auto& kv : gdelt.daily) {
        if (!starts_with(kv.first, "__")) out.news_daily[kv.first] = kv.second;
    }
    out.attention_proxy = gdelt.wiki ? "wikipedia" : "gdelt";
    out.headlines = std::move(headlines);
    out.reddit = std::move(reddit.posts);
    out.stocktwits = std::move(stocktwits);
    out.benchmark = std::move(spy);
    out.sector_block = sector;
    out.earnings = std::move(edgar.dates);
    out.notes = std::move(notes);

    out.sources.push_back(
        {"Yahoo Finance", "ok",
         std::to_string(out.prices.size()) + " daily price bars"});
    out.sources.push_back(
        {"GDELT news tone", out.news_daily.empty() ? "missing" : "ok",
         std::to_string(out.news_daily.size()) + " days of tone/volume"});
    out.sources.push_back(
        {"Market benchmark (SPY)", out.benchmark.empty() ? "missing" : "ok",
         std::to_string(out.benchmark.size()) + " days"});
    out.sources.push_back(
        {"Sector ETF", have_sector ? "ok" : "missing", sector_detail});
    out.sources.push_back(
        {"SEC EDGAR earnings dates", out.earnings.empty() ? "missing" : "ok",
         out.earnings.empty() ? (edgar.note.empty() ? "none" : edgar.note)
                              : std::to_string(out.earnings.size()) + " result filings"});
    out.sources.push_back(
        {"GDELT headlines", gdelt_news.empty() ? "empty" : "ok",
         std::to_string(gdelt_news.size()) + " articles"});
    out.sources.push_back(
        {"Yahoo headlines", yahoo_news.empty() ? "empty" : "ok",
         std::to_string(yahoo_news.size()) + " articles"});
    out.sources.push_back(
        {"Reddit (PullPush + Arctic Shift)", out.reddit.empty() ? "empty" : "ok",
         std::to_string(out.reddit.size()) + " posts"});
    out.sources.push_back(
        {"StockTwits", out.stocktwits.messages.empty() ? "empty" : "ok",
         std::to_string(out.stocktwits.messages.size()) + " messages"});
    return out;
}

}  // namespace sl
