// Linux checks for the new app logic: verdict history, earnings estimate,
// signal/paper CSV helpers and the earnings block in the alert rule.
// Build: g++ -std=c++17 -O2 -I native test/app_features_test.cpp -o /tmp/app_features_test
#include "../native/analysis.cpp"
#include "../native/report.cpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

int g_fail = 0;

void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++g_fail;
}

bool close_to(double a, double b, double eps = 1e-9) {
    return std::fabs(a - b) <= eps;
}

std::vector<sl::PriceDay> make_series(int n, long long start_day, double base, double amp,
                                      double drift) {
    std::vector<sl::PriceDay> out;
    for (int i = 0; i < n; ++i) {
        sl::PriceDay p;
        p.date = sl::iso_from_days(start_day + i);
        const double wave = std::sin((double)i * 0.17) * amp + std::sin((double)i * 0.031) * amp * 0.8;
        p.close = base * std::exp(drift * i + wave);
        out.push_back(p);
    }
    return out;
}

void test_verdict_history() {
    const long long start = sl::days_from_civil(2022, 1, 3);
    const auto bench = make_series(430, start, 400.0, 0.02, 0.0004);
    const auto stock = make_series(430, start, 100.0, 0.05, 0.0006);
    const auto me = sl::model_eval(stock, bench);
    check(me.ok, "model_eval works on the synthetic series");

    const auto hist = sl::verdict_history(stock, bench, 60);
    check(hist.size() == 60, "verdict_history returns 60 points");
    check(!hist.empty() && hist.back().date == stock.back().date,
          "verdict_history ends on the last price date");
    check(!hist.empty() && hist.back().p == me.p,
          "verdict_history last p is exactly model_eval p");
    bool labels_ok = true;
    for (const auto& v : hist) {
        const std::string want = v.p >= sl::model_buy_cut() ? "Buy"
                                 : (v.p >= sl::model_up_cut() ? "Leans up" : "No clear edge");
        if (v.label != want) labels_ok = false;
    }
    check(labels_ok, "verdict_history labels follow the model cuts");

    // Causality: the point at bar i must equal a score that only saw bars 0..i.
    size_t checked = 0;
    for (size_t k = 0; k < hist.size(); k += 13) {
        const size_t i = stock.size() - hist.size() + k;
        const std::vector<sl::PriceDay> slice(stock.begin(), stock.begin() + (long long)i + 1);
        const auto one = sl::model_eval(slice, bench);
        if (!one.ok || one.p != hist[k].p) {
            checked = 999;
            break;
        }
        ++checked;
    }
    check(checked != 999 && checked > 0, "each history point equals a score with no future data");

    // The benchmark given as a longer series should not change the result.
    auto bench_long = bench;
    sl::PriceDay extra;
    extra.date = sl::iso_from_days(start + 500);
    extra.close = 500.0;
    bench_long.push_back(extra);
    const auto hist2 = sl::verdict_history(stock, bench_long, 60);
    check(hist2.size() == hist.size() && hist2.back().p == hist.back().p,
          "future benchmark rows after as_of do not change the history");

    check(sl::verdict_history(stock, bench, 0).empty(), "max_days 0 returns nothing");
}

