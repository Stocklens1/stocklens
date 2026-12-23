// StockLens statistical core: C++17 port of analysis.py.
//
// Nothing here touches the network. It turns price history and daily news
// tone into features, finds past days that looked like today, and measures
// what happened next.

#include "core.h"

#include <random>
#include <stdexcept>
#include <utility>

namespace sl {
namespace {

constexpr long long BAD_DAY = -9000000000000000000LL;

// --------------------------------------------------------------------------
// Sentiment lexicon (same words and weights as the Python version)
// --------------------------------------------------------------------------

struct WordWeight {
    const char* word;
    double weight;
};

const WordWeight BULL_WORDS[] = {
    {"beat", 1.0}, {"beats", 1.0}, {"upgrade", 1.5}, {"upgraded", 1.5},
    {"buy", 1.0}, {"bullish", 2.0}, {"calls", 1.0}, {"long", 0.8},
    {"moon", 2.0}, {"ripped", 1.5}, {"rally", 1.2}, {"record", 0.8},
    {"surge", 1.2}, {"soar", 1.2}, {"soars", 1.2}, {"gain", 0.8},
    {"gains", 0.8}, {"growth", 0.6}, {"strong", 0.7}, {"outperform", 1.2},
    {"undervalued", 1.0}, {"breakout", 1.2}, {"bull", 1.5}, {"green", 0.8},
    {"profit", 0.6}, {"upside", 0.9}, {"win", 0.7}, {"wins", 0.7},
    {"support", 0.4}, {"beat expectations", 1.5}, {"buyback", 0.8},
    {"dividend", 0.5}, {"buying", 0.8}, {"accumulate", 1.0},
    {"higher", 0.7}, {"top pick", 1.2}, {"squeeze", 1.3},
    {"tendies", 1.5}, {"hodl", 1.0}, {"diamond hands", 1.5},
};

const WordWeight BEAR_WORDS[] = {
    {"miss", 1.0}, {"misses", 1.0}, {"downgrade", 1.5}, {"downgraded", 1.5},
    {"sell", 1.0}, {"selloff", 1.5}, {"bearish", 2.0}, {"short", 1.0},
    {"puts", 1.0}, {"crash", 2.0}, {"plunge", 1.5}, {"plunges", 1.5},
    {"drop", 0.9}, {"drops", 0.9}, {"fall", 0.8}, {"falls", 0.8},
    {"slump", 1.2}, {"tumble", 1.2}, {"tumbles", 1.2}, {"weak", 0.8},
    {"loss", 1.0}, {"losses", 1.0}, {"lawsuit", 0.9}, {"investigation", 1.0},
    {"recall", 1.0}, {"layoffs", 1.0}, {"overvalued", 1.0}, {"risk", 0.5},
    {"warning", 1.0}, {"warns", 1.0}, {"cut", 1.0}, {"cuts", 1.0},
    {"lower", 0.7}, {"downside", 0.9}, {"bear", 1.5}, {"red", 0.8},
    {"bankruptcy", 2.0}, {"fraud", 2.0}, {"delisting", 1.8},
    {"dilution", 1.2}, {"overbought", 0.8}, {"bag holders", 1.2},
    {"bagholders", 1.2}, {"dump", 1.2}, {"dumping", 1.2},
    {"recession", 1.2}, {"slashing", 1.0}, {"plummet", 1.5},
    {"plummets", 1.5},
};

// Whole-word count. A letter next to the term stops a match, so "red" does
// not fire inside "predicted". Multi-word entries match as one phrase.
int count_term(const std::string& low, const std::string& term) {
    if (term.empty()) return 0;
    int count = 0;
    size_t pos = 0;
    const size_t len = term.size();
    while (count < 3 && pos + len <= low.size()) {
        size_t at = low.find(term, pos);
        if (at == std::string::npos) break;
        const size_t end = at + len;
        const bool left_ok =
            at == 0 || !(low[at - 1] >= 'a' && low[at - 1] <= 'z');
        const bool right_ok =
            end >= low.size() || !(low[end] >= 'a' && low[end] <= 'z');
        if (left_ok && right_ok) ++count;
        pos = end;
    }
    return count;
}

// --------------------------------------------------------------------------
// Small numeric helpers
// --------------------------------------------------------------------------

double mean_v(const std::vector<double>& v) {
    double sum = 0.0;
    for (double x : v) sum += x;
    return sum / (double)v.size();
}

std::optional<double> mean_opt(const std::vector<double>& v) {
    if (v.empty()) return std::nullopt;
    return mean_v(v);
}

std::optional<double> fwd_of(const DayRow& r, int h) {
    if (h == 1) return r.fwd1;
    if (h == 5) return r.fwd5;
    return r.fwd20;
}

std::optional<double> fwd_of(const Analog& a, int h) {
    if (h == 1) return a.fwd1;
    if (h == 5) return a.fwd5;
    return a.fwd20;
}

// --------------------------------------------------------------------------
// Feature matching
// --------------------------------------------------------------------------

constexpr int FEATURE_COUNT = 4;
const double FEATURE_WEIGHTS[FEATURE_COUNT] = {1.0, 1.0, 0.7, 0.5};
const double WEIGHT_SUM = 1.0 + 1.0 + 0.7 + 0.5;

struct Current {
    double tone5;
    double volz;
    double mom20;
    double vola20;
};

std::optional<double> feature_value(const DayRow& r, int f) {
    switch (f) {
        case 0: return r.tone5;
        case 1: return r.volz;
        case 2: return r.mom20;
        default: return r.vola20;
    }
}

double current_value(const Current& c, int f) {
    switch (f) {
        case 0: return c.tone5;
        case 1: return c.volz;
        case 2: return c.mom20;
        default: return c.vola20;
    }
}

struct Candidate {
    double distance;
    size_t pos;
};

struct MarketStat {
    double mu;
    double sd;
};

void find_analogs(const std::vector<DayRow>& rows, const Current& current, int k,
                  int min_gap, const std::vector<std::string>& earnings,
                  std::vector<Analog>& out, double& avg_dist, int& blocked) {
    out.clear();
    avg_dist = 0.0;
    blocked = 0;

    std::vector<std::pair<size_t, const DayRow*>> indexed;
    for (size_t i = 0; i < rows.size(); ++i) {
        bool all = true;
        for (int f = 0; f < FEATURE_COUNT; ++f) {
            if (!feature_value(rows[i], f)) {
                all = false;
                break;
            }
        }
        if (all) indexed.push_back({i, &rows[i]});
    }
    if (indexed.size() < 30) return;

    MarketStat stats[FEATURE_COUNT];
    for (int f = 0; f < FEATURE_COUNT; ++f) {
        std::vector<double> vals;
        vals.reserve(indexed.size());
        for (const auto& item : indexed) vals.push_back(*feature_value(*item.second, f));
        if (vals.size() < 5) return;
        const double mu = mean_v(vals);
        double ss = 0.0;
        for (double v : vals) ss += (v - mu) * (v - mu);
        const double sd = std::sqrt(ss / (double)(vals.size() - 1));
        stats[f] = {mu, sd == 0.0 ? 1.0 : sd};
    }

    double cur_z[FEATURE_COUNT];
    for (int f = 0; f < FEATURE_COUNT; ++f) {
        cur_z[f] = (current_value(current, f) - stats[f].mu) / stats[f].sd;
    }

    std::vector<Candidate> candidates;
    candidates.reserve(indexed.size());
    for (size_t pos = 0; pos < indexed.size(); ++pos) {
        const size_t index = indexed[pos].first;
        const DayRow& row = *indexed[pos].second;
        if (!row.fwd20) continue;

        if (!earnings.empty()) {
            const size_t end_index = std::min(index + 20, rows.size() - 1);
            const std::string& end = rows[end_index].date;
            auto it = std::upper_bound(earnings.begin(), earnings.end(), end);
            if (it != earnings.begin()) {
                --it;
                if (*it >= row.date) {
                    ++blocked;
                    continue;
                }
            }
        }

        double sum = 0.0;
        for (int f = 0; f < FEATURE_COUNT; ++f) {
            const double z = (*feature_value(row, f) - stats[f].mu) / stats[f].sd;
            const double diff = z - cur_z[f];
            sum += FEATURE_WEIGHTS[f] * diff * diff;
        }
        candidates.push_back({std::sqrt(sum / WEIGHT_SUM), pos});
    }

    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const Candidate& a, const Candidate& b) {
                         return a.distance < b.distance;
                     });

