# StockLens

A small Windows desktop app. Type a ticker. It finds past days that looked like
today, shows what the price did next, and gives a verdict from a logistic model
trained and tested on 10 years of daily prices for 58 US stocks.

## Use the app

Double-click `dist/StockLens.exe`. No install, no Python, no API key.

1. Type a ticker in the box (for example `AAPL`, `MSFT`, `NVDA`, `AMD`, `TSLA`).
2. Press **Analyze**. First run takes about one to two minutes because the news
   source is rate limited and polite. Repeat runs use a local cache and are faster.
3. Read the tabs:
   - **Overview** - the verdict, key numbers, a one-year price chart with the matched
     days marked, a 60-day verdict history strip, and the reasons in plain words.
     The **Add to paper portfolio** button marks the checked ticker as a paper trade.
   - **Past matches** - the past days closest to today, with the 1, 5 and 20 day
     returns that followed each one.
   - **News** - recent headlines. Double-click to open one.
   - **Social** - Reddit threads and StockTwits posts.
   - **Watchlist** - add tickers and compare their verdicts in one table. It shows
     price, moves, the sector fund and its 20-day move, the model chance, the
     verdict, confidence and a note (for example `earnings ~3d`). Click a column
     header to sort; click again to reverse. **Buy only** hides all other rows.
     The list run reads prices and SPY (needed by the model), the sector fund,
     plus cached news tone and earnings dates when available, so it is faster.
     Double-click a row to run the full check on that ticker.
   - **Signals** - the alert log. Each alert from the silent scan or `--scan` is
     saved here with its score, model chance and price. **Update results** fills
     the 5-trading-day result and the same move in SPY once enough days have
     passed. **Add selected to paper** copies an old alert into the paper list.
   - **Paper** - a paper portfolio with no real money. Each position is $1,000 at
     the entry price, next to the same move in SPY. **Update prices** reads the
     latest closes; the line above the table shows the average return and how
     many positions beat SPY.
   - **Method** - what the app does, what it cannot do, and which sources worked
     on this run.
4. **Save report** writes a Markdown file with all of it.

**Earnings warning**: the app reads past SEC result filing dates and estimates
when the next report is due (median gap of the last quarterly filings). When a
report is estimated within 7 days, the Overview shows a caution and the silent
scan sends no alert for that ticker. The estimate is a rough calendar, not a
confirmed date.

The signal log and paper portfolio are saved in `%LOCALAPPDATA%\StockLens`
(`signals.csv` and `paper.csv`), next to the app settings.

Press **F5** to run a check and **Ctrl+S** to save the report. The four cards at
the top show the price, the one-day move, the 20-day move and the verdict.

**Dark mode**: the switch in the top right changes the whole window to a dark
theme. The app remembers your choice.

**Tray and silent scan**: press the X to hide the window in the tray; the app
keeps running. Right-click the tray icon for Open, Silent scan, Scan now and
Exit. When silent scan is on and the window is hidden, a low-priority background
thread reads each watchlist ticker about every 15 minutes with the light data
set (prices, SPY and the sector fund). It pauses between tickers and stays quiet
when the window is open. If the trained model says Buy or Leans up, today's news
tone is not very negative, and no earnings report is estimated within 7 days,
Windows shows a notification. Each fired alert is also saved to the signal log.
Click the notification to open the app
with that ticker filled in. Each ticker notifies at most once in 12 hours.
Closing the window does not scan while you have a check running.

Without the window:

```
StockLens.exe --report AAPL
StockLens.exe --report NVDA --out C:\reports\nvda.md
StockLens.exe --selftest AAPL
StockLens.exe --scan AAPL,MSFT,NVDA
StockLens.exe --fetch-history AAPL,MSFT,SPY
StockLens.exe --simulate
StockLens.exe --train-loop --hours 15
```

