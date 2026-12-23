// StockLens native core: shared data types and small helpers.
// No Windows headers here, so every module compiles as plain C++17.
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace sl {

// --------------------------------------------------------------------------
// Data types
// --------------------------------------------------------------------------

struct PriceDay {
    std::string date;   // YYYY-MM-DD
    double close = 0.0;
    double volume = 0.0;   // shares traded that day; 0 when unknown
};

struct NewsDay {
    std::optional<double> tone;
    std::optional<double> vol;
};

using NewsDaily = std::map<std::string, NewsDay>;

struct Headline {
    std::string title;
    std::string url;
    std::string date;
    std::string domain;
    std::string source;
    std::string language;
};

struct RedditPost {
    std::string title;
    std::string url;
    std::string subreddit;
    std::string date;
    std::string text;
    long long score = 0;
    long long comments = 0;
};

struct TwitMsg {
    std::string body;
    std::string date;
    std::string sentiment;   // "Bullish", "Bearish" or empty
    std::string url;
    std::string user;
};

struct SocialBlock {
    std::vector<TwitMsg> messages;
    std::string url;
};

struct SectorBlock {
    bool ok = false;
    std::string ticker;
    std::optional<double> corr;
    std::vector<PriceDay> prices;
    std::optional<int> sic;
    std::string sic_desc;
};

struct SourceStatus {
    std::string name;
    std::string status;
    std::string detail;
};

struct CollectResult {
    std::string ticker;
    std::string name;
    std::string exchange;
    std::string sector;
    std::string industry;
    std::string currency = "USD";
    std::vector<PriceDay> prices;
    NewsDaily news_daily;
    std::string attention_proxy = "gdelt";
    std::vector<Headline> headlines;
    std::vector<RedditPost> reddit;
    SocialBlock stocktwits;
    std::vector<PriceDay> benchmark;   // SPY bars, empty when missing
    SectorBlock sector_block;
    std::vector<std::string> earnings;
    std::vector<SourceStatus> sources;
    std::vector<std::string> notes;
};

// --------------------------------------------------------------------------
// Analysis types
// --------------------------------------------------------------------------

struct DayRow {
    std::string date;
    double close = 0.0;
    std::optional<double> ret1;
    std::optional<double> mom20;
    std::optional<double> vola20;
    std::optional<double> tone;
    std::optional<double> tone5;
    std::optional<double> vol;
    std::optional<double> volz;
    std::optional<double> fwd1;
    std::optional<double> fwd5;
    std::optional<double> fwd20;
};

struct Analog {
    std::string date;
    double distance = 0.0;
    std::optional<double> tone;
    double volz = 0.0;
    double mom20 = 0.0;
    std::optional<double> ret1;
    std::optional<double> fwd1;
    std::optional<double> fwd5;
    std::optional<double> fwd20;
};

struct Stats {
    bool ok = false;
    int n = 0;
    double median = 0.0;
    double mean = 0.0;
    double win = 0.0;    // share above zero, 0..1
    double p25 = 0.0;
    double p75 = 0.0;
    double best = 0.0;
    double worst = 0.0;
};

struct SocialSummary {
    bool ok = false;
    double score = 0.0;
    double lexicon = 0.0;
    int bull = 0;
    int bear = 0;
    int tagged = 0;
    int posts = 0;
    int twits = 0;
    std::string line = "No social data.";
};

// Result of the silent-scan rule: should the app tell the user about this?
struct Signal {
    bool fire = false;
    double score = 0.0;   // 0..100
    std::string title;    // notification title
    std::string detail;   // one-line reason
};

// One day of the trained-model score history for a ticker.
struct VerdictPoint {
    std::string date;
    double p = 0.0;       // chance to beat SPY over the next 5 trading days, 0..1
    std::string label;    // Buy, Leans up or No clear edge
};

// One saved alert from the silent scan or the CLI scan, with the outcome
// filled in later once 5 trading days have passed.
struct SignalLogEntry {
    long long unix = 0;
    std::string date;        // last price date of the signal
    std::string ticker;
    std::string label;
    std::string confidence;
    double score = 0.0;      // alert score 0..100
    double model_p = 0.0;    // model chance to beat SPY, 0..1
    double price = 0.0;      // close on the signal date
    std::string source;      // "scan" or "cli"
    std::string result_date; // date 5 trading days later
    std::optional<double> result_5d;  // stock move, percent
    std::optional<double> spy_5d;     // SPY move over the same days, percent
};

// One open paper-trading position (no real money).
struct PaperPosition {
    std::string ticker;
    std::string entry_date;
    double entry_price = 0.0;
    std::string label;
    double model_p = 0.0;
    std::optional<double> spy_entry;
    std::string last_date;
    double last_price = 0.0;
    std::optional<double> spy_last;
};

struct Result {
    std::string ticker;
    std::string name;
    std::string as_of;
    double price = 0.0;
    std::optional<double> change_1d;
    std::optional<double> change_20d;
    std::optional<double> change_1y;
    std::optional<double> news_tone_today;
    std::optional<double> news_tone_avg;
    std::optional<double> news_volume_today;
    std::optional<double> news_volume_z;
    int analog_count = 0;
    std::vector<Analog> analogs;
    std::map<int, Stats> analog_stats;
    std::map<int, Stats> baseline_stats;
    std::map<int, Stats> spike_stats;
    int spike_count = 0;
    double tilt = 0.0;
    bool model_ok = false;         // true when the trained verdict model ran
    double model_score = 0.0;      // trained model: chance to beat SPY in 5 days, 0..1
    std::string label = "No clear edge";
    std::string confidence = "Low";
    std::vector<std::string> reasons;
    SocialSummary social;
    std::vector<Headline> headlines;
    std::vector<RedditPost> reddit;
    std::vector<std::string> warnings;
    std::string benchmark_ticker;
    std::map<int, Stats> excess_stats;
    std::map<int, Stats> excess_baseline;
    std::string sector_ticker;
    std::optional<double> sector_corr;
    std::optional<int> sector_sic;
    std::string sector_name;
    std::map<int, Stats> sector_excess_stats;
    std::optional<double> sector_change_20d;
    std::optional<double> edge_p;
    std::vector<std::string> earnings_dates;
    int earnings_blocked = 0;
    std::vector<VerdictPoint> verdict_history;  // last 60 trading days, oldest first
    std::optional<std::string> earnings_next_est;  // estimated next report date
    std::optional<int> earnings_days_away;         // calendar days after as_of
    bool earnings_soon = false;                    // estimated within 7 days
};

// --------------------------------------------------------------------------
// Module entry points
// --------------------------------------------------------------------------

// analysis.cpp
double lexical_sentiment(const std::string& text);
std::vector<DayRow> build_rows(const std::vector<PriceDay>& prices,
                               const NewsDaily& news_daily);
void add_volume_z(std::vector<DayRow>& rows, int window = 60);
Stats pct_stats(const std::vector<std::optional<double>>& values);
Stats pct_stats_d(const std::vector<double>& values);
Result analyze(const std::string& ticker, const std::string& name,
               const std::vector<PriceDay>& prices,
               const NewsDaily& news_daily,
               const std::vector<Headline>& headlines,
               const std::vector<RedditPost>& reddit,
               const SocialBlock& social,
               const std::vector<PriceDay>& benchmark_prices,
               const SectorBlock& sector,
               const std::vector<std::string>& earnings_dates);
Signal signal_for(const Result& r);
// Deployed model probability cuts (top 10% and top 5% of days).
double model_up_cut();
double model_buy_cut();
std::vector<VerdictPoint> verdict_history(const std::vector<PriceDay>& prices,
                                          const std::vector<PriceDay>& benchmark_prices,
                                          int max_days = 60,
                                          const std::vector<PriceDay>* sector_prices = nullptr);
// Estimates the next quarterly report date from past SEC filing dates.
// Returns the ISO date and sets days_away to calendar days after as_of.
std::optional<std::string> estimate_next_earnings(const std::vector<std::string>& filing_dates,
                                                  const std::string& as_of,
                                                  int* days_away = nullptr);

// Signal log and paper portfolio CSV helpers (plain text, no file I/O).
std::string signals_to_csv(const std::vector<SignalLogEntry>& entries);
std::vector<SignalLogEntry> signals_from_csv(const std::string& text);
std::string paper_to_csv(const std::vector<PaperPosition>& positions);
std::vector<PaperPosition> paper_from_csv(const std::string& text);
// Finds the close 5 trading days after signal_date and the matching SPY move.
// Returns false when the series does not reach that far yet.
bool signal_outcome(const std::vector<PriceDay>& prices,
                    const std::vector<PriceDay>& benchmark_prices,
                    const std::string& signal_date, double& result_5d,
                    double& spy_5d, std::string& result_date);

// report.cpp
std::string render_report(const Result& r, const CollectResult& meta);

// sim.cpp: data fetch, training diagnostics and walk-forward simulation
int cli_fetch_history(const std::vector<std::string>& args);
int cli_fetch_tone(const std::vector<std::string>& args);
int cli_simulate(const std::vector<std::string>& args);
int cli_train_loop(const std::vector<std::string>& args);

// net.cpp / sources.cpp
CollectResult collect(const std::string& ticker,
                      const std::function<void(const std::string&)>& progress,
                      bool light = false);
void request_stop();
bool stop_requested();
void reset_stop();

// --------------------------------------------------------------------------
// Small helpers (header only)
// --------------------------------------------------------------------------

inline std::string to_lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

inline std::string to_upper(std::string s) {
    for (char& c : s) c = (char)std::toupper((unsigned char)c);
    return s;
}

inline std::string trim(std::string s) {
    size_t a = 0;
    while (a < s.size() && std::isspace((unsigned char)s[a])) ++a;
    size_t b = s.size();
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

inline bool starts_with(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

inline bool contains(const std::string& s, const std::string& p) {
    return s.find(p) != std::string::npos;
}

inline std::string replace_all(std::string s, const std::string& from, const std::string& to) {
    if (from.empty()) return s;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

// Howard Hinnant's civil date algorithms. Day 0 is 1970-01-01.
inline long long days_from_civil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153u * (m + (m > 2 ? -3u : 9u)) + 2u) / 5u + d - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return (long long)era * 146097LL + (long long)doe - 719468LL;
}

inline void civil_from_days(long long z, int& y, unsigned& m, unsigned& d) {
    z += 719468;
    const long long era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    y = (int)(yoe + era * 400);
    const unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    const unsigned mp = (5u * doy + 2u) / 153u;
    d = doy - (153u * mp + 2u) / 5u + 1u;
    m = mp + (mp < 10u ? 3u : (unsigned)-9);
    y += (m <= 2);
}

inline std::string iso_from_days(long long days) {
    int y = 1970;
    unsigned m = 1, d = 1;
    civil_from_days(days, y, m, d);
    char buf[24];
    std::snprintf(buf, sizeof buf, "%04d-%02u-%02u", y, m, d);
    return std::string(buf);
}

inline long long parse_iso_day(const std::string& s) {
    int y = 0;
    unsigned m = 0, d = 0;
    if (std::sscanf(s.c_str(), "%d-%u-%u", &y, &m, &d) != 3 || m < 1 || m > 12 ||
        d < 1 || d > 31)
        return -9000000000000000000LL;
    return days_from_civil(y, m, d);
}

inline long long today_days() {
    return (long long)(std::time(nullptr) / 86400LL);
}

inline std::string today_iso() {
    return iso_from_days(today_days());
}

inline std::string local_stamp() {
    std::time_t t = std::time(nullptr);
    std::tm tmv{};
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    char buf[40];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d", tmv.tm_year + 1900,
                  tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min);
    return std::string(buf);
}

inline std::string fmt_fixed(double v, int digits = 2) {
    char fmt[8];
    std::snprintf(fmt, sizeof fmt, "%%.%df", digits);
    char buf[80];
    std::snprintf(buf, sizeof buf, fmt, v);
    return std::string(buf);
}

inline std::string fmt_signed(double v, int digits = 2) {
    char fmt[8];
    std::snprintf(fmt, sizeof fmt, "%%+.%df", digits);
    char buf[80];
    std::snprintf(buf, sizeof buf, fmt, v);
    return std::string(buf);
}

inline std::string fmt_pct(const std::optional<double>& v, int digits = 2) {
    return v ? fmt_signed(*v, digits) + "%" : "n/a";
}

inline std::string fmt_num(const std::optional<double>& v, int digits = 2) {
    return v ? fmt_signed(*v, digits) : "n/a";
}

inline std::string fmt_pts(const std::optional<double>& v, int digits = 2) {
    return v ? fmt_signed(*v, digits) + " pts" : "n/a";
}

inline std::string fmt_money(double v, int digits = 2) {
    bool neg = v < 0;
    std::string raw = fmt_fixed(std::fabs(v), digits);
    std::string ip = raw;
    std::string fp;
    size_t dot = raw.find('.');
    if (dot != std::string::npos) {
        ip = raw.substr(0, dot);
        fp = raw.substr(dot);
    }
    std::string out;
    int count = 0;
    for (int i = (int)ip.size() - 1; i >= 0; --i) {
        out.push_back(ip[(size_t)i]);
        if (++count % 3 == 0 && i > 0) out.push_back(',');
    }
    std::reverse(out.begin(), out.end());
    return (neg ? "-" : "") + out + fp;
}

inline const Stats* find_stats(const std::map<int, Stats>& m, int h) {
    auto it = m.find(h);
    return it == m.end() || !it->second.ok ? nullptr : &it->second;
}

}  // namespace sl