    std::vector<size_t> used;
    for (const Candidate& c : candidates) {
        bool too_close = false;
        for (size_t u : used) {
            const long long gap = (long long)c.pos - (long long)u;
            if (std::llabs(gap) < (long long)min_gap) {
                too_close = true;
                break;
            }
        }
        if (too_close) continue;
        used.push_back(c.pos);

        const DayRow& row = *indexed[c.pos].second;
        Analog a;
        a.date = row.date;
        a.distance = c.distance;
        a.tone = row.tone;
        a.volz = row.volz.value_or(0.0);
        a.mom20 = row.mom20.value_or(0.0);
        a.ret1 = row.ret1;
        a.fwd1 = row.fwd1;
        a.fwd5 = row.fwd5;
        a.fwd20 = row.fwd20;
        out.push_back(a);
        if ((int)out.size() >= k) break;
    }

    if (!out.empty()) {
        double sum = 0.0;
        for (const auto& a : out) sum += a.distance;
        avg_dist = sum / (double)out.size();
    }
}

// --------------------------------------------------------------------------
// Benchmark excess returns
// --------------------------------------------------------------------------

std::map<std::string, double> bench_returns(const std::vector<DayRow>& rows,
                                            const std::map<std::string, double>& closes,
                                            int horizon) {
    std::map<std::string, double> out;
    for (size_t i = 0; i < rows.size(); ++i) {
        const size_t j = i + (size_t)horizon;
        if (j >= rows.size()) break;
        auto start = closes.find(rows[i].date);
        auto end = closes.find(rows[j].date);
        if (start != closes.end() && end != closes.end() && start->second != 0.0 &&
            end->second != 0.0) {
            out[rows[i].date] = (end->second / start->second - 1.0) * 100.0;
        }
    }
    return out;
}

std::pair<Stats, Stats> excess_stats(const std::vector<DayRow>& rows,
                                     const std::vector<Analog>& analogs,
                                     const std::map<std::string, double>& closes,
                                     int horizon) {
    const auto market = bench_returns(rows, closes, horizon);
    if (market.empty()) return {};

    std::vector<std::optional<double>> matched;
    std::vector<std::optional<double>> baseline;
    for (const auto& a : analogs) {
        auto m = market.find(a.date);
        auto f = fwd_of(a, horizon);
        if (m != market.end() && f) matched.push_back(*f - m->second);
    }
    for (const auto& r : rows) {
        auto m = market.find(r.date);
        auto f = fwd_of(r, horizon);
        if (m != market.end() && f) baseline.push_back(*f - m->second);
    }
    return {pct_stats(matched), pct_stats(baseline)};
}

// --------------------------------------------------------------------------
// Shuffle test and tilt
// --------------------------------------------------------------------------

std::optional<double> shuffle_p(const std::vector<DayRow>& rows, int horizon, int k,
                                double observed, double base_mean, int trials = 600) {
    std::vector<double> vals;
    for (const auto& r : rows) {
        auto v = fwd_of(r, horizon);
        if (v) vals.push_back(*v);
    }
    if (k < 5 || vals.size() < 40 || (size_t)k > vals.size()) return std::nullopt;

    const double need = std::fabs(observed - base_mean);
    std::mt19937 rng(11u);
    std::vector<double> pool = vals;
    int hits = 0;
    for (int t = 0; t < trials; ++t) {
        std::shuffle(pool.begin(), pool.end(), rng);
        double sum = 0.0;
        for (int i = 0; i < k; ++i) sum += pool[(size_t)i];
        if (std::fabs(sum / (double)k - base_mean) >= need) ++hits;
    }
    return (hits + 1.0) / (double)(trials + 1);
}

double tilt_from_stats(const Stats& analog, const Stats* baseline, int n) {
    const double part_sign = std::max(-1.0, std::min(1.0, analog.median / 2.5));
    const double part_win = (analog.win - 0.5) * 2.0;
    const double base_med = baseline ? baseline->median : 0.0;
    const double base_win = baseline ? baseline->win : 0.5;
    const double part_edge =
        std::max(-1.0, std::min(1.0, (analog.median - base_med) / 2.5));
    const double part_win_edge =
        std::max(-1.0, std::min(1.0, (analog.win - base_win) * 4.0));
    const double raw = 0.35 * part_sign + 0.30 * part_win + 0.20 * part_edge +
                       0.15 * part_win_edge;
    const double shrink = std::min(1.0, (double)n / 15.0);
    return std::max(-1.0, std::min(1.0, raw * (0.55 + 0.45 * shrink)));
}

// --------------------------------------------------------------------------
// Trained verdict model (logistic regression)
// --------------------------------------------------------------------------
// Trained by `StockLens.exe --simulate` on 10 years of daily prices for 50
// liquid US stocks plus SPY: 2017-01 to 2024-09 for fitting (train + valid),
// with 8 further stocks held out completely for the final test. The target is
// "the stock beats SPY over the next 5 trading days". Features use only
// information known on the signal day. See simulation_report.md for the
// walk-forward results, trading costs and random-entry tests.
//
// A 15-hour search on 2026-12-22 (166,493 candidates, 139 development stocks)
// found a 3-input market-timing model that scored much higher on development
// folds, but it showed no reliable edge on the 8 unseen stocks (top 5% trades
// +0.13% net, 53.2% wins, luck p 0.28, against 56.2% wins, p 0.01 here). It was
// not applied; the weights and cuts below are unchanged. See
// marathon/final_report.md for that search.
struct ModelTerm {
    const char* name;   // feature name, same as native/sim.cpp and deploy_model.txt
    double mu;
    double sd;
    double w;
};

const ModelTerm kModel[] = {
    {"mom5", +0.422114, 4.855634, -0.04135094},
    {"mom20", +1.714480, 9.616232, -0.01057360},
    {"mom60", +5.124160, 16.777627, -0.04135221},
    {"rel20", +0.554913, 8.064826, -0.00341044},
    {"rel60", +1.632060, 14.581603, +0.00403784},
    {"dist200", +7.111014, 17.588679, +0.05735619},
    {"spy_above200", +0.806485, 0.395055, -0.02291938},
    {"spy_mom20", +1.159566, 4.819570, -0.01539009},
    {"range20", +0.141301, 0.717221, +0.01923615},
};
constexpr double kModelBias = +0.02807522;
constexpr double kModelBuyCut = 0.5299;   // top 5% cut of the deployed model
constexpr double kModelUpCut = 0.5231;    // top 10% cut of the deployed model
constexpr double kModelMedian = 0.5061;   // median score of the deployed model

// Sample standard deviation of the last count daily returns.
double model_sd(const std::vector<double>& r, size_t count) {
    if (r.size() < count || count < 2) return 0.0;
    double sum = 0.0;
    for (size_t k = r.size() - count; k < r.size(); ++k) sum += r[k];
    const double mu = sum / (double)count;
    double ss = 0.0;
    for (size_t k = r.size() - count; k < r.size(); ++k) {
        const double d = r[k] - mu;
        ss += d * d;
    }
    return std::sqrt(ss / (double)(count - 1));
}

// Simple average-gain / average-loss RSI over the last count returns.
double model_rsi(const std::vector<double>& r, size_t count) {
    if (r.size() < count + 1) return 50.0;
    double g = 0.0, l = 0.0;
    for (size_t k = r.size() - count; k < r.size(); ++k) {
        if (r[k] > 0.0)
            g += r[k];
        else
            l -= r[k];
    }
    return (g + l) > 0.0 ? 100.0 * g / (g + l) : 50.0;
}