This writes the Markdown report and opens no window. Use it from a script or a
scheduled task. `--selftest` reads one ticker and prints the key numbers, so
you can check that the data pipeline works (it now also prints the estimated
next earnings date and the latest verdict-history point). `--scan` runs the
silent-scan alert rule on each ticker in the list and prints the score and the
decision; each fired alert is also saved to the signal log. `--fetch-history`
saves 10 years of daily prices and volume to `data\prices`. `--fetch-tone` saves cached GDELT news tone to `data\tone`. `--simulate` trains the model, runs the walk-forward tests and writes `simulation_report.md`. `--train-loop` runs a long search over model inputs on its own clock. It saves progress in `marathon/`, can resume after a restart, and writes `marathon/final_report.md` when the clock ends.

## What it reads

| Data | Source | Key |
| --- | --- | --- |
| Daily prices, 2 years | Yahoo Finance chart | none |
| News tone and article count, 1 year | GDELT DOC 2.0 | none |
| Headlines | GDELT + Yahoo Finance news | none |
| Reddit posts | PullPush + Arctic Shift archives | none |
| Trader chatter | StockTwits public stream | none |
| Market index | SPY through Yahoo Finance | none |
| Sector fund | 12 ETFs through Yahoo Finance, picked by SEC industry code | none |
| Earnings report dates and industry code | SEC EDGAR submissions | none (user agent only) |
| Public attention (fallback) | Wikipedia page views | none |

X/Twitter is not included. Its API is paid, so trader chatter comes from
StockTwits, which posts with explicit bullish/bearish tags.

## How the comparison works

Each past trading day gets four numbers:

1. news tone (the average tone of the last five days with coverage),
2. article volume against its own 60-day normal (a z-score),
3. the 20-day price move,
4. 20-day realised volatility.

The app standardises those four, then picks the 25 past days nearest to today's
values, never two within five trading days of each other. A day is skipped when
an SEC earnings filing falls inside its 20-day forward window, because a profit
report changes how a stock trades. The app reports the 1, 5 and 20 day returns
after the matched days, next to the same numbers for all days in the history.

The same returns are measured against SPY and against a sector fund, so a
market-wide move is not counted as a signal. The sector fund comes from the
company's SEC industry code, for example 3571 (electronic computers) to XLK.

A shuffle test draws 600 random baskets of the same size. The share with an edge
at least as large as the matched days is the p value. A low p means luck is an
unlikely explanation. The matched days are context only: the simulation showed
they did not predict returns well enough to drive the verdict.

## How the verdict is trained

The verdict comes from a logistic regression trained by `--simulate`. Training
data: 10 years of daily prices for 58 liquid US stocks plus SPY, from
`data\prices`. The target: the stock beats SPY over the next 5 trading days.
Nine inputs, all known on the day: 5, 20 and 60 day price moves, the 20 and 60
day moves minus SPY's, the distance from the 200-day average, SPY above its
200-day average (0/1), SPY's 20-day move, and the close's position in its 20-day
range.

The split is by date: 2017-01 to 2023-01 for fitting, 2023-01 to 2024-09 to pick
one model from a small list, 2024-09 to 2026-12 for the time test. Eight stocks
(MCD, NKE, CAT, GS, UNH, LLY, T, SBUX) never entered fitting or selection. The
final weights were refit on 2017-01 to 2024-09 only.

On the 8 unseen stocks (2017-2026): the top 5% of model days rose 61.8% of the
time (mean +1.60%) and the top 10% rose 55.4% (mean +0.49%), against 54.4% for
all days. With 0.10% cost per round trip and no overlapping trades: top 5% made
+1.05% per 5-day hold on average (56.2% wins, all 8 stocks positive, random-entry
luck p = 0.01); top 10% made +0.77% (58.0% wins, all 8 stocks positive, p = 0.04).
In the 2025-2026 slice the top 5% made +1.67% on average and was positive on all
8 stocks. These signals often fire together on market-wide rebound days, and
against SPY the edge is small: before costs, the top 5% beat SPY by +0.23
points per signal on average over all years, and lagged SPY by 0.59 points in
2025-2026. Low-score
days were not reliably negative, so the model never says Sell or Leans down.

The app labels the top 5% of scored days Buy, the next band down to the top 10%
Leans up, and everything else No clear edge. Full tables and the random-entry
test are in `simulation_report.md`.

