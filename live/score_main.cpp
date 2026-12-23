// Live scorer for the daily paper tracker.
// It includes the app's analysis.cpp, so it uses the exact deployed model
// weights, cuts and feature formulas. It reads cached daily price CSVs and
// writes one prediction row and one feature row per stock for the latest day.
//
// Build:  g++ -std=c++17 -O2 -I native live/score_main.cpp -o live/score
// Run:    live/score --cache live/cache --sector-map data/sector_map.csv \
//                   --out-pred live/.tmp/pred.csv --out-feat live/.tmp/feat.csv
#include "../native/analysis.cpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace sl {
namespace {

std::vector<PriceDay> load_prices_csv(const std::string& path) {
    std::vector<PriceDay> out;
    std::ifstream in(path);
    if (!in) return out;
    std::string line;
    std::getline(in, line);  // header
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> c;
        std::stringstream ss(line);
        std::string item;
        while (std::getline(ss, item, ',')) c.push_back(item);
        if (c.size() < 2) continue;
        PriceDay p;
        p.date = trim(c[0]);
        p.close = std::atof(c[1].c_str());
        if (c.size() > 2) p.volume = std::atof(c[2].c_str());
        if (p.close > 0.0 && p.date.size() == 10) out.push_back(p);
    }
    return out;
}

std::map<std::string, std::string> load_sector_map(const std::string& path) {
    std::map<std::string, std::string> out;
    std::ifstream in(path);
    if (!in) return out;
    std::string line;
    std::getline(in, line);
    while (std::getline(in, line)) {
        const size_t c = line.find(',');
        if (c == std::string::npos) continue;
        const std::string t = to_upper(trim(line.substr(0, c)));
        const std::string etf = to_upper(trim(line.substr(c + 1)));
        if (!t.empty() && !etf.empty()) out[t] = etf;
    }
    return out;
}

struct LiveRow {
    std::string date, ticker, label;
    double p = 0.0, close = 0.0, spy_close = 0.0;
    std::map<std::string, double> f;
};

int live_main(int argc, char** argv) {
    std::string cache = "live/cache";
    std::string sector_map_path = "data/sector_map.csv";
    std::string out_pred = "live/.tmp/pred.csv";
    std::string out_feat = "live/.tmp/feat.csv";
    for (int i = 1; i + 1 < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--cache") cache = argv[++i];
        else if (a == "--sector-map") sector_map_path = argv[++i];
        else if (a == "--out-pred") out_pred = argv[++i];
        else if (a == "--out-feat") out_feat = argv[++i];
    }
    const std::vector<PriceDay> spy = load_prices_csv(cache + "/SPY.csv");
    if (spy.empty()) {
        std::fprintf(stderr, "score: missing %s/SPY.csv\n", cache.c_str());
        return 1;
    }
    const auto sector_map = load_sector_map(sector_map_path);
    std::map<std::string, std::vector<PriceDay>> sector_cache;

    std::vector<std::string> paths;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(fs::u8path(cache), ec)) {
        if (!e.is_regular_file()) continue;
        if (e.path().extension() != ".csv") continue;
        paths.push_back(e.path().u8string());
    }
    std::sort(paths.begin(), paths.end());

    std::vector<LiveRow> rows;
    std::set<std::string> feat_names;
    for (const std::string& path : paths) {
        std::string ticker = fs::u8path(path).stem().u8string();
        if (ticker == "SPY") continue;
        std::vector<PriceDay> prices = load_prices_csv(path);
        if (prices.size() < 260) continue;
        const std::vector<PriceDay>* sector = nullptr;
        auto mi = sector_map.find(ticker);
        if (mi != sector_map.end()) {
            auto& sv = sector_cache[mi->second];
            if (sv.empty()) sv = load_prices_csv(cache + "/sectors/" + mi->second + ".csv");
            if (!sv.empty()) sector = &sv;
        }
        std::map<std::string, double> f;
        model_features(prices, spy, f, sector);
        const ModelEval me = model_eval_features(f);
        if (!me.ok) continue;
        LiveRow r;
        r.date = prices.back().date;
        r.ticker = ticker;
        r.p = me.p;
        r.label = model_label(me.p);
        r.close = prices.back().close;
        for (const auto& b : spy) {
            if (b.date <= r.date) r.spy_close = b.close;
            else break;
        }
        r.f = std::move(f);
        for (const auto& kv : r.f) feat_names.insert(kv.first);
        rows.push_back(std::move(r));
    }
    std::sort(rows.begin(), rows.end(),
              [](const LiveRow& a, const LiveRow& b) { return a.ticker < b.ticker; });
    if (rows.empty()) {
        std::fprintf(stderr, "score: no ticker had enough price history\n");
        return 1;
    }
    {
        std::ofstream out(out_pred);
        if (!out) { std::fprintf(stderr, "score: cannot write %s\n", out_pred.c_str()); return 1; }
        out << "date,ticker,p,label,close,spy_close\n";
        char buf[256];
        for (const auto& r : rows) {
            std::snprintf(buf, sizeof buf, "%.8f", r.p);
            out << r.date << "," << r.ticker << "," << buf << "," << r.label << ","
                << std::fixed << std::setprecision(4) << r.close << "," << r.spy_close << "\n";
        }
    }
    const std::vector<std::string> names(feat_names.begin(), feat_names.end());
    {
        std::ofstream out(out_feat);
        if (!out) { std::fprintf(stderr, "score: cannot write %s\n", out_feat.c_str()); return 1; }
        out << "date,ticker";
        for (const auto& n : names) out << "," << n;
        out << "\n";
        char buf[64];
        for (const auto& r : rows) {
            out << r.date << "," << r.ticker;
            for (const auto& n : names) {
                auto it = r.f.find(n);
                if (it == r.f.end()) {
                    out << ",";
                } else {
                    std::snprintf(buf, sizeof buf, "%.9g", it->second);
                    out << "," << buf;
                }
            }
            out << "\n";
        }
    }
    int buy = 0, up = 0;
    double lo = 1.0, hi = 0.0;
    for (const auto& r : rows) {
        if (r.label == "Buy") ++buy;
        else if (r.label == "Leans up") ++up;
        lo = std::min(lo, r.p);
        hi = std::max(hi, r.p);
    }
    std::fprintf(stderr,
                 "score: %zu tickers, data date %s, p %.4f..%.4f, Buy %d, Leans up %d, "
                 "%zu features\n",
                 rows.size(), rows[0].date.c_str(), lo, hi, buy, up, names.size());
    return 0;
}

}  // namespace
}  // namespace sl

int main(int argc, char** argv) { return sl::live_main(argc, argv); }