// Builds every feature the trainer can deploy from adjusted daily closes,
// volume, SPY closes and (optionally) the sector fund closes. A feature is
// present only when the history is long enough. Formulas mirror
// build_features() and build_rows() in native/sim.cpp. The app needs about one
// year of bars for all of them; it normally keeps two years. Sector features
// use the last sector bar on or before the stock's last day, so no future bar
// can enter the score.
void model_features(const std::vector<PriceDay>& prices,
                    const std::vector<PriceDay>& benchmark_prices,
                    std::map<std::string, double>& f,
                    const std::vector<PriceDay>* sector_prices = nullptr) {
    f.clear();
    const size_t n = prices.size();
    if (n < 2) return;
    const double c = prices[n - 1].close;
    if (c <= 0.0) return;
    std::vector<double> r(n, 0.0);
    for (size_t k = 1; k < n; ++k) {
        if (prices[k].close <= 0.0 || prices[k - 1].close <= 0.0) return;
        r[k] = prices[k].close / prices[k - 1].close - 1.0;
    }
    const double ann = std::sqrt(252.0) * 100.0;
    auto pct_back = [&](size_t back) -> double {
        const double base = prices[n - 1 - back].close;
        return base > 0.0 ? (c / base - 1.0) * 100.0 : 0.0;
    };
    f["ret1"] = r[n - 1] * 100.0;
    if (n >= 6) f["mom5"] = pct_back(5);
    if (n >= 11) f["mom10"] = pct_back(10);
    if (n >= 21) f["mom20"] = pct_back(20);
    if (n >= 61) f["mom60"] = pct_back(60);
    if (n >= 121) f["mom120"] = pct_back(120);
    if (n >= 251) f["mom250"] = pct_back(250);
    const bool has_vola20 = n >= 21;
    double vola20 = 0.0;
    if (n >= 6) f["vola5"] = model_sd(r, 5) * ann;
    if (has_vola20) {
        vola20 = model_sd(r, 20) * ann;
        f["vola20"] = vola20;
    }
    if (n >= 61) {
        const double vola60 = model_sd(r, 60) * ann;
        f["vola60"] = vola60;
        if (vola60 > 0.0 && has_vola20) f["vol_ratio_stk"] = vola20 / vola60;
    }
    auto sma_back = [&](size_t count) -> double {
        double sum = 0.0;
        for (size_t k = n - count; k < n; ++k) sum += prices[k].close;
        return sum / (double)count;
    };
    if (n >= 50) {
        const double s50 = sma_back(50);
        if (s50 > 0.0) {
            const double d50 = (c / s50 - 1.0) * 100.0;
            f["dist50"] = d50;
            f["above50"] = d50 > 0.0 ? 1.0 : 0.0;
        }
    }
    if (n >= 200) {
        const double s200 = sma_back(200);
        if (s200 > 0.0) f["dist200"] = (c / s200 - 1.0) * 100.0;
    }
    if (n >= 252) {
        double hi = 0.0, lo = c;
        for (size_t k = n - 252; k < n; ++k) {
            hi = std::max(hi, prices[k].close);
            lo = std::min(lo, prices[k].close);
        }
        if (hi > 0.0) f["ddown252"] = (c / hi - 1.0) * 100.0;
        if (lo > 0.0) f["up252"] = (c / lo - 1.0) * 100.0;
    }
    if (n >= 15) f["rsi14"] = model_rsi(r, 14);
    auto range_back = [&](size_t count) -> double {
        double mn = c, mx = c;
        for (size_t k = n - count; k < n; ++k) {
            mn = std::min(mn, prices[k].close);
            mx = std::max(mx, prices[k].close);
        }
        return mx > mn ? (c - mn) / (mx - mn) * 2.0 - 1.0 : 0.0;
    };
    if (n >= 10) f["range10"] = range_back(10);
    if (n >= 20) f["range20"] = range_back(20);
    f["stk_drop1"] = f["ret1"] <= -2.5 ? 1.0 : 0.0;

    // Volume features: surge against the prior 60 days, and the 5-day trend.
    if (prices[n - 1].volume > 0.0 && n >= 21) {
        std::vector<double> hist;
        const size_t start = n > 61 ? n - 61 : 0;
        for (size_t k = start; k + 1 < n; ++k)
            if (prices[k].volume > 0.0) hist.push_back(std::log(prices[k].volume));
        if (hist.size() >= 20) {
            double mu = 0.0;
            for (double x : hist) mu += x;
            mu /= (double)hist.size();
            double ss = 0.0;
            for (double x : hist) ss += (x - mu) * (x - mu);
            const double sd = std::sqrt(ss / (double)(hist.size() - 1));
            f["pvolz"] = sd > 0.0 ? (std::log(prices[n - 1].volume) - mu) / sd : 0.0;
        }
    }
    if (n >= 61) {
        double s5 = 0.0, s60 = 0.0;
        int c5 = 0, c60 = 0;
        for (size_t k = n - 5; k < n; ++k)
            if (prices[k].volume > 0.0) {
                s5 += std::log(prices[k].volume);
                ++c5;
            }
        for (size_t k = n - 60; k < n; ++k)
            if (prices[k].volume > 0.0) {
                s60 += std::log(prices[k].volume);
                ++c60;
            }
        if (c5 >= 3 && c60 >= 30) f["vol_trend"] = s5 / c5 - s60 / c60;
    }

    // SPY bars up to the stock's last price date.
    const std::string& as_of = prices[n - 1].date;
    long long b = -1;
    for (size_t i = 0; i < benchmark_prices.size(); ++i) {
        if (benchmark_prices[i].date <= as_of)
            b = (long long)i;
        else
            break;
    }
    if (b < 0) return;
    const size_t bi = (size_t)b;
    const auto& bp = benchmark_prices;
    const double sc = bp[bi].close;
    if (sc <= 0.0) return;
    std::vector<double> rs(bi + 1, 0.0);
    for (size_t k = 1; k <= bi; ++k) {
        if (bp[k].close <= 0.0 || bp[k - 1].close <= 0.0) return;
        rs[k] = bp[k].close / bp[k - 1].close - 1.0;
    }
    auto spy_back = [&](size_t back) -> double {
        const double base = bp[bi - back].close;
        return base > 0.0 ? (sc / base - 1.0) * 100.0 : 0.0;
    };
    if (bi >= 1) f["spy_ret1"] = spy_back(1);
    if (bi >= 5) f["spy_ret5"] = spy_back(5);
    if (bi >= 20) f["spy_mom20"] = spy_back(20);
    if (bi >= 60) f["spy_mom60"] = spy_back(60);
    if (bi >= 120) f["spy_mom120"] = spy_back(120);
    auto spy_sma = [&](size_t count) -> double {
        double sum = 0.0;
        for (size_t k = bi - count + 1; k <= bi; ++k) sum += bp[k].close;
        return sum / (double)count;
    };
    if (bi >= 49) {
        const double s50 = spy_sma(50);
        if (s50 > 0.0) f["spy_above50"] = sc > s50 ? 1.0 : 0.0;
    }
    if (bi >= 199) {
        const double s200 = spy_sma(200);
        if (s200 > 0.0) {
            f["spy_above200"] = sc > s200 ? 1.0 : 0.0;
            f["spy_dist200"] = (sc / s200 - 1.0) * 100.0;
        }
    }
    if (bi >= 251) {
        double hi = 0.0;
        for (size_t k = bi - 251; k <= bi; ++k) hi = std::max(hi, bp[k].close);
        if (hi > 0.0) f["spy_ddown252"] = (sc / hi - 1.0) * 100.0;
    }
    if (bi >= 15) f["spy_rsi14"] = model_rsi(rs, 14);
    if (bi >= 60) {
        auto spy_vol = [&](size_t count) -> double {
            double sum = 0.0, ss = 0.0;
            for (size_t k = bi - count + 1; k <= bi; ++k) {
                sum += rs[k];
                ss += rs[k] * rs[k];
            }
            const double mean = sum / (double)count;
            const double var = std::max(0.0, ss / (double)count - mean * mean);
            return std::sqrt(var);
        };
        const double v20 = spy_vol(20), v60 = spy_vol(60);
        if (v60 > 0.0) f["spy_vol_ratio"] = v20 / v60;
    }
    if (f.count("spy_ret5")) f["mkt_drop5"] = f["spy_ret5"] <= -2.5 ? 1.0 : 0.0;

    // Sector fund features from the last sector bar on or before as_of.
    if (sector_prices && !sector_prices->empty()) {
        const auto& sp = *sector_prices;
        long long sk = -1;
        for (size_t i = 0; i < sp.size(); ++i) {
            if (sp[i].date <= as_of)
                sk = (long long)i;
            else
                break;
        }
        if (sk >= 0) {
            const size_t k = (size_t)sk;
            const double sc2 = sp[k].close;
            if (sc2 > 0.0) {
                bool has5 = false, has20 = false, has60 = false;
                if (k >= 5 && sp[k - 5].close > 0.0) {
                    f["sec_mom5"] = (sc2 / sp[k - 5].close - 1.0) * 100.0;
                    has5 = true;
                }
                if (k >= 20 && sp[k - 20].close > 0.0) {
                    f["sec_mom20"] = (sc2 / sp[k - 20].close - 1.0) * 100.0;
                    has20 = true;
                }
                if (k >= 60 && sp[k - 60].close > 0.0) {
                    f["sec_mom60"] = (sc2 / sp[k - 60].close - 1.0) * 100.0;
                    has60 = true;
                }
                if (k >= 49) {
                    double sum = 0.0;
                    for (size_t z = k - 49; z <= k; ++z) sum += sp[z].close;
                    const double sma = sum / 50.0;
                    if (sma > 0.0) f["sec_above50"] = sc2 > sma ? 1.0 : 0.0;
                }
                if (k >= 199) {
                    double sum = 0.0;
                    for (size_t z = k - 199; z <= k; ++z) sum += sp[z].close;
                    const double sma = sum / 200.0;
                    if (sma > 0.0) f["sec_dist200"] = (sc2 / sma - 1.0) * 100.0;
                }
                if (has5 && f.count("mom5")) f["sec_rel5"] = f["mom5"] - f["sec_mom5"];
                if (has20 && f.count("mom20")) f["sec_rel20"] = f["mom20"] - f["sec_mom20"];
                if (has60 && f.count("mom60")) f["sec_rel60"] = f["mom60"] - f["sec_mom60"];
            }
        }
    }

    // Relative and interaction terms.
    auto has = [&](const char* name) { return f.count(name) != 0; };
    if (has("mom5") && has("spy_ret5")) f["rel5"] = f["mom5"] - f["spy_ret5"];
    if (has("mom20") && has("spy_mom20")) f["rel20"] = f["mom20"] - f["spy_mom20"];
    if (has("mom60") && has("spy_mom60")) f["rel60"] = f["mom60"] - f["spy_mom60"];
    if (has("mom120") && has("spy_mom120")) f["rel120"] = f["mom120"] - f["spy_mom120"];
    if (has_vola20 && vola20 > 0.0) {
        if (has("mom5")) f["mom5_v"] = f["mom5"] / vola20;
        if (has("mom20")) f["mom20_v"] = f["mom20"] / vola20;
        if (has("rel20")) f["rel20_v"] = f["rel20"] / vola20;
    }
    if (has("spy_above200")) {
        const double bull = f["spy_above200"];
        if (has("mom5")) {
            f["mom5_bull"] = f["mom5"] * bull;
            f["dip_bull"] = (bull > 0.5 && f["mom5"] < 0.0) ? 1.0 : 0.0;
        }
        if (has("mom20")) f["mom20_bull"] = f["mom20"] * bull;
        if (has("mom60")) f["mom60_bull"] = f["mom60"] * bull;
        f["ret1_bull"] = f["ret1"] * bull;
        if (has("rel20")) f["rel20_bull"] = f["rel20"] * bull;
    }
}