### The 15-hour search (2026-12-22)

A long search ran for 15 hours on 147 stocks: 139 development stocks and the
same 8 holdout stocks. It tried 166,493 candidates. The inputs could be any
subset of 45 features, all computed from prices and SPY alone. The search
covered 84 hand-written sets, every 1, 2 and 3 feature subset, then random and
mutated sets. Each candidate was fitted on 6 yearly walk-forward folds
(2019-2024) of development stocks only, with a 10-day gap. The score was the
mean across folds of (0.5 x top-5% net + 0.5 x top-10% net), minus 0.35 x the
fold-to-fold spread. The 8 holdout stocks never entered a fit or a score until
the end.

The best candidate used only three market inputs: `mkt_drop5` (SPY fell more
than 2.5% in 5 days), `spy_ret1` (SPY's one-day return) and `spy_dist200` (SPY
above its 200-day average). It is a market-timing rule, not a stock picker: on
a given day it gives every stock the same score. On the development folds it
scored 2.239 (top 5% +3.52% net, top 10% +1.65% net, 6 of 6 folds positive).
On the 2025-2026 development time test, its top 5% band rose 66.5% of the time
(mean +2.44%), and non-overlapping top 5% trades made +4.71% net on average
(luck p = 0.003).

On the 8 unseen holdout stocks (2018-2026) the edge did not hold. The top 5%
trades made +0.13% net per 5-day hold on average (728 trades, 53.2% wins,
7 of 8 stocks positive; random-entry luck p = 0.28). Top 10% trades made
+0.12% (52.6% wins, p = 0.29). In the 2025-2026 slice the top 5% made +0.30%
(54.6% wins, p = 0.14). Low-score days actually did better than high-score
days on the holdout stocks. The development edge came from a few market-wide
days: in the 2025-2026 development test the top 5% band held 695 stock-days
(five days x 139 stocks), and all 278 non-overlapping top 5% trades fell in
2025. The holdout stocks did not share that move.

So the search did not produce a model that beats the deployed one out of
sample. The deployed weights and cuts were not changed. Full tables are in
`marathon/final_report.md`; the candidate model is in
`marathon/deploy_model.txt` and was not applied.

### Longer history, stock-level inputs and a new holdout (2026-12-23)

After the 15-hour search the data and trainer were upgraded for a new, longer
search:

- **More history.** Daily prices and volume for all stocks and SPY were fetched
  again from 2000-01-03 to 2026-12-22 (Yahoo adjusted close): 159 stocks plus
  SPY, about 6,700 bars each. `data/sectors/` holds the 11 SPDR sector funds and
  `data/sector_map.csv` maps every stock to its sector fund.
- **New locked-away holdout.** The old 8 holdout stocks now count as development
  stocks. Twelve stocks that were never in the data before are the new holdout:
  AON, ADSK, CHTR, CMG, DXCM, FAST, IDXX, TTWO, VRSK, WDAY, ON and KEYS. They
  never enter a fit or a selection score; the search scores them once, at the
  end.
- **Stock-level inputs.** The feature pool now has 57 inputs. It adds volume
  surge (log volume z-score against the prior 60 days), volume trend, volatility
  ratios, distance from the 50-day average, and strength against the stock's
  sector fund: 5, 20 and 60 day moves minus the sector fund, sector momentum,
  whether the sector fund is above its 50-day average, and its distance from the
  200-day average. All use data up to the decision day only.
- **Longer walk-forward test.** Every candidate is fitted on 20 yearly folds
  (test years 2005-2024) of development stocks only, with a 10-day gap before
  each test year. The selection rule is the same: mean over folds of (0.5 x
  top-5% net + 0.5 x top-10% net) minus 0.35 x the spread, with 0.10% round-trip
  cost and no overlapping trades. The search covers hand-written sets, a small
  grid, every 1- and 2-feature subset of the 57 inputs, then random and mutated
  sets around the best. Scores are not comparable with the 2019-2024 run above
  because the data, folds and inputs changed.

