# Live paper tracker (Linux side)

This folder keeps StockLens scoring **new** market days with the deployed model and turns every daily verdict into a paper record with real news stories attached. It also stores the feature vectors and 5-day outcomes for future training on live data.

It is separate from the Win32 app in the parent folder. It compiles the app's own `native/analysis.cpp`, so the score is the same deployed 9-term model (same weights, cuts and feature formulas). It does **not** change the app or the running training search.

## Run

```bash
cd sti
g++ -std=c++17 -O2 -I native live/score_main.cpp -o live/score   # rebuild after analysis.cpp changes
python3 live/run_daily.py                                          # one daily step (idempotent)
bash live/loop.sh                                                  # supervisor: training keepalive + daily step every 15 min
```

`run_daily.py` checks the latest SPY bar first. If that date is already in `state.json`, it exits in a few seconds. On a new market day it downloads data and writes everything below.

## What one daily step does

1. **Data.** Yahoo Finance daily adjusted close and volume for 3 years: 147 development stocks, SPY, and 11 SPDR sector ETFs (`cache/` and `cache/sectors/`). Sector files are matched with `data/sector_map.csv`. The 12 holdout tickers are never fetched or scored.
2. **Score.** `live/score` computes the model probability, verdict (Buy / Leans up / No clear edge), and 55 features for the latest close.
3. **Record.** Appends to `predictions.csv` and `features.csv` (replace-by-date, so re-runs do not duplicate rows).
4. **Mature.** Predictions older than 5 trading days get their outcome in `outcomes.csv`: 5-day return, SPY 5-day return, excess return, and binary targets `label_up` / `label_beat`. `features_matured.csv` joins features + targets for future training.
5. **Paper portfolio.** Every alert-level verdict (Buy or Leans up) opens a $1,000 notional position at that close; one open position per ticker; exits at the close 5 trading days later; net return subtracts 0.10% round-trip cost; compared with SPY over the same days.
6. **Stories.** For each new paper pick, the top headlines are fetched from Google News RSS and Yahoo Finance RSS and saved to `stories.csv` with links. This is the "live stock story" behind each pick, kept as evidence for later analysis.
7. **Report.** Rewrites `REPORT.md` and appends a dated entry to `JOURNAL.md`.

## Honest notes

- Yahoo daily bars need three guards (`clean_chart` in `run_daily.py`), all checked on 2026-12-23: (a) the live session bar has a real close during market hours, so the bar dated with `meta.currentTradingPeriod.regular.end` is dropped until 15 minutes after that session ends; (b) after the close a null close is filled from `meta.regularMarketPrice`/`Volume` only when `regularMarketTime` is for that bar and at least 15 minutes old (2026-12-22: SPY 728.70); (c) Yahoo can leave the previous day's bar null after the next session starts, so a missing bar keeps the last good cached value for that date. At 19:34 UTC on 2026-12-23 an early version scored a partial intraday bar; those 147 rows were removed, the cache was restored from `data/`, and `run.log` records it.
- The live rows are out-of-sample in time (dates after the training data ends), but their 5-day windows overlap and the sample is small. `REPORT.md` says how many rows are matured. **Do not tune the model on these rows.** Use them first as monitoring: AUC, win rate and average excess vs SPY, split by verdict band.
- `MIN_LIVE_FOR_TRAINING = 500` in `run_daily.py`: after at least 500 matured rows, live rows can be added to a future training run as extra out-of-sample data (with time-series folds and the same cost/baseline rules). That code is not written yet on purpose; the live sample must exist first.
- Only long ideas are tracked (the deployed model has no Sell verdict). Entry is the signal-day close with no slippage beyond the 0.10% cost; that is optimistic for a real order, like the app's own paper tab.
- Holdout tickers: AON, ADSK, CHTR, CMG, DXCM, FAST, IDXX, TTWO, VRSK, WDAY, ON, KEYS.

## Files

| File | Content |
|---|---|
| `score_main.cpp`, `score` | C++ scorer built from `../native/analysis.cpp` |
| `run_daily.py` | daily fetch, score, paper, stories, report |
| `loop.sh` | supervisor loop and training keepalive |
| `universe.txt`, `sector_etfs.txt` | 147 development tickers; 11 sector ETFs |
| `cache/` | Yahoo daily CSVs: stocks, SPY, `.name` files, `sectors/` |
| `predictions.csv` | date, ticker, p, label, close, spy_close |
| `features.csv` | date, ticker + 55 feature columns |
| `outcomes.csv` | matured 5-day outcomes and targets |
| `features_matured.csv` | features joined with matured targets (training-ready) |
| `paper.csv` | paper portfolio, open and closed positions |
| `stories.csv` | headlines captured at entry for paper picks |
| `REPORT.md`, `JOURNAL.md` | live evaluation and dated log |
| `state.json`, `run.log`, `heartbeat.log`, `supervisor.log` | state, run logs, loop heartbeat |