struct ModelEval {
    bool ok = false;
    double p = 0.0;
};

// Scores one feature map with the deployed weights. Missing terms make the
// score unavailable. All model entry points share this function.
ModelEval model_eval_features(const std::map<std::string, double>& f) {
    ModelEval out;
    double z = kModelBias;
    for (const ModelTerm& t : kModel) {
        const auto it = f.find(t.name);
        if (it == f.end()) return out;
        z += t.w * (it->second - t.mu) / t.sd;
    }
    out.ok = true;
    out.p = z > 35.0 ? 1.0 : (z < -35.0 ? 0.0 : 1.0 / (1.0 + std::exp(-z)));
    return out;
}

ModelEval model_eval(const std::vector<PriceDay>& prices,
                     const std::vector<PriceDay>& benchmark_prices,
                     const std::vector<PriceDay>* sector_prices = nullptr) {
    std::map<std::string, double> f;
    model_features(prices, benchmark_prices, f, sector_prices);
    return model_eval_features(f);
}

// One label rule for the deployed model, used by analyze() and the history.
std::string model_label(double p) {
    if (p >= kModelBuyCut) return "Buy";
    if (p >= kModelUpCut) return "Leans up";
    return "No clear edge";
}

// --------------------------------------------------------------------------
// Next earnings estimate, CSV helpers (pure, no Windows code)
// --------------------------------------------------------------------------

std::string csv_clean(std::string s) {
    for (char& ch : s) {
        if (ch == ',' || ch == '\r' || ch == '\n') ch = ' ';
    }
    return trim(s);
}

std::string csv_num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.10g", v);
    return std::string(buf);
}

std::string csv_opt(const std::optional<double>& v) {
    return v ? csv_num(*v) : std::string();
}

std::optional<double> parse_opt_num(const std::string& s) {
    const std::string t = trim(s);
    if (t.empty()) return std::nullopt;
    char* end = nullptr;
    const double v = std::strtod(t.c_str(), &end);
    if (end == t.c_str() || !std::isfinite(v)) return std::nullopt;
    return v;
}

std::vector<std::string> split_fields(const std::string& line) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (true) {
        const size_t at = line.find(',', pos);
        if (at == std::string::npos) {
            out.push_back(line.substr(pos));
            break;
        }
        out.push_back(line.substr(pos, at - pos));
        pos = at + 1;
    }
    return out;
}

std::vector<std::string> csv_lines(const std::string& text) {
    std::vector<std::string> lines;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t at = text.find('\n', pos);
        if (at == std::string::npos) at = text.size();
        std::string line = text.substr(pos, at - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!trim(line).empty()) lines.push_back(line);
        if (at == text.size()) break;
        pos = at + 1;
    }
    return lines;
}

std::optional<std::string> estimate_next_earnings_impl(const std::vector<std::string>& filing_dates,
                                                       const std::string& as_of,
                                                       int* days_away) {
    if (days_away) *days_away = 0;
    const long long asof = parse_iso_day(as_of);
    if (asof == BAD_DAY) return std::nullopt;
    std::vector<long long> days;
    for (const auto& s : filing_dates) {
        const long long d = parse_iso_day(trim(s));
        if (d != BAD_DAY && d <= asof) days.push_back(d);
    }
    if (days.empty()) return std::nullopt;
    std::sort(days.begin(), days.end());
    days.erase(std::unique(days.begin(), days.end()), days.end());

    // Median gap of the last up to four gaps between filings.
    std::vector<long long> gaps;
    const size_t start = days.size() > 5 ? days.size() - 5 : 0;
    for (size_t k = start + 1; k < days.size(); ++k) {
        const long long g = days[k] - days[k - 1];
        if (g >= 20 && g <= 400) gaps.push_back(g);
    }
    long long gap = 91;
    if (!gaps.empty()) {
        std::sort(gaps.begin(), gaps.end());
        gap = gaps[gaps.size() / 2];
    }
    if (gap < 45) gap = 45;
    if (gap > 200) gap = 200;

    long long est = days.back() + gap;
    int guard = 0;
    while (est < asof && guard++ < 100) est += gap;
    if (days_away) *days_away = (int)(est - asof);
    return iso_from_days(est);
}

// --------------------------------------------------------------------------
// Social summary
// --------------------------------------------------------------------------

SocialSummary summarise_social(const std::vector<RedditPost>& reddit,
                               const SocialBlock& social) {
    SocialSummary out;
    const auto& twits = social.messages;

    int tagged = 0;
    int bull = 0;
    for (const auto& m : twits) {
        if (m.sentiment == "Bullish" || m.sentiment == "Bearish") {
            ++tagged;
            if (m.sentiment == "Bullish") ++bull;
        }
    }
    const int bear = tagged - bull;

    std::vector<double> scored;
    for (const auto& m : twits) {
        if (!m.body.empty()) scored.push_back(lexical_sentiment(m.body));
    }
    for (const auto& p : reddit) {
        if (!p.title.empty()) scored.push_back(lexical_sentiment(p.title));
    }
    const double lex = scored.empty() ? 0.0 : mean_v(scored);

    out.bull = bull;
    out.bear = bear;
    out.tagged = tagged;
    out.lexicon = lex;
    out.posts = (int)reddit.size();
    out.twits = (int)twits.size();

    if (tagged == 0 && scored.empty()) {
        out.ok = false;
        out.line = "No social messages could be read.";
        return out;
    }

    const double tag_score = tagged ? (double)(bull - bear) / (double)tagged : 0.0;
    const double score = 0.6 * tag_score + 0.4 * lex;
    const char* label = score > 0.15 ? "bullish" : (score < -0.15 ? "bearish" : "mixed");

    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "Social chatter looks %s: %d bullish vs %d bearish tags on "
                  "StockTwits, lexicon score %+.2f across %d posts.",
                  label, bull, bear, lex, (int)scored.size());
    out.line = buf;
    out.score = score;
    out.ok = true;
    return out;
}

}  // namespace

// --------------------------------------------------------------------------
// Public functions
// --------------------------------------------------------------------------

double model_up_cut() { return kModelUpCut; }
double model_buy_cut() { return kModelBuyCut; }