The run started on 2026-12-23 00:15 UTC and ended on 2026-12-24 06:30 UTC. It
tried 3,726 candidates. The best used one input, `spy_ddown252` (SPY's
distance below its 1-year high): another market-timing rule that gives every
stock the same score on a given day. On the development folds it scored 1.624
(20/20 folds positive, top 5% +2.48% net, top 10% +1.46% net). On the 12
unseen holdout stocks the edge did not hold: top 5% / top 10% trades made
+0.02% net per 5-day hold (3,186 trades, 49.8% wins, random-entry luck
p = 0.73); 2025-2026 only: -0.75% (43.5% wins). So it was not deployed:
`marathon2/deploy_model.txt` was not applied and the deployed nine-term model
is unchanged. Full tables are in `marathon2/final_report.md`.

The app's live feature builder (`model_features` in `native/analysis.cpp`) now
computes the same inputs: it reads volume from Yahoo's price history and the
sector fund from `collect()`, adds the volume-surge, volume-trend and sector
relative features, and keeps the sector alignment causal. A comparison against
the trainer on 73 ticker-date cases (16 tickers, 2019-2026) matched every
feature value (0 differences). The deployed model is still the old nine-term
one; `tools/apply_model.py` can copy in a new model when one passes the holdout
test.

Known limits of this data: the sector map uses today's GICS sector for all
years, and both the stocks and the index members are survivors of today. XLC
and XLRE sector history starts in 2018 and 2015, so sector features are marked
unavailable before that.

## Live paper tracker (Linux side, 2026-12-23)

The folder `live/` scores new market days with the deployed model and keeps a
paper record, separate from the Win32 app. It compiles the app's own
`native/analysis.cpp` with `live/score_main.cpp`, so the probability, verdict
and 55 features come from the same code and weights. It does not change the
app or the training search.

- **Universe:** 147 development stocks, SPY and the 11 SPDR sector ETFs. The 12
  holdout stocks are never fetched or scored.
- **Each new market day:** `live/run_daily.py` checks the latest SPY bar, then
  downloads 3 years of Yahoo adjusted daily prices and volume, scores every
  stock, and appends to `live/predictions.csv` and `live/features.csv`.
- **Outcomes for training:** after 5 trading days each prediction gets its
  return, SPY return, excess return and targets in `live/outcomes.csv`.
  `live/features_matured.csv` joins features and targets so a later training
  run can use live rows. Live rows are only monitored until at least 500 have
  matured (the counter is in `live/REPORT.md`); they are never used to tune the
  model.
- **Paper portfolio:** Buy or Leans up opens a $1,000 notional position at that
  close, one per ticker at a time, exit 5 trading days later, 0.10% round-trip
  cost, always compared with SPY. It is recorded in `live/paper.csv`.
- **Live stories:** for each new paper pick, Google News and Yahoo Finance RSS
  headlines are saved with links in `live/stories.csv` (quote pages dropped).
- **Report:** `live/REPORT.md` shows the latest scores, the live evaluation
  (win rate, beat-SPY rate, average excess, rank AUC) and the paper record.
  `live/JOURNAL.md` is the dated log. `live/loop.sh` is the supervisor: it
  keeps the training search alive, rebuilds `live/score` when the model code
  changes, and runs the daily step every 15 minutes (it exits fast when no new
  market day exists). `live/heartbeat.log` shows the loop is alive.

First run, 2026-12-22 close: 147 stocks scored, 0 Buy, 3 Leans up (BIIB 0.526,
CRM 0.525, HUM 0.524), 3 paper positions opened, 18 headlines saved. On
2026-12-23 01:10 UTC the latest Yahoo bar was 2026-12-22; Yahoo left that bar's
`close` empty, so the fetcher uses `regularMarketPrice` and
`regularMarketVolume` for it (SPY 728.70), but only when `regularMarketTime`
is at least 15 minutes old, so an intraday partial bar is never scored.

Honest notes: the live sample is small and its 5-day windows overlap; the
paper entry uses the signal-day close with no slippage beyond the 0.10% cost;
only long ideas are tracked. Do not treat early live results as proof.

## Limits

