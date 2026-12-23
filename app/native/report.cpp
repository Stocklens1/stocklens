// StockLens report builder: Markdown output, ported from report.py.
#include "core.h"

#include <cstdio>
#include <string>
#include <vector>

namespace sl {
namespace {

const char* kDisclaimer =
    "This is a statistics tool, not financial advice. Past reactions to similar "
    "news do not repeat on demand. Many things move a price: earnings, rates, "
    "index flows, single headlines. Use these numbers as one input, never as a "
    "signal to trade on its own.";

std::string pct0(double share) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.0f%%", share * 100.0);
    return std::string(buf);
}

// Integer with thousands separator and no plus sign, like Python's {:,.0f}.
std::string int_grouped(const std::optional<double>& v) {
    if (!v) return "n/a";
    return fmt_money(*v, 0);
}

std::string stats_line(const Stats* s) {
    if (!s) return "no data";
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "median %+.2f%% | up %.0f%% of the time | middle half %+.2f%% to "
                  "%+.2f%% | worst %+.2f%% | best %+.2f%%",
                  s->median, s->win * 100.0, s->p25, s->p75, s->worst, s->best);
    return std::string(buf);
}

std::string join_lines(const std::vector<std::string>& lines) {
    std::string out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i) out += '\n';
        out += lines[i];
    }
    return out;
}

}  // namespace