std::vector<VerdictPoint> verdict_history(const std::vector<PriceDay>& prices,
                                          const std::vector<PriceDay>& benchmark_prices,
                                          int max_days, const std::vector<PriceDay>* sector_prices) {
    std::vector<VerdictPoint> out;
    const size_t n = prices.size();
    if (n < 2 || max_days <= 0) return out;
    const size_t start = n > (size_t)max_days ? n - (size_t)max_days : 0;
    for (size_t i = start; i < n; ++i) {
        // Only data up to day i is visible to the score, exactly like a live run.
        // The SPY and sector helpers only read bars up to the stock's last day.
        const std::vector<PriceDay> slice(prices.begin(), prices.begin() + (long long)i + 1);
        const ModelEval me = model_eval(slice, benchmark_prices, sector_prices);
        if (!me.ok) continue;
        VerdictPoint v;
        v.date = prices[i].date;
        v.p = me.p;
        v.label = model_label(me.p);
        out.push_back(std::move(v));
    }
    return out;
}

std::optional<std::string> estimate_next_earnings(const std::vector<std::string>& filing_dates,
                                                  const std::string& as_of, int* days_away) {
    return estimate_next_earnings_impl(filing_dates, as_of, days_away);
}

std::string signals_to_csv(const std::vector<SignalLogEntry>& entries) {
    std::string out =
        "unix,date,ticker,label,confidence,score,model_p,price,source,result_date,result_5d,spy_5d\n";
    for (const auto& e : entries) {
        out += std::to_string(e.unix) + "," + csv_clean(e.date) + "," + csv_clean(e.ticker) +
               "," + csv_clean(e.label) + "," + csv_clean(e.confidence) + "," +
               csv_num(e.score) + "," + csv_num(e.model_p) + "," + csv_num(e.price) + "," +
               csv_clean(e.source) + "," + csv_clean(e.result_date) + "," + csv_opt(e.result_5d) +
               "," + csv_opt(e.spy_5d) + "\n";
    }
    return out;
}

std::vector<SignalLogEntry> signals_from_csv(const std::string& text) {
    std::vector<SignalLogEntry> out;
    for (const std::string& line : csv_lines(text)) {
        const std::vector<std::string> f = split_fields(line);
        if (f.size() < 9) continue;
        if (to_lower(trim(f[0])) == "unix") continue;  // header
        SignalLogEntry e;
        e.unix = std::atoll(trim(f[0]).c_str());
        e.date = trim(f[1]);
        e.ticker = to_upper(trim(f[2]));
        e.label = trim(f[3]);
        e.confidence = trim(f[4]);
        e.score = parse_opt_num(f[5]).value_or(0.0);
        e.model_p = parse_opt_num(f[6]).value_or(0.0);
        e.price = parse_opt_num(f[7]).value_or(0.0);
        e.source = trim(f[8]);
        if (f.size() > 9) e.result_date = trim(f[9]);
        if (f.size() > 10) e.result_5d = parse_opt_num(f[10]);
        if (f.size() > 11) e.spy_5d = parse_opt_num(f[11]);
        if (e.ticker.empty() || e.date.empty()) continue;
        out.push_back(std::move(e));
    }
    return out;
}

std::string paper_to_csv(const std::vector<PaperPosition>& positions) {
    std::string out =
        "ticker,entry_date,entry_price,label,model_p,spy_entry,last_date,last_price,spy_last\n";
    for (const auto& p : positions) {
        out += csv_clean(p.ticker) + "," + csv_clean(p.entry_date) + "," + csv_num(p.entry_price) +
               "," + csv_clean(p.label) + "," + csv_num(p.model_p) + "," + csv_opt(p.spy_entry) +
               "," + csv_clean(p.last_date) + "," + csv_num(p.last_price) + "," +
               csv_opt(p.spy_last) + "\n";
    }
    return out;
}

std::vector<PaperPosition> paper_from_csv(const std::string& text) {
    std::vector<PaperPosition> out;
    for (const std::string& line : csv_lines(text)) {
        const std::vector<std::string> f = split_fields(line);
        if (f.size() < 8) continue;
        if (to_lower(trim(f[0])) == "ticker") continue;  // header
        PaperPosition p;
        p.ticker = to_upper(trim(f[0]));
        p.entry_date = trim(f[1]);
        p.entry_price = parse_opt_num(f[2]).value_or(0.0);
        p.label = trim(f[3]);
        p.model_p = parse_opt_num(f[4]).value_or(0.0);
        p.spy_entry = parse_opt_num(f[5]);
        p.last_date = trim(f[6]);
        p.last_price = parse_opt_num(f[7]).value_or(0.0);
        if (f.size() > 8) p.spy_last = parse_opt_num(f[8]);
        if (p.ticker.empty() || p.entry_date.empty() || p.entry_price <= 0.0) continue;
        if (p.last_price <= 0.0) {
            p.last_price = p.entry_price;
            p.last_date = p.entry_date;
        }
        out.push_back(std::move(p));
    }
    return out;
}

bool signal_outcome(const std::vector<PriceDay>& prices,
                    const std::vector<PriceDay>& benchmark_prices,
                    const std::string& signal_date, double& result_5d, double& spy_5d,
                    std::string& result_date) {
    result_5d = 0.0;
    spy_5d = 0.0;
    result_date.clear();
    size_t at = prices.size();
    for (size_t i = 0; i < prices.size(); ++i) {
        if (prices[i].date == signal_date) {
            at = i;
            break;
        }
    }
    if (at == prices.size()) {
        // The signal date can fall on a day the feed skipped; take the next bar.
        for (size_t i = 0; i < prices.size(); ++i) {
            if (prices[i].date > signal_date) {
                at = i;
                break;
            }
        }
    }
    if (at == prices.size() || at + 5 >= prices.size()) return false;
    const double c0 = prices[at].close, c1 = prices[at + 5].close;
    if (c0 <= 0.0 || c1 <= 0.0) return false;
    result_5d = (c1 / c0 - 1.0) * 100.0;
    result_date = prices[at + 5].date;

    auto close_on_or_before = [&benchmark_prices](const std::string& d) -> std::optional<double> {
        for (auto it = benchmark_prices.rbegin(); it != benchmark_prices.rend(); ++it) {
            if (it->date <= d && it->close > 0.0) return it->close;
        }
        return std::nullopt;
    };
    const auto s0 = close_on_or_before(prices[at].date);
    const auto s1 = close_on_or_before(result_date);
    if (s0 && s1 && *s0 > 0.0) spy_5d = (*s1 / *s0 - 1.0) * 100.0;
    return true;
}

double lexical_sentiment(const std::string& text) {
    if (text.empty()) return 0.0;
    const std::string low = to_lower(text);
    double score = 0.0;
    for (const auto& w : BULL_WORDS) {
        score += w.weight * (double)std::min(3, count_term(low, w.word));
    }
    for (const auto& w : BEAR_WORDS) {
        score -= w.weight * (double)std::min(3, count_term(low, w.word));
    }
    score /= 4.0;
    if (score < -1.0) score = -1.0;
    if (score > 1.0) score = 1.0;
    return score;
}

std::vector<DayRow> build_rows(const std::vector<PriceDay>& prices,
                               const NewsDaily& news_daily) {
    std::vector<DayRow> rows;
    rows.reserve(prices.size());

    const size_t n = prices.size();
    std::vector<std::optional<double>> rets(n);
    for (size_t i = 1; i < n; ++i) {
        if (prices[i - 1].close != 0.0) {
            rets[i] = prices[i].close / prices[i - 1].close - 1.0;
        }
    }

    for (size_t i = 0; i < n; ++i) {
        DayRow row;
        row.date = prices[i].date;
        row.close = prices[i].close;
        if (i > 0) row.ret1 = rets[i];

        if (i >= 20) {
            const double base = prices[i - 20].close;
            if (base != 0.0) row.mom20 = (prices[i].close / base - 1.0) * 100.0;

            std::vector<double> window;
            window.reserve(20);
            for (size_t k = i - 19; k <= i; ++k) {
                if (rets[k]) window.push_back(*rets[k]);
            }
            if (window.size() >= 10) {
                const double mu = mean_v(window);
                double ss = 0.0;
                for (double r : window) ss += (r - mu) * (r - mu);
                const double var = ss / (double)(window.size() - 1);
                row.vola20 = std::sqrt(var) * std::sqrt(252.0) * 100.0;
            }
        }

        auto news = news_daily.find(row.date);
        if (news != news_daily.end()) {
            row.tone = news->second.tone;
            row.vol = news->second.vol;
        }

        rows.push_back(row);
    }

    // Trailing average of the last five days that had a tone.
    std::vector<double> tones;
    for (auto& row : rows) {
        if (row.tone) {
            tones.push_back(*row.tone);
            if (tones.size() > 5) tones.erase(tones.begin());
        }
        if (tones.size() >= 3) row.tone5 = mean_v(tones);
    }

    // Forward returns.
    for (size_t i = 0; i < rows.size(); ++i) {
        for (int h : {1, 5, 20}) {
            const size_t j = i + (size_t)h;
            if (j < rows.size() && rows[j].close != 0.0) {
                const double v = (rows[j].close / rows[i].close - 1.0) * 100.0;
                if (h == 1) rows[i].fwd1 = v;
                else if (h == 5) rows[i].fwd5 = v;
                else rows[i].fwd20 = v;
            }
        }
    }
    return rows;
}