void test_earnings() {
    int away = -1;
    const std::vector<std::string> quarterly = {"2025-01-15", "2025-04-16", "2025-07-16",
                                                "2025-10-15"};
    auto est = sl::estimate_next_earnings(quarterly, "2025-10-20", &away);
    check(est && *est == "2026-01-14", "median 91-day gap gives 2026-01-14");
    check(away == 86, "days away from 2025-10-20 is 86");

    est = sl::estimate_next_earnings(quarterly, "2026-01-10", &away);
    check(est && *est == "2026-01-14" && away == 4, "4 days away on 2026-01-10");

    est = sl::estimate_next_earnings(quarterly, "2026-03-01", &away);
    check(est && *est == "2026-04-15" && away == 45,
          "estimate steps forward by one gap when already past as_of");

    // Unsorted input, a future filing date and a missing date are handled.
    const std::vector<std::string> messy = {"2025-10-15", "2024-10-16", "2026-06-01",
                                            "2025-01-15", "not-a-date", "2025-04-16",
                                            "2025-07-16"};
    est = sl::estimate_next_earnings(messy, "2025-10-20", &away);
    check(est && *est == "2026-01-14", "unsorted and future dates are ignored safely");

    // One filing date falls back to a 91-day gap.
    const std::vector<std::string> one = {"2025-10-15"};
    est = sl::estimate_next_earnings(one, "2025-10-20", &away);
    check(est && *est == "2026-01-14", "single filing date uses the 91-day default");

    // Uneven gaps: median of the last four gaps (90, 92, 91 -> 91).
    const std::vector<std::string> uneven = {"2024-10-20", "2025-01-20", "2025-04-20",
                                             "2025-07-19", "2025-10-18"};
    est = sl::estimate_next_earnings(uneven, "2025-10-20", &away);
    check(est && *est == "2026-01-17" && away == 89, "median gap used for uneven filings");

    // Empty and invalid input.
    check(!sl::estimate_next_earnings({}, "2025-10-20", &away), "no filings gives no estimate");
    check(!sl::estimate_next_earnings(quarterly, "bad-date", &away), "bad as_of gives no estimate");

    // analyze() integration: as_of 2026-01-10 is 4 days before the estimate.
    const long long start = sl::days_from_civil(2026, 1, 10) - 519;
    const auto bench = make_series(520, start, 400.0, 0.02, 0.0004);
    const auto stock = make_series(520, start, 100.0, 0.05, 0.0006);
    std::vector<std::string> filings = {"2025-01-15", "2025-04-16", "2025-07-16", "2025-10-15"};
    sl::NewsDaily news;
    sl::SocialBlock social;
    sl::SectorBlock sector;
    sl::Result r = sl::analyze("TEST", "Test Corp", stock, news, {}, {}, social, bench, sector,
                               filings);
    check(r.as_of == "2026-01-10", "analyze as_of matches the synthetic last date");
    check(r.earnings_next_est && *r.earnings_next_est == "2026-01-14",
          "analyze stores the next earnings estimate");
    check(r.earnings_days_away && *r.earnings_days_away == 4 && r.earnings_soon,
          "analyze flags earnings_soon inside 7 days");
    bool caution = false;
    for (const auto& w : r.warnings)
        if (w.find("Next earnings report is estimated around 2026-01-14") != std::string::npos &&
            w.find("signals near earnings are less reliable") != std::string::npos)
            caution = true;
    check(caution, "analyze adds the earnings caution line");
    check(!r.verdict_history.empty() && r.verdict_history.back().p == r.model_score,
          "analyze fills verdict_history ending at the model score");

    // Markdown report carries the new verdict-history table and earnings row.
    sl::CollectResult meta;
    const std::string rep = sl::render_report(r, meta);
    check(rep.find("## Verdict history (last 10 trading days)") != std::string::npos &&
              rep.find("| Date | Chance to beat SPY in 5 days | Verdict |") != std::string::npos,
          "report has the verdict history table");
    check(rep.find("Next earnings report (estimated from SEC filing dates)") != std::string::npos,
          "report has the earnings estimate row");
    check(rep.find("Next earnings report is estimated around 2026-01-14") != std::string::npos,
          "report shows the earnings caution");
}

void test_signal_rule_earnings_block() {
    sl::Result r;
    r.ticker = "TEST";
    r.label = "Buy";
    r.confidence = "High";
    r.model_ok = true;
    r.model_score = 0.56;
    r.price = 123.45;
    r.as_of = "2026-01-10";
    sl::Signal sig = sl::signal_for(r);
    check(sig.fire, "Buy fires when there is no earnings warning");
    r.earnings_soon = true;
    r.earnings_next_est = "2026-01-14";
    r.earnings_days_away = 4;
    sig = sl::signal_for(r);
    check(!sig.fire, "Buy does not fire when earnings are estimated within 7 days");
    check(sig.detail.find("No alert: next earnings report is estimated around 2026-01-14") !=
              std::string::npos &&
              sig.detail.find("4 days away") != std::string::npos,
          "blocked alert detail names the estimated date and days");
}

