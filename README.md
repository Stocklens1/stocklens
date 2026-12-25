# StockLens

A small native Windows stock tool: one ~1.8 MB `.exe` (C++17, Win32, no Python, no account, no telemetry). It scores 147 large US stocks from daily bars with a 9-term logistic model and gives a verdict: **Buy**, **Leans up**, or — most days — **No clear edge**.

This repository is the public record: app source, rules, results (including two searches that failed their holdout), and a live paper ledger.

**Not financial advice.** It is a research and paper-trading tool.

## Download (Windows)

Prebuilt exe: **[Releases → v0.1.0 → StockLens.exe](https://github.com/Stocklens1/stocklens/releases/tag/v0.1.0)**. Windows 10/11 x64, about 1.8 MB, no installer.

- The exe is unsigned, so SmartScreen may show a warning (More info, then Run anyway).
- This build is cross-compiled from `app/` with MinGW-w64 and has **not** been clicked through on Windows by the author yet. Please report breakage in Discussions.
- SHA-256: `6bac7a07aaf52a799933854e4e672f88e2e125e70b501e6d90b37695469fac69`

## What it does

- 8 tabs: Overview, Past matches, News, Social, Watchlist, Signals, Paper, Method.
- Overview: verdict, key numbers, 1-year price chart, 60-day verdict history, reasons in plain words.
- Past matches: past days that looked like today, with the 1, 5 and 20-day returns that followed.
- Watchlist with sortable columns and a Buy-only filter; alert scan; signal log CSV; paper portfolio CSV; earnings-date warning.
- Saved files stay local (`%LOCALAPPDATA%\StockLens`). No telemetry.

## The deployed model

Nine inputs, all known at the close:

1. 5-, 20- and 60-day price moves
2. 20- and 60-day moves minus SPY's (relative strength)
3. Distance from the 200-day average
4. SPY above its 200-day average (0/1)
5. SPY's 20-day move
6. Close's position in its 20-day range

Logistic regression. Target: the stock beats SPY over the next 5 trading days. Fit on daily data 2017-01..2024-09 (58 liquid US stocks + SPY). Labels: top 5% of scored days = Buy, next band down to top 10% = Leans up, everything else = No clear edge. It never says Sell or Leans down.

**Unseen holdout** — 8 stocks never used for fitting or selection (MCD, NKE, CAT, GS, UNH, LLY, T, SBUX), 2017–2026:

| | top 5% (Buy) | top 10% (Buy + Leans up) | all days |
|---|---:|---:|---:|
| rose over next 5 days | 61.8% | 55.4% | 54.4% |
| mean 5-day move | +1.60% | +0.49% | — |
| net per 5-day hold after 0.10% cost | +1.05% | +0.77% | — |
| win rate, net | 56.2% | 58.0% | — |
| random-entry luck p | 0.01 | 0.04 | — |

Caveats from the same report: signals often fire together on market-wide rebound days. Before costs, the top 5% beat SPY by only +0.23 points per signal over all years and **lagged** SPY by 0.59 points in 2025–2026. Low-score days were not reliably negative.

Full tables and the random-entry test: [docs/simulation_report.md](docs/simulation_report.md).

## The search I did not ship (2026-12-22)

A 15-hour search tried **166,493** candidate models on development stocks and kept the best one by walk-forward score. Scored once on the 8 unseen holdout stocks, the edge did not hold:

| holdout, 8 unseen stocks | top 5% long, 0.10% cost | random-entry p |
|---|---|---:|
| all years (728 trades) | 53.2% wins, +0.13% average per 5-day hold | 0.28 |
| 2025–2026 only | 54.6% wins, +0.30% average | 0.14 |

So it was not deployed. Full report: [docs/first_search_report.md](docs/first_search_report.md).

## The second search I did not ship (2026-12-24)

A longer search ran from 2026-12-23 00:15 UTC to 2026-12-24 06:28 UTC: 159 stocks + SPY, daily data from 2000, 57 inputs (it adds volume and sector-fund features), and 20 yearly walk-forward folds (2005–2024) on development stocks only. It tried **3,726** candidates and kept the best one by the same walk-forward rule (mean of 0.5 × top-5% net + 0.5 × top-10% net, minus 0.35 × the fold spread; 0.10% round-trip cost; no overlapping trades).

The best candidate used one input: `spy_ddown252` (how far SPY is below its 1-year high, in percent). Like the first search's winner, it is a market-timing rule: every stock gets the same score on a given day. The development folds looked strong: 20 of 20 positive, top 5% +2.48% net, top 10% +1.46% net.

Scored once on a **new** holdout of 12 unseen stocks (AON, ADSK, CHTR, CMG, DXCM, FAST, IDXX, TTWO, VRSK, WDAY, ON, KEYS), the edge did not hold:

| holdout, 12 unseen stocks | top 5% / 10% long, 0.10% cost | random-entry p |
|---|---|---:|
| all years (3,186 trades) | 49.8% wins, +0.02% average per 5-day hold | 0.73 |
| 2025–2026 only (324 trades) | 43.5% wins, −0.75% average | — |

So it was not deployed. The deployed 9-term model is unchanged. Full report: [docs/second_search_report.md](docs/second_search_report.md).

## Live paper ledger

Since 2026-12-22 the live tracker (`live/`) scores the 147 development stocks after each US close with the deployed model, compiled from the same C++ code. The 12 new holdout stocks are never fetched or scored.

- Every verdict is recorded in [live/predictions.csv](live/predictions.csv). Outcomes mature 5 trading days later; the table and stats are in [live/REPORT.md](live/REPORT.md).
- Paper portfolio: $1,000 per alert-level pick (Buy or Leans up), 0.10% round-trip cost, exit at the close 5 trading days later, one open position per ticker.
- Headlines behind each pick are saved at entry in [live/stories.csv](live/stories.csv).
- Daily notes: [live/JOURNAL.md](live/JOURNAL.md).

First closes (through 2026-12-24): 3 market days scored (2026-12-22, 12-23, 12-24), 441 prediction rows, **0 Buy**, 4 Leans up (BIIB, CRM, HUM on 12-22; MU on 12-24), 4 open paper positions. No outcome has matured yet; the first 5-day outcomes are due after the 2026-12-30 close. 2026-12-25 is a market holiday.

## Build (Windows)

Requires MinGW-w64 (`g++`, `windres`) on PATH.

```
cd app
build.bat
```

This produces `dist\StockLens.exe`. Then run `StockLens.exe`, or `StockLens.exe --selftest AAPL`, `StockLens.exe --scan AAPL,MSFT,NVDA`, `StockLens.exe --report AAPL`. Full manual: [docs/README.md](docs/README.md).

Price data is not in this repository (Yahoo Finance adjusted daily bars). The app fetches it on first use; the live tracker downloads its own cache with `python3 live/run_daily.py`.

## Repository layout

```
app/    Win32 app source (C++17), build.bat, tools
docs/   Full manual, simulation report, two failed-search reports
live/   Live paper tracker (Python 3, standard library only), its C++ scorer, current record
```

## Limits

- Windows only. Daily bars only. US large caps only. Long only. No intraday.
- Yahoo data can be delayed, revised or missing; adjusted closes differ by provider.
- A 9-term linear model is a small statistical tilt, not a prediction machine. Most days it says nothing.
- Past results, including the holdouts, do not promise future results.

## Feedback

Use [Discussions](https://github.com/Stocklens1/stocklens/discussions). Specific questions:

1. Is a 9-term linear model on daily bars worth shipping in a desktop tool, or too simple to bother with?
2. Is "No clear edge" on most days honest and useful, or just boring?
3. Does a live paper ledger with losses included change your trust in a tool like this?
4. What would make you keep it open: alerts, notes, exports, something else?
5. Is there a reason to trust a native Windows-only tool in 2026?