void add_volume_z(std::vector<DayRow>& rows, int window) {
    std::vector<std::optional<double>> vols;
    vols.reserve(rows.size());
    for (const auto& r : rows) vols.push_back(r.vol);

    for (size_t i = 0; i < rows.size(); ++i) {
        const size_t start = i > (size_t)window ? i - (size_t)window : 0;
        std::vector<double> hist;
        for (size_t k = start; k < i; ++k) {
            if (vols[k]) hist.push_back(*vols[k]);
        }
        if (!rows[i].vol || hist.size() < 20) continue;
        const double mu = mean_v(hist);
        double ss = 0.0;
        for (double v : hist) ss += (v - mu) * (v - mu);
        const double sd = std::sqrt(ss / (double)(hist.size() - 1));
        rows[i].volz = sd > 0.0 ? (*rows[i].vol - mu) / sd : 0.0;
    }
}

Stats pct_stats_d(const std::vector<double>& values) {
    Stats s;
    if (values.empty()) return s;

    std::vector<double> v = values;
    std::sort(v.begin(), v.end());
    const size_t n = v.size();
    s.n = (int)n;

    if (n % 2 == 1) {
        s.median = v[n / 2];
    } else {
        s.median = (v[n / 2 - 1] + v[n / 2]) / 2.0;
    }

    double sum = 0.0;
    size_t wins = 0;
    for (double x : v) {
        sum += x;
        if (x > 0.0) ++wins;
    }
    s.mean = sum / (double)n;
    s.win = (double)wins / (double)n;
    s.best = v.back();
    s.worst = v.front();

    auto quantile = [&v, n](double p) -> double {
        if (n == 1) return v[0];
        const double k = (double)(n - 1) * p;
        const size_t lo = (size_t)std::floor(k);
        const size_t hi = (size_t)std::ceil(k);
        return v[lo] + (v[hi] - v[lo]) * (k - (double)lo);
    };
    s.p25 = quantile(0.25);
    s.p75 = quantile(0.75);
    s.ok = true;
    return s;
}

Stats pct_stats(const std::vector<std::optional<double>>& values) {
    std::vector<double> vals;
    vals.reserve(values.size());
    for (const auto& v : values) {
        if (v) vals.push_back(*v);
    }
    return pct_stats_d(vals);
}