void test_csv_and_outcome() {
    std::vector<sl::SignalLogEntry> signals;
    sl::SignalLogEntry a;
    a.unix = 1766500000;
    a.date = "2026-12-14";
    a.ticker = "AAPL";
    a.label = "Leans up";
    a.confidence = "Moderate";
    a.score = 61.5;
    a.model_p = 0.5312;
    a.price = 274.25;
    a.source = "scan";
    a.result_date = "2026-12-21";
    a.result_5d = 1.2345;
    a.spy_5d = -0.4321;
    signals.push_back(a);
    sl::SignalLogEntry b;
    b.unix = 1766500999;
    b.date = "2026-12-15";
    b.ticker = "MSFT";
    b.label = "No clear edge";
    b.confidence = "Low";
    b.score = 0.0;
    b.model_p = 0.5011;
    b.price = 470.1;
    b.source = "cli";
    signals.push_back(b);

    const std::string csv = sl::signals_to_csv(signals);
    const auto back = sl::signals_from_csv(csv);
    check(back.size() == 2, "signals CSV round-trips both rows");
    if (back.size() == 2) {
        check(back[0].unix == a.unix && back[0].date == a.date && back[0].ticker == a.ticker &&
                  back[0].label == a.label && back[0].confidence == a.confidence &&
                  close_to(back[0].score, a.score) && close_to(back[0].model_p, a.model_p) &&
                  close_to(back[0].price, a.price) && back[0].source == a.source &&
                  back[0].result_date == a.result_date && back[0].result_5d &&
                  close_to(*back[0].result_5d, *a.result_5d) && back[0].spy_5d &&
                  close_to(*back[0].spy_5d, *a.spy_5d),
              "signal row with outcome survives the round trip");
        check(back[1].ticker == b.ticker && back[1].label == "No clear edge" &&
                  !back[1].result_5d && back[1].source == "cli",
              "pending signal row survives the round trip");
    }
    check(sl::signals_from_csv("").empty() && sl::signals_from_csv("garbage\n").empty(),
          "signals parser tolerates empty and bad input");
    check(sl::signals_from_csv(sl::signals_to_csv({})).empty(), "empty signal list round-trips");

    std::vector<sl::PaperPosition> paper;
    sl::PaperPosition p;
    p.ticker = "NVDA";
    p.entry_date = "2026-11-02";
    p.entry_price = 200.5;
    p.label = "Buy";
    p.model_p = 0.5401;
    p.spy_entry = 681.2;
    p.last_date = "2026-12-21";
    p.last_price = 210.0;
    p.spy_last = 690.0;
    paper.push_back(p);
    sl::PaperPosition q;
    q.ticker = "T";
    q.entry_date = "2026-12-14";
    q.entry_price = 24.0;
    q.label = "Leans up";
    q.model_p = 0.525;
    q.last_date = "2026-12-14";
    q.last_price = 24.0;
    paper.push_back(q);
    const auto pback = sl::paper_from_csv(sl::paper_to_csv(paper));
    check(pback.size() == 2, "paper CSV round-trips both rows");
    if (pback.size() == 2) {
        check(pback[0].ticker == "NVDA" && close_to(pback[0].spy_entry.value_or(0), 681.2) &&
                  close_to(pback[0].spy_last.value_or(0), 690.0) &&
                  close_to(pback[0].last_price, 210.0) && pback[0].last_date == "2026-12-21",
              "paper row with SPY prices survives the round trip");
        check(pback[1].ticker == "T" && !pback[1].spy_entry && !pback[1].spy_last &&
                  pback[1].label == "Leans up",
              "paper row without SPY prices keeps the empty optionals");
    }
    check(sl::paper_from_csv("").empty(), "paper parser tolerates empty input");

    // Outcome lookup: 5 trading days after the first bar.
    std::vector<sl::PriceDay> prices, bench;
    for (int i = 0; i < 10; ++i) {
        sl::PriceDay d;
        d.date = "2026-12-" + std::string(i + 1 < 10 ? "0" : "") + std::to_string(i + 1);
        d.close = 100.0 + i;
        prices.push_back(d);
        sl::PriceDay sp;
        sp.date = d.date;
        sp.close = 500.0 + 2.0 * i;
        bench.push_back(sp);
    }
    double r5 = 0.0, s5 = 0.0;
    std::string rd;
    check(sl::signal_outcome(prices, bench, "2026-12-01", r5, s5, rd),
          "signal_outcome finds 5 trading days");
    check(rd == "2026-12-06" && close_to(r5, 5.0, 1e-6) && close_to(s5, 2.0, 1e-6),
          "signal_outcome computes stock and SPY moves over the same dates");
    check(!sl::signal_outcome(prices, bench, "2026-12-06", r5, s5, rd),
          "signal_outcome returns false when fewer than 5 days remain");
    check(sl::signal_outcome(prices, {}, "2026-12-01", r5, s5, rd) && close_to(s5, 0.0),
          "signal_outcome works without benchmark prices");
}

}  // namespace

int main() {
    test_verdict_history();
    test_earnings();
    test_signal_rule_earnings_block();
    test_csv_and_outcome();
    std::printf(g_fail == 0 ? "ALL APP FEATURE TESTS PASSED\n" : "%d TEST(S) FAILED\n", g_fail);
    return g_fail == 0 ? 0 : 1;
}