- It cannot predict a price. The model gives a modest lean over 5 days, mostly
  from buying pullbacks in strong uptrends when the market dips. It has no
  reliable down signal.
- The 5-day signals cluster on market-wide rebound days, so the number of
alone trades overstates the independent evidence.
- A 15-hour search in December 2026 found a market-timing model with much
  higher development scores, but it had no reliable edge on the 8 unseen
  stocks. It was not deployed. A second, longer search (3,726 candidates, 57
  inputs, 12 new unseen holdout stocks) also failed its holdout and was not
  deployed. Neither search beat the simple nine-term model out of sample.
- The earnings warning uses an estimate from past SEC filing dates, not a
  confirmed earnings calendar. Companies sometimes change their report dates.
- The signal log and paper portfolio are a manual track record, not proof of
  future returns. Paper positions use the latest close, not live quotes or
  real fills, and do not pay the 0.10% cost charged in the simulations.
- The live paper tracker (`live/`) is a separate Linux-side script, not part of
  the exe. Its forward record is still tiny and its 5-day windows overlap.
- GDELT is often rate limited, so most tickers have no news tone. The verdict
  does not need it.
- GDELT matches text, not meaning. Some articles in the tone series are only
  loosely about the company.
- The Reddit archives are free and sometimes overloaded. The app says when a
  source fails and uses what is left.
- Data sources change without notice. Check the **Method** tab.

## Build it yourself

Needs a C++17 compiler for Windows with `windres`. This build uses TDM-GCC 10.3.

```
build.bat
```

`build.bat` compiles the C++ files and writes `dist/StockLens.exe`. The exe is
static, about 1.5 MB, and needs no runtime or Python.

Check it without the window: `dist\StockLens.exe --selftest AAPL`

Training and simulation use the cached CSVs in `data\`:

```
dist\StockLens.exe --fetch-history AAPL,MSFT,...   download 10-year prices and SPY
dist\StockLens.exe --simulate                      train, test and write simulation_report.md
```

## Files

- `native/ui.cpp` - the Win32 window, worker thread, watchlist, signals, paper portfolio and command line
- `native/analysis.cpp` - features, matching, benchmark returns, shuffle test, trained verdict, verdict history, earnings estimate, signal/paper CSV helpers
- `native/sim.cpp` - data fetch, rule scan, logistic training, walk-forward and trading tests, training loop
- `native/sources.cpp` - all network calls, caching and retries
- `native/net.cpp` - WinHTTP, the JSON reader and the disk cache
- `native/report.cpp` - the Markdown report
- `native/core.h` - shared data types
- `native/app.ico` - the app icon
- `native/app.rc`, `native/app.manifest` - icon, visual styles and DPI
- `data/prices`, `data/tone` - cached daily prices/volume and news tone for training (159 stocks + SPY)
- `data/sectors`, `data/sector_map.csv` - 11 SPDR sector fund price files and the stock-to-fund map
- `simulation_report.md` - latest full simulation output for the deployed model (made with the earlier 58-stock data)
- `marathon/` - 15-hour search output: `final_report.md`, `deploy_model.txt` (not deployed), `state.txt`, `log.txt`, `results.csv`
- `marathon2/` - long-history search 2026-12-23/24: `final_report.md`, `deploy_model.txt` (not applied), `state.txt`, `log.txt`, `results.csv`
- `tools/apply_model.py` - copies a deploy model into `native/analysis.cpp`
- `tools/fetch_long_history.py` - fetches the long price history, sector funds and sector map
- `live/` - Linux-side live paper tracker: `score_main.cpp`, `run_daily.py`, `loop.sh`, `universe.txt`, `sector_etfs.txt`, `README.md`, `REPORT.md`, `JOURNAL.md`, `predictions.csv`, `features.csv`, `outcomes.csv`, `features_matured.csv`, `paper.csv`, `stories.csv`, `state.json`
- `test/app_features_test.cpp` - Linux test for verdict history, earnings estimate, CSV helpers and alert suppression
- `test/live_features_dump.cpp`, `test/sim_features_dump.cpp` - feature parity dumps (live vs trainer)

Not financial advice.