Result analyze(const std::string& ticker, const std::string& name,
               const std::vector<PriceDay>& prices, const NewsDaily& news_daily,
               const std::vector<Headline>& headlines,
               const std::vector<RedditPost>& reddit, const SocialBlock& social,
               const std::vector<PriceDay>& benchmark_prices,
               const SectorBlock& sector,
               const std::vector<std::string>& earnings_dates) {
    std::vector<DayRow> rows = build_rows(prices, news_daily);
    add_volume_z(rows);

    std::vector<std::string> warnings;
    std::vector<std::string> earnings = earnings_dates;
    std::sort(earnings.begin(), earnings.end());

    if (rows.empty()) throw std::runtime_error("No price data for this ticker.");

    const DayRow& last = rows.back();
    const std::string as_of = last.date;

    // ---- current state ----------------------------------------------------
    std::vector<const DayRow*> meaningful;
    for (const auto& r : rows) {
        if (r.tone && r.vol.value_or(0.0) > 0.0) meaningful.push_back(&r);
    }
    std::vector<const DayRow*> recent_news;
    if (!meaningful.empty()) {
        const size_t start = meaningful.size() > 6 ? meaningful.size() - 6 : 0;
        for (size_t i = start; i < meaningful.size(); ++i)
            recent_news.push_back(meaningful[i]);
    } else {
        const size_t n = rows.size();
        const size_t start = n > 6 ? n - 6 : 0;
        for (size_t i = start; i < n; ++i) {
            if (rows[i].tone) recent_news.push_back(&rows[i]);
        }
    }

    const DayRow* latest_news = nullptr;
    if (!meaningful.empty()) latest_news = meaningful.back();
    else if (!recent_news.empty()) latest_news = recent_news.back();

    std::optional<double> tone_today;
    std::optional<double> vol_today;
    std::optional<double> volz_today;
    if (latest_news) {
        tone_today = latest_news->tone;
        vol_today = latest_news->vol;
        volz_today = latest_news->volz;
    }

    std::vector<double> recent_tones;
    for (const DayRow* r : recent_news) {
        if (r->tone) recent_tones.push_back(*r->tone);
    }
    const std::optional<double> tone_recent = mean_opt(recent_tones);

    std::vector<double> all_tones;
    for (const auto& r : rows) {
        if (r.tone) all_tones.push_back(*r.tone);
    }
    const std::optional<double> tone_avg = mean_opt(all_tones);

    if (latest_news && latest_news->date != as_of) {
        const long long a = parse_iso_day(as_of);
        const long long b = parse_iso_day(latest_news->date);
        const long long lag = (a == BAD_DAY || b == BAD_DAY) ? 0 : a - b;
        if (lag > 7) {
            char buf[512];
            std::snprintf(buf, sizeof buf,
                          "The newest day with a news tone is %d days before the last "
                          "price day (%s vs %s). GDELT lags, so very recent news may be "
                          "missing from the match.",
                          (int)lag, latest_news->date.c_str(), as_of.c_str());
            warnings.push_back(buf);
        }
    }

    std::optional<double> change_1d;
    if (last.ret1) change_1d = *last.ret1 * 100.0;
    const std::optional<double> change_20d = last.mom20;
    std::optional<double> change_1y;
    if (rows.size() > 252) {
        const double base = rows[rows.size() - 252].close;
        if (base != 0.0) change_1y = (last.close / base - 1.0) * 100.0;
    }

    // ---- analog search ----------------------------------------------------
    std::vector<Analog> analogs;
    double avg_dist = 0.0;
    int earnings_blocked = 0;
    std::map<int, Stats> analog_stats_map;
    std::map<int, Stats> baseline_stats_map;

    if (last.tone5 && last.mom20 && last.vola20 && volz_today) {
        Current current{*last.tone5, *volz_today, *last.mom20, *last.vola20};
        find_analogs(rows, current, 25, 5, earnings, analogs, avg_dist,
                     earnings_blocked);
        for (int h : {1, 5, 20}) {
            std::vector<std::optional<double>> a_vals;
            std::vector<std::optional<double>> b_vals;
            for (const auto& a : analogs) a_vals.push_back(fwd_of(a, h));
            for (const auto& r : rows) b_vals.push_back(fwd_of(r, h));
            const Stats as = pct_stats(a_vals);
            const Stats bs = pct_stats(b_vals);
            if (as.ok) analog_stats_map[h] = as;
            if (bs.ok) baseline_stats_map[h] = bs;
        }
    } else {
        warnings.push_back(
            "Not enough news tone history to build a comparison. Price-based results "
            "are still shown, but no past-day match.");
    }

    // ---- benchmark and sector comparison ----------------------------------
    std::map<std::string, double> bench_closes;
    std::map<std::string, double> sector_closes;
    for (const auto& p : benchmark_prices) bench_closes[p.date] = p.close;
    for (const auto& p : sector.prices) sector_closes[p.date] = p.close;

    const std::string sector_ticker = sector.ticker;
    const std::optional<double> sector_corr = sector.corr;
    const std::optional<int> sector_sic = sector.sic;
    const std::string sector_name = sector.sic_desc;

    std::map<int, Stats> excess_map;
    std::map<int, Stats> excess_base_map;
    std::map<int, Stats> sector_excess_map;
    if (!analogs.empty()) {
        for (int h : {1, 5, 20}) {
            if (!bench_closes.empty()) {
                const auto e = excess_stats(rows, analogs, bench_closes, h);
                if (e.first.ok) excess_map[h] = e.first;
                if (e.second.ok) excess_base_map[h] = e.second;
            }
            if (!sector_closes.empty()) {
                const auto e = excess_stats(rows, analogs, sector_closes, h);
                if (e.first.ok) sector_excess_map[h] = e.first;
            }
        }
    }

    std::optional<double> sector_change_20d;
    if (!sector_closes.empty() && rows.size() > 21) {
        auto start = sector_closes.find(rows[rows.size() - 21].date);
        auto end = sector_closes.find(rows.back().date);
        if (start != sector_closes.end() && end != sector_closes.end() &&
            start->second != 0.0 && end->second != 0.0) {
            sector_change_20d = (end->second / start->second - 1.0) * 100.0;
        }
    }

    std::optional<double> edge_p;
    {
        const Stats* a5 = find_stats(analog_stats_map, 5);
        const Stats* b5 = find_stats(baseline_stats_map, 5);
        if (a5 && b5) edge_p = shuffle_p(rows, 5, a5->n, a5->mean, b5->mean);
    }

    // ---- coverage-spike cohort --------------------------------------------
    std::map<int, Stats> spike_map;
    int spike_count = 0;
    if (volz_today && last.mom20) {
        const bool cur_up = *last.mom20 > 0.0;
        std::vector<const DayRow*> same_dir;
        for (const auto& r : rows) {
            if (r.volz && r.fwd20 && r.mom20 && *r.volz >= *volz_today &&
                ((*r.mom20 > 0.0) == cur_up)) {
                same_dir.push_back(&r);
            }
        }
        if (same_dir.size() >= 5) {
            spike_count = (int)same_dir.size();
            for (int h : {1, 5, 20}) {
                std::vector<std::optional<double>> vals;
                for (const DayRow* r : same_dir) vals.push_back(fwd_of(*r, h));
                const Stats st = pct_stats(vals);
                if (st.ok) spike_map[h] = st;
            }
        }
    }

    // ---- verdict ----------------------------------------------------------
    // The verdict comes from the trained model (prices plus SPY only). The
    // past-match statistics below add context when news tone exists, but they
    // do not move the label.
    double tilt = 0.0;
    std::string label = "No clear edge";
    std::string confidence = "Low";
    std::vector<std::string> reasons;
    bool model_ok = false;
    double model_p = 0.0;

    const ModelEval me = model_eval(prices, benchmark_prices,
                                   sector.ok && !sector.prices.empty() ? &sector.prices : nullptr);
    if (me.ok) {
        model_ok = true;
        model_p = me.p;
        tilt = std::max(-1.0, std::min(1.0, (model_p - kModelMedian) /
                                               (kModelBuyCut - kModelMedian)));
        label = model_label(model_p);
        if (label == "Buy")
            confidence = "High";
        else if (label == "Leans up")
            confidence = "Moderate";
        char mbuf[1024];
        if (label == "Buy") {
            std::snprintf(mbuf, sizeof mbuf,
                          "Trained model: %.1f%% chance this stock beats SPY over the next 5 "
                          "trading days. That is above the Buy cut (%.1f%%, top 5%% of days). "
                          "On 8 unseen stocks (2017-2026), days this high rose 62%% of the time "
                          "with a mean +1.60%% move; after 0.10%% costs, +1.05%% per 5-day "
                          "hold, positive on 8 of 8 stocks.",
                          model_p * 100.0, kModelBuyCut * 100.0);
        } else if (label == "Leans up") {
            std::snprintf(mbuf, sizeof mbuf,
                          "Trained model: %.1f%% chance this stock beats SPY over the next 5 "
                          "trading days. That is above the Leans up cut (%.1f%%, top 10%% of "
                          "days). On 8 unseen stocks (2017-2026), days this high rose 55%% of "
                          "the time; after 0.10%% costs, +0.77%% per 5-day hold on average, "
                          "positive on 8 of 8 stocks.",
                          model_p * 100.0, kModelUpCut * 100.0);
        } else {
            std::snprintf(mbuf, sizeof mbuf,
                          "Trained model: %.1f%% chance this stock beats SPY over the next 5 "
                          "trading days. That is below the Leans up cut (%.1f%%). Low-score "
                          "days did not fall reliably in testing, so the model makes no down "
                          "call.",
                          model_p * 100.0, kModelUpCut * 100.0);
        }
        reasons.push_back(mbuf);
    } else {
        warnings.push_back(
            "Not enough price history (2 years of stock and SPY prices are needed) to run "
            "the trained model.");
    }

    const Stats* a5 = find_stats(analog_stats_map, 5);
    const Stats* b5 = find_stats(baseline_stats_map, 5);

    if (a5 && a5->n >= 8) {
        if (!model_ok) {
            tilt = tilt_from_stats(*a5, b5, a5->n);
            const double conf_score = std::min(1.0, (double)a5->n / 20.0);
            const double dev = std::fabs(a5->win - 0.5) * 2.0;
            if (tilt != 0.0 && std::fabs(tilt) > 0.45 && dev > 0.4 && conf_score > 0.7)
                confidence = "High";
            else if (std::fabs(tilt) > 0.25)
                confidence = "Moderate";
            else
                confidence = "Low";

            if (edge_p) {
                if (*edge_p > 0.25) confidence = "Low";
                else if (*edge_p > 0.10 && confidence == "High")
                    confidence = "Moderate";
            }

            if (tilt > 0.25) label = "Leans up";
            else if (tilt < -0.25) label = "Leans down";
        }

        char buf[1024];
        std::snprintf(buf, sizeof buf,
                      "%d similar past days: %.0f%% ended higher after 5 days, median "
                      "move %+.2f%%.",
                      a5->n, a5->win * 100.0, a5->median);
        reasons.push_back(buf);

        if (b5) {
            std::snprintf(buf, sizeof buf,
                          "For comparison, every day in this history: %.0f%% higher "
                          "after 5 days, median %+.2f%%.",
                          b5->win * 100.0, b5->median);
            reasons.push_back(buf);
        }

        if (const Stats* e5 = find_stats(excess_map, 5);
            e5 && !bench_closes.empty()) {
            std::snprintf(buf, sizeof buf,
                          "Against the market: these days beat SPY by a median %+.2f "
                          "points after 5 days, and beat it %.0f%% of the time.",
                          e5->median, e5->win * 100.0);
            reasons.push_back(buf);
        }

        if (const Stats* s5 = find_stats(sector_excess_map, 5);
            s5 && !sector_ticker.empty()) {
            std::snprintf(buf, sizeof buf,
                          "Against its sector fund (%s): median %+.2f points after 5 "
                          "days, ahead %.0f%% of the time.",
                          sector_ticker.c_str(), s5->median, s5->win * 100.0);
            reasons.push_back(buf);
        }

        if (tone_recent) {
            std::string line = "News tone: ";
            if (tone_today) line += "latest day " + fmt_signed(*tone_today, 2) + ", ";
            line += "last few days average " + fmt_signed(*tone_recent, 2);
            if (tone_avg) line += ", 1-year average " + fmt_signed(*tone_avg, 2);
            line += " (GDELT scale, negative is bad press).";
            reasons.push_back(line);
        }

        if (volz_today) {
            const char* state = *volz_today > 1.5
                                    ? "much heavier than usual"
                                    : (*volz_today > 0.5
                                           ? "heavier than usual"
                                           : (*volz_today < -1.0
                                                  ? "much lighter than usual"
                                                  : "about normal"));
            std::snprintf(buf, sizeof buf,
                          "Coverage volume is %s (%+.1f standard deviations from its "
                          "own normal).",
                          state, *volz_today);
            reasons.push_back(buf);
        }

        if (const Stats* s5 = find_stats(spike_map, 5)) {
            std::snprintf(buf, sizeof buf,
                          "On %d past days with coverage this heavy and the same "
                          "momentum direction, the 5-day median was %+.2f%%.",
                          s5->n, s5->median);
            reasons.push_back(buf);
        }

        std::snprintf(buf, sizeof buf,
                      "Average distance to those past days: %.2f (lower means more "
                      "alike).",
                      avg_dist);
        reasons.push_back(buf);
    } else {
        warnings.push_back(
            "Fewer than 8 usable past days matched. Treat any numbers here as "
            "anecdote, not evidence.");
    }

    if (!sector_ticker.empty()) {
        std::string line = "Sector check: ";
        if (sector_sic && *sector_sic != 0) {
            line += "SEC industry code " + std::to_string(*sector_sic);
            if (!sector_name.empty()) line += " (" + sector_name + ")";
            line += " maps to " + sector_ticker;
        } else {
            line += "the sector fund is " + sector_ticker;
        }
        if (sector_corr) {
            line += "; daily correlation " + fmt_fixed(*sector_corr, 2);
            if (*sector_corr < 0.3) line += " (a weak fit in this sample)";
        }
        line += ".";
        if (sector_change_20d && change_20d) {
            line += " Over 20 days the stock moved " + fmt_signed(*change_20d, 1) +
                    "% and " + sector_ticker + " moved " +
                    fmt_signed(*sector_change_20d, 1) + "%.";
        }
        reasons.push_back(line);
    }

    if (edge_p && a5) {
        char buf[512];
        std::snprintf(buf, sizeof buf,
                      "Shuffle test: a random basket of %d past days was at least this "
                      "far from normal in %.0f%% of 600 tries (p=%.2f).",
                      a5->n, *edge_p * 100.0, *edge_p);
        reasons.push_back(buf);
    }

    if (!earnings.empty()) {
        char buf[512];
        std::snprintf(buf, sizeof buf,
                      "Past days whose 20-day window holds an SEC earnings filing were "
                      "left out of the match (%d days). Last filing: %s.",
                      earnings_blocked, earnings.back().c_str());
        warnings.push_back(buf);
    }

    // Next report estimate from the past filing dates (quarterly cadence).
    std::optional<std::string> earnings_next;
    std::optional<int> earnings_days;
    bool earnings_soon = false;
    {
        int away = 0;
        earnings_next = estimate_next_earnings_impl(earnings, as_of, &away);
        if (earnings_next) {
            earnings_days = away;
            earnings_soon = away >= 0 && away <= 7;
            if (earnings_soon) {
                char buf[512];
                std::snprintf(buf, sizeof buf,
                              "Next earnings report is estimated around %s (about %d day%s "
                              "away). The estimate comes from past SEC filing dates; signals "
                              "near earnings are less reliable.",
                              earnings_next->c_str(), away, away == 1 ? "" : "s");
                warnings.push_back(buf);
            }
        }
    }

    const SocialSummary social_summary = summarise_social(reddit, social);
    if (social_summary.ok) reasons.push_back(social_summary.line);

    Result r;
    r.ticker = ticker;
    r.name = name;
    r.as_of = as_of;
    r.price = last.close;
    r.change_1d = change_1d;
    r.change_20d = change_20d;
    r.change_1y = change_1y;
    r.news_tone_today = tone_today;
    r.news_tone_avg = tone_avg;
    r.news_volume_today = vol_today;
    r.news_volume_z = volz_today;
    r.analog_count = (int)analogs.size();
    r.analogs = analogs;
    r.analog_stats = analog_stats_map;
    r.baseline_stats = baseline_stats_map;
    r.spike_stats = spike_map;
    r.spike_count = spike_count;
    r.tilt = tilt;
    r.model_ok = model_ok;
    r.model_score = model_p;
    r.label = label;
    r.confidence = confidence;
    r.reasons = reasons;
    r.social = social_summary;
    r.headlines = headlines;
    r.reddit = reddit;
    r.warnings = warnings;
    r.benchmark_ticker = bench_closes.empty() ? "" : "SPY";
    r.excess_stats = excess_map;
    r.excess_baseline = excess_base_map;
    r.sector_ticker = sector_ticker;
    r.sector_corr = sector_corr;
    r.sector_sic = sector_sic;
    r.sector_name = sector_name;
    r.sector_excess_stats = sector_excess_map;
    r.sector_change_20d = sector_change_20d;
    r.edge_p = edge_p;
    r.earnings_dates = earnings;
    r.earnings_blocked = earnings_blocked;
    r.verdict_history = sl::verdict_history(prices, benchmark_prices, 60,
                                           sector.ok && !sector.prices.empty() ? &sector.prices
                                                                               : nullptr);
    r.earnings_next_est = earnings_next;
    r.earnings_days_away = earnings_days;
    r.earnings_soon = earnings_soon;
    return r;
}