std::string render_report(const Result& r, const CollectResult& meta) {
    std::vector<std::string> lines;
    auto add = [&lines](const std::string& s) { lines.push_back(s); };

    add("# StockLens report - " + r.name + " (" + r.ticker + ")");
    add("");
    add("- Generated: " + local_stamp());
    add("- Last price date: " + r.as_of);
    add("- Exchange: " + (meta.exchange.empty() ? std::string("unknown") : meta.exchange) +
        " | Sector: " + (meta.sector.empty() ? std::string("unknown") : meta.sector));
    add("");
    add("## Verdict");
    add("");
    add("**" + r.label + "** - confidence " + r.confidence + " (model tilt " +
        fmt_signed(r.tilt, 2) + " on a -1 to +1 scale)");
    add("");
    for (const auto& reason : r.reasons) add("- " + reason);
    if (!r.warnings.empty()) {
        add("");
        add("Cautions:");
        for (const auto& warning : r.warnings) add("- " + warning);
    }

    add("");
    add("## Key numbers");
    add("");
    add("| Measure | Value |");
    add("| --- | --- |");
    add("| Price | " + fmt_money(r.price, 2) + " |");
    add("| Last day | " + fmt_pct(r.change_1d) + " |");
    add("| Last 20 trading days | " + fmt_pct(r.change_20d) + " |");
    add("| Last year | " + fmt_pct(r.change_1y) + " |");
    add("| News tone today | " + fmt_num(r.news_tone_today) + " |");
    add("| News tone, 1-year average | " + fmt_num(r.news_tone_avg) + " |");
    add("| Article count today | " + int_grouped(r.news_volume_today) + " |");
    add("| Article count vs normal | " + fmt_num(r.news_volume_z) + " std |");
    add("| Similar past days found | " + std::to_string(r.analog_count) + " |");
    if (r.model_ok)
        add("| Trained model: chance to beat SPY in 5 days | " +
            fmt_fixed(r.model_score * 100.0, 1) + "% |");
    if (!r.benchmark_ticker.empty())
        add("| Market benchmark | " + r.benchmark_ticker + " |");
    if (!r.sector_ticker.empty()) {
        std::string corr;
        if (r.sector_corr)
            corr = " (correlation " + fmt_fixed(*r.sector_corr, 2) + ")";
        add("| Sector fund | " + r.sector_ticker + corr + " |");
    }
    std::string p_text = "n/a";
    if (r.edge_p) p_text = "p = " + fmt_fixed(*r.edge_p, 2);
    add("| Chance of an edge this size by luck | " + p_text + " |");
    if (!r.earnings_dates.empty())
        add("| SEC result filings used | " + std::to_string(r.earnings_dates.size()) +
            ", last " + r.earnings_dates.back() + " |");
    if (r.earnings_next_est) {
        std::string est = *r.earnings_next_est;
        if (r.earnings_days_away)
            est += " (about " + std::to_string(*r.earnings_days_away) + " days away)";
        add("| Next earnings report (estimated from SEC filing dates) | " + est + " |");
    }

    add("");
    if (!r.verdict_history.empty()) {
        add("## Verdict history (last 10 trading days)");
        add("");
        add("| Date | Chance to beat SPY in 5 days | Verdict |");
        add("| --- | --- | --- |");
        const size_t start = r.verdict_history.size() > 10 ? r.verdict_history.size() - 10 : 0;
        for (size_t i = start; i < r.verdict_history.size(); ++i) {
            const VerdictPoint& v = r.verdict_history[i];
            add("| " + v.date + " | " + fmt_fixed(v.p * 100.0, 1) + "% | " + v.label + " |");
        }
        add("");
    }
    add("## What followed similar past days");
    add("");
    const int horizons[3] = {1, 5, 20};
    for (int h : horizons) {
        add("**After " + std::to_string(h) + " trading day(s)**");
        add("");
        add("- Similar days: " + stats_line(find_stats(r.analog_stats, h)));
        add("- Every day in the history: " + stats_line(find_stats(r.baseline_stats, h)));
        if (!r.spike_stats.empty())
            add("- Heavy-coverage days: " + stats_line(find_stats(r.spike_stats, h)));
        const Stats* ex = find_stats(r.excess_stats, h);
        if (ex && !r.benchmark_ticker.empty()) {
            add("- Similar days vs " + r.benchmark_ticker + ": median " +
                fmt_signed(ex->median, 2) + " points | ahead " + pct0(ex->win) +
                " of the time | worst " + fmt_signed(ex->worst, 2) + " | best " +
                fmt_signed(ex->best, 2));
        }
        const Stats* se = find_stats(r.sector_excess_stats, h);
        if (se && !r.sector_ticker.empty()) {
            add("- Similar days vs sector fund " + r.sector_ticker + ": median " +
                fmt_signed(se->median, 2) + " points | ahead " + pct0(se->win) +
                " of the time");
        }
        add("");
    }

    if (!r.analogs.empty()) {
        add("## The matched days");
        add("");
        add("| Date | Distance | News tone | Volume z | 20d momentum | +1d | +5d | +20d |");
        add("| --- | --- | --- | --- | --- | --- | --- | --- |");
        for (const auto& a : r.analogs) {
            add("| " + a.date + " | " + fmt_fixed(a.distance, 2) + " | " +
                fmt_num(a.tone, 2) + " | " + fmt_signed(a.volz, 1) + " | " +
                fmt_signed(a.mom20, 1) + "% | " + fmt_pct(a.fwd1) + " | " +
                fmt_pct(a.fwd5) + " | " + fmt_pct(a.fwd20) + " |");
        }
        add("");
    }

    if (!r.headlines.empty()) {
        add("## Recent headlines");
        add("");
        size_t count = r.headlines.size() < 40 ? r.headlines.size() : 40;
        for (size_t i = 0; i < count; ++i) {
            const Headline& item = r.headlines[i];
            add("- " + item.date + " - [" + item.title + "](" + item.url + ") (" +
                item.domain + ")");
        }
        add("");
    }

    if (!r.reddit.empty()) {
        add("## Reddit posts");
        add("");
        size_t count = r.reddit.size() < 30 ? r.reddit.size() : 30;
        for (size_t i = 0; i < count; ++i) {
            const RedditPost& post = r.reddit[i];
            add("- " + post.date + " - " + post.subreddit + " (" +
                std::to_string(post.score) + " points, " +
                std::to_string(post.comments) + " comments) - [" + post.title + "](" +
                post.url + ")");
        }
        add("");
    }

    add("## Social summary");
    add("");
    add("- " + r.social.line);
    add("");

    add("## Data sources");
    add("");
    for (const auto& source : meta.sources)
        add("- " + source.name + ": " + source.status + " - " + source.detail);
    for (const auto& note : meta.notes) add("- Note: " + note);

    add("");
    add("## How the match works");
    add("");
    add("Each trading day in the price history gets a feature vector: the average "
        "tone of the last five days with news, article volume measured against its "
        "own 60-day normal, the 20-day price move, and 20-day realised volatility. "
        "StockLens standardises those features, then picks the past days nearest to "
        "today in that space (weighted Euclidean distance, at least five trading "
        "days apart so one episode cannot fill the list). Days whose 20-day forward "
        "window holds an SEC earnings filing are skipped, because a profit report "
        "changes how a stock trades. It then reports the 1, 5 and 20 day returns "
        "that followed those days, next to the same statistics for every day in the "
        "history. The same returns are measured against SPY and against the sector "
        "fund for the company's SEC industry code, so a market-wide move is not "
        "counted as a signal. Finally it picks 600 random baskets of the same size: "
        "the share that shows an edge at least as large as the matched days is the "
        "chance figure in the report.");
    add("");
    add("## Disclaimer");
    add("");
    add(kDisclaimer);
    add("");

    return join_lines(lines);
}

}  // namespace sl