// --------------------------------------------------------------------------
// Silent-scan alert rule
// --------------------------------------------------------------------------
// Turns a finished Result into a 0..100 score and an alert decision. The rule
// asks for a pattern from the past that leans up with real statistical
// support, plus current news that is not clearly bad.
Signal signal_for(const Result& r) {
    Signal s;
    const bool tone_ok = !r.news_tone_today || *r.news_tone_today > -3.0;
    // A report close to the signal day makes the 5-day call unreliable, so it
    // is never sent. The rule that fired is still described in the detail.
    auto apply_earnings_block = [&r](Signal& out) {
        if (!r.earnings_soon) return;
        out.fire = false;
        std::string why = " No alert: next earnings report is estimated around ";
        why += r.earnings_next_est.value_or(std::string("?"));
        if (r.earnings_days_away)
            why += " (about " + std::to_string(*r.earnings_days_away) + " days away)";
        why += "; signals near earnings are not sent.";
        out.detail += why;
    };

    // Main path: the trained model decides. Only Buy and Leans up alert.
    if (r.model_ok) {
        double score = 0.0;
        if (r.label == "Buy")
            score = 70.0;
        else if (r.label == "Leans up")
            score = 55.0;
        else
            return s;
        if (r.news_tone_today) {
            if (*r.news_tone_today > 0.0)
                score += std::min(1.0, *r.news_tone_today / 5.0) * 5.0;
            else if (*r.news_tone_today < -3.0)
                score -= 15.0;
        }
        if (r.news_volume_z && *r.news_volume_z > 0.0)
            score += std::min(1.0, *r.news_volume_z / 2.0) * 5.0;
        if (r.confidence == "High") score += 5.0;
        score = std::max(0.0, std::min(100.0, score));
        s.score = score;
        s.fire = (r.label == "Buy" || r.label == "Leans up") && tone_ok && score >= 50.0;

        char title[160];
        std::snprintf(title, sizeof title, "%s: %s (%s)", r.ticker.c_str(),
                      r.label == "Buy" ? "buy signal" : "leans up", r.confidence.c_str());
        s.title = title;
        char detail[512];
        std::snprintf(detail, sizeof detail,
                      "Score %.0f/100. Trained model: %.1f%% chance to beat SPY over 5 days. "
                      "News tone %s.",
                      score, r.model_score * 100.0,
                      r.news_tone_today ? fmt_signed(*r.news_tone_today, 1).c_str() : "n/a");
        s.detail = detail;
        apply_earnings_block(s);
        return s;
    }

    // Fallback when the benchmark is missing: old past-match rule.
    const Stats* a5 = find_stats(r.analog_stats, 5);
    if (!a5 || a5->n < 8 || r.analog_count < 8) return s;

    double score = 0.0;
    // 1. Pattern lean from the matched past days (tilt is -1..+1).
    if (r.tilt > 0.0) score += std::min(1.0, r.tilt / 0.8) * 35.0;
    // 2. How often matched days ended higher after 5 days.
    if (a5->win > 0.5) score += std::min(1.0, (a5->win - 0.5) / 0.25) * 20.0;
    // 3. Typical gain after 5 days.
    if (a5->median > 0.0) score += std::min(1.0, a5->median / 3.0) * 15.0;
    // 4. Shuffle test: lower p means the edge is less likely to be luck.
    if (r.edge_p && *r.edge_p <= 0.25) score += (0.25 - *r.edge_p) / 0.20 * 20.0;
    // 5. Current news tone: positive tone supports the pattern, very
    //    negative tone cancels it.
    if (r.news_tone_today) {
        if (*r.news_tone_today > 0.0)
            score += std::min(1.0, *r.news_tone_today / 5.0) * 5.0;
        else if (*r.news_tone_today < -3.0)
            score -= 15.0;
    }
    // 6. News volume: heavier coverage than normal supports attention.
    if (r.news_volume_z && *r.news_volume_z > 0.0)
        score += std::min(1.0, *r.news_volume_z / 2.0) * 5.0;
    if (r.confidence == "High") score += 5.0;
    score = std::max(0.0, std::min(100.0, score));
    s.score = score;

    const bool confident = r.confidence == "High" || r.confidence == "Moderate";
    const bool good_p = r.edge_p && *r.edge_p <= 0.20;
    s.fire = r.label == "Leans up" && confident && good_p && tone_ok &&
             a5->win >= 0.55 && a5->median > 0.0 && score >= 50.0;

    char title[160];
    std::snprintf(title, sizeof title, "%s: could rise (%s)", r.ticker.c_str(),
                  r.confidence.c_str());
    s.title = title;

    char detail[512];
    std::snprintf(detail, sizeof detail,
                  "Score %.0f/100. %d similar past days: %.0f%% higher after 5 days, "
                  "median %+.2f%%. Edge p %.2f. News tone %s.",
                  score, a5->n, a5->win * 100.0, a5->median,
                  r.edge_p ? *r.edge_p : 1.0,
                  r.news_tone_today ? fmt_signed(*r.news_tone_today, 1).c_str() : "n/a");
    s.detail = detail;
    apply_earnings_block(s);
    return s;
}

}  // namespace sl
