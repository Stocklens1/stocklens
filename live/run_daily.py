#!/usr/bin/env python3
"""Daily live paper tracker for StockLens (Linux side; separate from the Win32 app).

What it does on each new US market day:
  1. Checks the latest SPY bar from Yahoo Finance. If that date is already
     processed, it exits (idempotent; safe to run from the loop every 15 min).
  2. Downloads ~3 years of daily adjusted prices and volume for the 147
     development stocks, SPY, and the 11 SPDR sector ETFs into live/cache/.
     The 12 holdout tickers are never fetched or scored.
  3. Runs live/score (built from native/analysis.cpp) to compute the deployed
     model's probability, label, and full feature vector for each stock.
  4. Appends predictions to predictions.csv and features to features.csv.
  5. Matures outcomes 5 trading days later into outcomes.csv and
     features_matured.csv (features + targets, ready for future training).
  6. Tracks a paper portfolio: every alert-level verdict (Buy or Leans up)
     opens a $1,000 notional position at that close, exits 5 trading days
     later, and charges 0.10% round-trip cost. Only one open position per
     ticker at a time.
  7. Fetches actual news headlines (Google News RSS + Yahoo Finance RSS) for
     new paper picks -> stories.csv, so each live pick has its story on record.
  8. Rewrites REPORT.md and appends to JOURNAL.md.

No third-party Python packages. Run:  python3 live/run_daily.py
"""
from __future__ import annotations

import csv
import datetime as dt
import json
import math
import os
import re
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
import xml.etree.ElementTree as ET
from pathlib import Path

HERE = Path(__file__).resolve().parent
STI = HERE.parent
CACHE = HERE / "cache"
SECT = CACHE / "sectors"
TMP = HERE / ".tmp"
UA = (
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"
)
HOLDOUT = {"AON", "ADSK", "CHTR", "CMG", "DXCM", "FAST", "IDXX", "TTWO", "VRSK", "WDAY", "ON", "KEYS"}
COST_PCT = 0.10          # round-trip cost, percent (same as the simulations)
HOLD_DAYS = 5            # trading-day hold
MIN_LIVE_FOR_TRAINING = 500  # matured rows before live rows may join training

PRED_COLS = ["date", "ticker", "p", "label", "close", "spy_close"]
OUT_COLS = [
    "date", "ticker", "label", "p", "entry_close", "exit_date", "exit_close",
    "fwd5_pct", "spy_fwd5_pct", "exc5_pct", "label_up", "label_beat",
]
PAPER_COLS = [
    "entry_date", "ticker", "label", "p", "entry_price", "spy_entry",
    "last_date", "last_price", "spy_last", "status", "exit_date", "exit_price",
    "spy_exit", "ret_pct", "spy_ret_pct", "edge_net_pts",
]
STORY_COLS = ["date", "ticker", "source", "title", "link", "published"]


def now_utc() -> dt.datetime:
    return dt.datetime.now(dt.timezone.utc)


def log(msg: str) -> None:
    print(f"[{now_utc().strftime('%Y-%m-%d %H:%M:%S')}Z] {msg}", flush=True)


# ---------------------------------------------------------------- csv helpers
def read_rows(path: Path) -> list[dict]:
    if not path.exists():
        return []
    with path.open(newline="", encoding="utf-8") as f:
        return list(csv.DictReader(f))


def read_table(path: Path) -> tuple[list[str], list[dict]]:
    if not path.exists():
        return [], []
    with path.open(newline="", encoding="utf-8") as f:
        r = csv.DictReader(f)
        return list(r.fieldnames or []), list(r)


def write_table(path: Path, cols: list[str], rows: list[dict]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(path.suffix + ".tmp")
    with tmp.open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=cols, extrasaction="ignore", lineterminator="\n")
        w.writeheader()
        for row in rows:
            w.writerow({c: fmt_cell(row.get(c, "")) for c in cols})
    os.replace(tmp, path)


def fmt_cell(v):
    if isinstance(v, float):
        if math.isnan(v) or math.isinf(v):
            return ""
        return f"{v:.6g}"
    return v


def load_prices(ticker: str, sub: str = "") -> list[tuple[str, float, float]]:
    p = (SECT if sub else CACHE) / f"{ticker}.csv"
    out = []
    if not p.exists():
        return out
    with p.open(newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            try:
                out.append((row["date"], float(row["close"]), float(row.get("volume") or 0)))
            except (KeyError, ValueError):
                continue
    return out


# ------------------------------------------------------------------- yahoo
def http_get(url: str, timeout: float = 20.0) -> bytes:
    req = urllib.request.Request(
        url,
        headers={
            "User-Agent": UA,
            "Accept": "application/json,text/xml,application/xml,*/*",
            "Accept-Language": "en-US,en;q=0.9",
        },
    )
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read()


def load_price_map(path: Path) -> dict[str, tuple[float, float]]:
    """Cached rows as date -> (close, volume); used as a fallback for Yahoo gaps."""
    out: dict[str, tuple[float, float]] = {}
    if not path.exists():
        return out
    with path.open(newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            try:
                out[row["date"]] = (float(row["close"]), float(row.get("volume") or 0))
            except (KeyError, ValueError):
                continue
    return out


def _utc_date(unix_ts: float) -> str:
    return dt.datetime.fromtimestamp(unix_ts, dt.timezone.utc).strftime("%Y-%m-%d")


def clean_chart(ts, closes, adj, vols, meta, old_rows=None, now_ts=None):
    """Turn raw Yahoo daily bars into final daily rows [(date, close, volume)].

    Yahoo gaps seen on 2026-12-22/23:
    - The live bar (current session) has a real close and volume while the
      market is open. It must never count as a daily close. The session end
      comes from meta.currentTradingPeriod.regular.end; a bar for that date is
      dropped until 15 minutes after the session end.
    - After the close Yahoo can leave the latest bar's close/adjclose null for
      a while. Fill it from meta.regularMarketPrice/Volume, but only when
      meta.regularMarketTime is for that same bar date and >= 15 minutes old.
    - Yahoo can leave the PREVIOUS day's bar null even after the next session
      starts (2026-12-22 was null at 19:35 UTC on 2026-12-23). Keep the last
      good cached value for that date instead.
    - No meta fill and no cache fallback is used for a guarded (not final) bar.
    """
    old = old_rows or {}
    now_ts = time.time() if now_ts is None else now_ts
    rt = meta.get("regularMarketTime")
    meta_date = _utc_date(rt) if rt else ""
    meta_price = meta.get("regularMarketPrice")
    meta_vol = meta.get("regularMarketVolume")
    regular = (meta.get("currentTradingPeriod") or {}).get("regular") or {}
    reg_end = regular.get("end")
    guard_date = ""
    if reg_end:
        reg_end = float(reg_end)
        if now_ts < reg_end + 900:
            guard_date = _utc_date(reg_end - 1)
    elif rt:
        if now_ts - rt < 900 and meta_date:
            guard_date = meta_date
    else:
        guard_date = _utc_date(now_ts)  # no meta clock: never trust today's bar
    meta_final = bool(rt and meta_date and meta_price and (now_ts - rt) >= 900)
    rows = []
    for i, t in enumerate(ts):
        d = _utc_date(t)
        if d == guard_date:
            continue
        c = adj[i] if adj and i < len(adj) and adj[i] else (closes[i] if i < len(closes) else None)
        v = vols[i] if i < len(vols) and vols[i] else 0
        if not c or c <= 0:
            if meta_final and d == meta_date:
                c = meta_price
                if not v and meta_vol:
                    v = meta_vol
            elif d in old:
                c, ov = old[d]
                if not v:
                    v = ov
        if not c or c <= 0:
            continue
        if rows and rows[-1][0] == d:
            rows[-1] = (d, float(c), float(v))
        else:
            rows.append((d, float(c), float(v)))
    return rows


def yahoo_chart(ticker: str, p1: int, p2: int, tries: int = 4, old_rows=None):
    """Return (rows[(date, close, volume)], name) or raise."""
    last_err = None
    for attempt in range(tries):
        host = "query1" if attempt % 2 == 0 else "query2"
        url = (
            f"https://{host}.finance.yahoo.com/v8/finance/chart/"
            f"{urllib.parse.quote(ticker)}?period1={p1}&period2={p2}"
            "&interval=1d&events=div%2Csplit&includeAdjustedClose=true"
        )
        try:
            data = json.loads(http_get(url).decode("utf-8", "replace"))
            res = data["chart"]["result"][0]
            ts = res["timestamp"]
            q = res["indicators"]["quote"][0]
            adj = (res["indicators"].get("adjclose") or [{}])[0].get("adjclose") or q.get("close")
            closes = q.get("close") or adj
            vols = q.get("volume") or [0] * len(ts)
            meta = res.get("meta") or {}
            rows = clean_chart(ts, closes, adj, vols, meta, old_rows)
            name = meta.get("longName") or meta.get("shortName") or ""
            if not rows:
                raise ValueError("empty chart")
            return rows, name
        except Exception as e:  # noqa: BLE001
            last_err = e
            time.sleep(1.0 + attempt * 1.5)
    raise RuntimeError(f"yahoo failed for {ticker}: {last_err}")


def save_cache(ticker: str, rows: list[tuple[str, float, float]], name: str, sub: str = "") -> None:
    folder = SECT if sub else CACHE
    tmp = folder / f"{ticker}.csv.tmp"
    with tmp.open("w", encoding="utf-8", newline="") as f:
        f.write("date,close,volume\n")
        for d, c, v in rows:
            f.write(f"{d},{c:.4f},{int(v)}\n")
    os.replace(tmp, folder / f"{ticker}.csv")
    if name:
        (folder / f"{ticker}.name").write_text(name + "\n", encoding="utf-8")


def latest_spy_date() -> str:
    now = int(time.time())
    rows, _ = yahoo_chart("SPY", now - 12 * 86400, now + 86400, tries=3,
                          old_rows=load_price_map(CACHE / "SPY.csv"))
    return rows[-1][0]


def fetch_all(universe: list[str], etfs: list[str]) -> tuple[int, int]:
    now = int(time.time())
    p1 = now - int(3.3 * 365 * 86400)
    p2 = now + 86400
    ok = fail = 0
    # Sector ETFs go to cache/sectors/, stocks and SPY to cache/.
    jobs = [("SPY", "")] + [(t, "sectors") for t in etfs] + [(t, "") for t in universe]
    for i, (t, sub) in enumerate(jobs):
        old_path = (SECT if sub else CACHE) / f"{t}.csv"
        try:
            rows, name = yahoo_chart(t, p1, p2, old_rows=load_price_map(old_path))
            save_cache(t, rows, name, sub)
            ok += 1
        except Exception as e:  # noqa: BLE001
            fail += 1
            log(f"fetch failed {t}: {e}")
        if i % 20 == 0:
            log(f"fetched {i}/{len(jobs)}")
        time.sleep(0.10)
    return ok, fail


# ------------------------------------------------------------------- news
def parse_rss(xml_bytes: bytes, limit: int = 6) -> list[tuple[str, str, str]]:
    out = []
    try:
        root = ET.fromstring(xml_bytes)
    except ET.ParseError:
        return out
    for item in root.iter("item"):
        title = (item.findtext("title") or "").strip()
        link = (item.findtext("link") or "").strip()
        pub = (item.findtext("pubDate") or "").strip()
        if title and link:
            out.append((title, link, pub))
        if len(out) >= limit:
            break
    return out


GENERIC_STORY = re.compile(
    r"(stock price|stocks? forecast|price and data|market cap|quote and history|stock profile|"
    r"historical (stock )?prices|dividend history|company profile|stock overview|"
    r"forecasts? - yahoo|stock price and data|price target)",
    re.I,
)


def fetch_stories(ticker: str) -> list[dict]:
    """Real headlines for a ticker: Google News + Yahoo Finance RSS, generic quote pages dropped."""
    found: list[dict] = []
    sources = [
        (
            "Google News",
            "https://news.google.com/rss/search?q="
            + urllib.parse.quote(f"{ticker} stock")
            + "&hl=en-US&gl=US&ceid=US:en",
            15,
        ),
        (
            "Yahoo Finance",
            "https://feeds.finance.yahoo.com/rss/2.0/headline?s="
            + urllib.parse.quote(ticker)
            + "&region=US&lang=en-US",
            10,
        ),
    ]
    for source, url, limit in sources:
        try:
            for title, link, pub in parse_rss(http_get(url, timeout=15), limit):
                if GENERIC_STORY.search(title):
                    continue
                found.append({"source": source, "title": title, "link": link, "published": pub})
        except Exception as e:  # noqa: BLE001
            log(f"news failed {ticker} {source}: {e}")
        time.sleep(0.15)
    yahoo = [x for x in found if x["source"] == "Yahoo Finance"][:2]
    google = [x for x in found if x["source"] == "Google News"][:4]
    return yahoo + google


# ------------------------------------------------------------------- stats
def mean(xs: list[float]):
    return sum(xs) / len(xs) if xs else None


def auc_score(pairs: list[tuple[float, int]]):
    """Rank-based AUC for (score, binary label). None if one class is empty."""
    pos = sum(1 for _, y in pairs if y == 1)
    neg = len(pairs) - pos
    if pos == 0 or neg == 0:
        return None
    ordered = sorted(pairs, key=lambda t: t[0])
    ranks = {}
    i = 0
    while i < len(ordered):
        j = i
        while j + 1 < len(ordered) and ordered[j + 1][0] == ordered[i][0]:
            j += 1
        avg_rank = (i + j) / 2.0 + 1.0
        for k in range(i, j + 1):
            ranks[k] = avg_rank
        i = j + 1
    rank_sum_pos = sum(ranks[k] for k, (_, y) in enumerate(ordered) if y == 1)
    return (rank_sum_pos - pos * (pos + 1) / 2.0) / (pos * neg)


def band_stats(rows: list[dict], label: str | None = None) -> dict:
    sel = [r for r in rows if label is None or r["label"] == label]
    n = len(sel)
    if n == 0:
        return {"n": 0}
    fwd = [float(r["fwd5_pct"]) for r in sel]
    exc = [float(r["exc5_pct"]) for r in sel]
    return {
        "n": n,
        "win": 100.0 * sum(1 for x in fwd if x > 0) / n,
        "beat": 100.0 * sum(1 for x in exc if x > 0) / n,
        "fwd": mean(fwd),
        "exc": mean(exc),
    }


# ------------------------------------------------------------------- main
def main() -> int:
    os.chdir(STI)
    HERE.mkdir(parents=True, exist_ok=True)
    CACHE.mkdir(parents=True, exist_ok=True)
    SECT.mkdir(parents=True, exist_ok=True)
    TMP.mkdir(parents=True, exist_ok=True)
    state_path = HERE / "state.json"
    state = json.loads(state_path.read_text()) if state_path.exists() else {}
    universe = [t.strip() for t in (HERE / "universe.txt").read_text().split() if t.strip()]
    etfs = [t.strip() for t in (HERE / "sector_etfs.txt").read_text().split() if t.strip()]
    universe = [t for t in universe if t not in HOLDOUT]
    log(f"start; {len(universe)} dev stocks, {len(etfs)} sector ETFs; holdout excluded")

    # 1. Do we have a new market day?
    try:
        latest = latest_spy_date()
    except Exception as e:  # noqa: BLE001
        log(f"cannot reach Yahoo for SPY: {e}")
        return 1
    processed = set(state.get("processed_dates", []))
    if latest in processed and (HERE / "predictions.csv").exists():
        state["last_check_utc"] = now_utc().strftime("%Y-%m-%dT%H:%M:%SZ")
        state["last_check_date"] = latest
        state_path.write_text(json.dumps(state, indent=1))
        log(f"no new market day (latest SPY bar {latest} already processed)")
        return 0

    # 2. Fetch fresh data for the whole dev universe + sectors + SPY.
    log(f"new market day {latest}: fetching Yahoo data")
    ok, fail = fetch_all(universe, etfs)
    log(f"fetch done: {ok} ok, {fail} failed; check cached files that kept older data")

    # 3. Score with the deployed model.
    score_bin = HERE / "score"
    if not score_bin.exists():
        log("live/score binary missing; compile score_main.cpp first")
        return 1
    pred_tmp = TMP / "pred.csv"
    feat_tmp = TMP / "feat.csv"
    import subprocess

    cp = subprocess.run(
        [
            str(score_bin), "--cache", str(CACHE),
            "--sector-map", str(STI / "data" / "sector_map.csv"),
            "--out-pred", str(pred_tmp), "--out-feat", str(feat_tmp),
        ],
        capture_output=True, text=True,
    )
    log("score stderr: " + cp.stderr.strip())
    if cp.returncode != 0:
        log("scorer failed; abort")
        return 1
    new_preds = read_rows(pred_tmp)
    if not new_preds:
        log("scorer produced no rows; abort")
        return 1
    data_date = new_preds[0]["date"]
    if data_date != latest:
        log(f"warning: score date {data_date} != latest SPY date {latest} (stale cache?)")

    # 4. Merge predictions + features for this date (replace-by-date = idempotent).
    cols, old = read_table(HERE / "predictions.csv")
    merged = [r for r in old if r["date"] != data_date] + new_preds
    merged.sort(key=lambda r: (r["date"], r["ticker"]))
    write_table(HERE / "predictions.csv", PRED_COLS, merged)

    fcols, fold = read_table(HERE / "features.csv")
    fnew_cols, fnew = read_table(feat_tmp)
    all_cols = fcols[:] if fcols else fnew_cols[:]
    for c in fnew_cols:
        if c not in all_cols:
            all_cols.append(c)
    if fcols and fcols != all_cols:
        log("warning: feature columns changed; older rows keep blanks for new columns")
    fmerged = [r for r in fold if r["date"] != data_date] + fnew
    fmerged.sort(key=lambda r: (r["date"], r["ticker"]))
    write_table(HERE / "features.csv", all_cols, fmerged)

    # 5. Mature outcomes 5 trading days later.
    outcomes = read_rows(HERE / "outcomes.csv")
    known = {(r["date"], r["ticker"]) for r in outcomes}
    spy_bars = load_prices("SPY")
    spy_by_date = {d: c for d, c, _ in spy_bars}
    price_cache: dict[str, list[tuple[str, float, float]]] = {}
    new_outcomes = 0
    for r in merged:
        key = (r["date"], r["ticker"])
        if key in known:
            continue
        t = r["ticker"]
        if t not in price_cache:
            price_cache[t] = load_prices(t)
        bars = price_cache[t]
        idx = next((i for i, b in enumerate(bars) if b[0] == r["date"]), None)
        if idx is None or idx + HOLD_DAYS >= len(bars):
            continue
        exit_date, exit_close, _ = bars[idx + HOLD_DAYS]
        entry = float(r["close"])
        spy_entry = float(r["spy_close"]) if r.get("spy_close") else None
        spy_exit = spy_by_date.get(exit_date)
        if not entry or not spy_entry or not spy_exit:
            continue
        fwd5 = (exit_close / entry - 1.0) * 100.0
        spy5 = (spy_exit / spy_entry - 1.0) * 100.0
        exc5 = fwd5 - spy5
        outcomes.append({
            "date": r["date"], "ticker": t, "label": r["label"], "p": r["p"],
            "entry_close": r["close"], "exit_date": exit_date, "exit_close": f"{exit_close:.4f}",
            "fwd5_pct": f"{fwd5:.4f}", "spy_fwd5_pct": f"{spy5:.4f}", "exc5_pct": f"{exc5:.4f}",
            "label_up": 1 if fwd5 > 0 else 0, "label_beat": 1 if exc5 > 0 else 0,
        })
        new_outcomes += 1
        known.add(key)
    if new_outcomes:
        outcomes.sort(key=lambda r: (r["date"], r["ticker"]))
        write_table(HERE / "outcomes.csv", OUT_COLS, outcomes)
        feat_by_key = {(r["date"], r["ticker"]): r for r in fmerged}
        matured_feat = []
        for o in outcomes:
            f = feat_by_key.get((o["date"], o["ticker"]))
            if not f:
                continue
            row = dict(f)
            for c in OUT_COLS:
                if c not in ("date", "ticker"):
                    row[c + "_out"] = o[c]
            matured_feat.append(row)
        mcols = ["date", "ticker"] + all_cols[2:] + [c + "_out" for c in OUT_COLS if c not in ("date", "ticker")]
        write_table(HERE / "features_matured.csv", mcols, matured_feat)
        log(f"matured {new_outcomes} new outcomes (total {len(outcomes)})")

    # 6. Paper portfolio: open on alert-level verdicts, close after 5 trading days.
    paper = read_rows(HERE / "paper.csv")
    new_picks: list[dict] = []
    open_tickers = {p["ticker"] for p in paper if p["status"] == "open"}
    existing_ids = {(p["entry_date"], p["ticker"]) for p in paper}
    for r in new_preds:
        if r["label"] not in ("Buy", "Leans up"):
            continue
        if (data_date, r["ticker"]) in existing_ids or r["ticker"] in open_tickers:
            continue
        paper.append({
            "entry_date": data_date, "ticker": r["ticker"], "label": r["label"], "p": r["p"],
            "entry_price": r["close"], "spy_entry": r["spy_close"],
            "last_date": data_date, "last_price": r["close"], "spy_last": r["spy_close"],
            "status": "open", "exit_date": "", "exit_price": "", "spy_exit": "",
            "ret_pct": "", "spy_ret_pct": "", "edge_net_pts": "",
        })
        open_tickers.add(r["ticker"])
        existing_ids.add((data_date, r["ticker"]))
        new_picks.append(paper[-1])
    closed_now = []
    for p in paper:
        if p["status"] != "open":
            continue
        t = p["ticker"]
        if t not in price_cache:
            price_cache[t] = load_prices(t)
        bars = price_cache[t]
        idx = next((i for i, b in enumerate(bars) if b[0] == p["entry_date"]), None)
        if idx is None:
            continue
        if idx + HOLD_DAYS < len(bars):
            exit_date, exit_close, _ = bars[idx + HOLD_DAYS]
            spy_exit = spy_by_date.get(exit_date)
            entry = float(p["entry_price"])
            spy_entry = float(p["spy_entry"])
            if not spy_exit or not entry or not spy_entry:
                continue
            ret = (exit_close / entry - 1.0) * 100.0 - COST_PCT
            spy_ret = (spy_exit / spy_entry - 1.0) * 100.0
            p.update({
                "status": "closed", "exit_date": exit_date, "exit_price": f"{exit_close:.4f}",
                "spy_exit": f"{spy_exit:.4f}", "ret_pct": f"{ret:.4f}",
                "spy_ret_pct": f"{spy_ret:.4f}", "edge_net_pts": f"{ret - spy_ret:.4f}",
                "last_date": exit_date, "last_price": f"{exit_close:.4f}", "spy_last": f"{spy_exit:.4f}",
            })
            closed_now.append(p)
        else:
            last_date, last_close, _ = bars[-1]
            p.update({
                "last_date": last_date, "last_price": f"{last_close:.4f}",
                "spy_last": f"{spy_by_date.get(last_date, p.get('spy_last', '')):.4f}"
                if isinstance(spy_by_date.get(last_date), float) else p.get("spy_last", ""),
            })
    if paper:
        paper.sort(key=lambda p: (p["entry_date"], p["ticker"]))
        write_table(HERE / "paper.csv", PAPER_COLS, paper)

    # 7. Stories for new paper picks.
    stories = read_rows(HERE / "stories.csv")
    known_story = {(s["date"], s["ticker"], s["title"]) for s in stories}
    ticker_names = {}
    for t in universe + etfs:
        nf = CACHE / f"{t}.name"
        if nf.exists():
            ticker_names[t] = nf.read_text().strip()
    new_story_count = 0
    have_stories = {(s["date"], s["ticker"]) for s in stories}
    story_targets = [p for p in paper if (p["entry_date"], p["ticker"]) not in have_stories]
    for p in story_targets:
        items = fetch_stories(p["ticker"])
        taken = 0
        for it in items:
            key = (p["entry_date"], p["ticker"], it["title"])
            if key in known_story:
                continue
            stories.append({
                "date": p["entry_date"], "ticker": p["ticker"], "source": it["source"],
                "title": it["title"], "link": it["link"], "published": it["published"],
            })
            known_story.add(key)
            new_story_count += 1
            taken += 1
            if taken >= 6:
                break
    if new_story_count:
        stories.sort(key=lambda s: (s["date"], s["ticker"], s["source"]))
        write_table(HERE / "stories.csv", STORY_COLS, stories)

    # 8. Report + journal + state.
    processed.add(data_date)
    state.update({
        "last_run_utc": now_utc().strftime("%Y-%m-%dT%H:%M:%SZ"),
        "last_data_date": data_date,
        "processed_dates": sorted(processed),
        "universe": len(universe),
        "prediction_rows": len(merged),
        "matured_rows": len(outcomes),
        "paper_positions": len(paper),
        "paper_closed": sum(1 for p in paper if p["status"] == "closed"),
    })
    state_path.write_text(json.dumps(state, indent=1))
    write_report(state, merged, new_preds, outcomes, paper, stories, universe, ticker_names, fonly=None)
    append_journal(data_date, new_preds, outcomes, new_picks, closed_now, stories, ticker_names, state)
    log(
        f"done {data_date}: {len(new_preds)} scored, Buy={sum(1 for r in new_preds if r['label']=='Buy')}, "
        f"LeansUp={sum(1 for r in new_preds if r['label']=='Leans up')}, new paper={len(new_picks)}, "
        f"closed={len(closed_now)}, matured={len(outcomes)}, stories+={new_story_count}"
    )
    return 0


def pct(x):
    return "n/a" if x is None else f"{x:.2f}%"


def write_report(state, merged, todays, outcomes, paper, stories, universe, names, fonly=None):
    L = []
    A = L.append
    A("# StockLens live paper report")
    A("")
    A(f"Last update: {state['last_run_utc']}  ")
    A(f"Latest market data: {state['last_data_date']} close  ")
    A(f"Universe: {len(universe)} development stocks + SPY + 11 SPDR sector ETFs "
      f"(12 holdout stocks excluded: {', '.join(sorted(HOLDOUT))})")
    A("")
    A("The scores come from the deployed 9-term model compiled from `native/analysis.cpp` "
      "(the same code the Windows app uses). This file is a paper record, not financial advice.")
    A("")
    A("## Today's predictions")
    A("")
    A(f"- Scored: {len(todays)} stocks on {todays[0]['date']}")
    nbuy = sum(1 for r in todays if r["label"] == "Buy")
    nup = sum(1 for r in todays if r["label"] == "Leans up")
    A(f"- Verdicts: Buy {nbuy}, Leans up {nup}, No clear edge {len(todays) - nbuy - nup}")
    A("")
    A("| Ticker | Company | p | Verdict | Close |")
    A("|---|---|---:|---|---:|")
    top = sorted(todays, key=lambda r: -float(r["p"]))[:12]
    for r in top:
        A(f"| {r['ticker']} | {names.get(r['ticker'], '')} | {float(r['p']):.4f} | {r['label']} | {float(r['close']):.2f} |")
    A("")
    A("## Live evaluation (matured 5-day outcomes)")
    A("")
    if not outcomes:
        A("No outcomes have matured yet. A prediction matures 5 trading days after its date.")
    else:
        all_s = band_stats(outcomes)
        buy_s = band_stats(outcomes, "Buy")
        up_s = band_stats(outcomes, "Leans up")
        pairs = [(float(o["p"]), int(o["label_beat"])) for o in outcomes]
        auc = auc_score(pairs)
        A(f"Matured rows: **{len(outcomes)}** (dates {outcomes[0]['date']} to {outcomes[-1]['date']}). "
          f"Target: stock beats SPY over the next 5 trading days (before costs).")
        A("")
        A("| Band | n | Up 5d | Beat SPY | Avg 5d return | Avg excess vs SPY |")
        A("|---|---:|---:|---:|---:|---:|")
        for name, s in [("All scored", all_s), ("Leans up", up_s), ("Buy", buy_s)]:
            if s["n"] == 0:
                A(f"| {name} | 0 | - | - | - | - |")
            else:
                A(f"| {name} | {s['n']} | {s['win']:.1f}% | {s['beat']:.1f}% | {pct(s['fwd'])} | {pct(s['exc'])} |")
        A("")
        A(f"Rank AUC of p vs beat-SPY: {('%.3f' % auc) if auc is not None else 'n/a (one class only)'}")
        A("")
        A(f"Rows needed before live rows can join training: {len(outcomes)} / {MIN_LIVE_FOR_TRAINING}. "
          "Live rows overlap in time, so treat this as monitoring, not proof.")
    A("")
    A("## Paper portfolio ($1,000 notional per pick, 0.10% round-trip cost)")
    A("")
    closed = [p for p in paper if p["status"] == "closed"]
    opens = [p for p in paper if p["status"] == "open"]
    if not paper:
        A("No alert-level verdicts yet; the portfolio is empty.")
    else:
        if closed:
            rets = [float(p["ret_pct"]) for p in closed]
            spy = [float(p["spy_ret_pct"]) for p in closed]
            edges = [float(p["edge_net_pts"]) for p in closed]
            A(f"Closed: {len(closed)} | win rate {100.0*sum(1 for x in rets if x>0)/len(rets):.1f}% | "
              f"avg net return {pct(mean(rets))} | avg SPY {pct(mean(spy))} | avg edge {pct(mean(edges))} | "
              f"beat SPY {sum(1 for x in edges if x>0)}/{len(edges)}")
        else:
            A("Closed: 0")
        A(f"Open: {len(opens)}")
        A("")
        A("| Entry | Ticker | Verdict | p | Entry | Last | Status | Net return | SPY return | Edge |")
        A("|---|---|---|---:|---:|---:|---|---:|---:|---:|")
        for p in sorted(paper, key=lambda p: (p["status"] != "open", p["entry_date"], p["ticker"])):
            if p["status"] == "closed":
                A(f"| {p['entry_date']} | {p['ticker']} | {p['label']} | {float(p['p']):.3f} | {float(p['entry_price']):.2f} | "
                  f"{float(p['exit_price']):.2f} | closed {p['exit_date']} | {float(p['ret_pct']):+.2f}% | "
                  f"{float(p['spy_ret_pct']):+.2f}% | {float(p['edge_net_pts']):+.2f} |")
            else:
                A(f"| {p['entry_date']} | {p['ticker']} | {p['label']} | {float(p['p']):.3f} | {float(p['entry_price']):.2f} | "
                  f"{float(p['last_price']):.2f} | open | | | |")
        A("")
        A("Entry rule: open on Buy or Leans up, one position per ticker at a time, exit at the close "
          "5 trading days later. Net return subtracts 0.10% for costs.")
    A("")
    A("## Latest stories behind paper picks")
    A("")
    if not stories:
        A("No paper picks yet, so no stories captured.")
    else:
        recent = sorted(stories, key=lambda s: (s["date"], s["ticker"]))[-15:]
        for s in recent:
            A(f"- {s['date']} **{s['ticker']}** ({s['source']}): {s['title']} — {s['link']}")
    A("")
    A("## Files")
    A("")
    A("- `predictions.csv`: every daily prediction (date, ticker, p, label, close, spy_close)")
    A("- `features.csv`: every daily feature vector (same features as the trainer)")
    A("- `outcomes.csv`: matured 5-day outcomes")
    A("- `features_matured.csv`: features + targets, ready for future training")
    A("- `paper.csv`: paper portfolio; `stories.csv`: headlines captured at entry")
    A("- `JOURNAL.md`: dated log; `state.json`: counters; `cache/`: last Yahoo data")
    A("")
    A("Run manually: `python3 live/run_daily.py` (safe to re-run; it skips an already processed day).")
    A("")
    (HERE / "REPORT.md").write_text("\n".join(L) + "\n", encoding="utf-8")


def append_journal(data_date, todays, outcomes, new_picks, closed_now, stories, names, state):
    path = HERE / "JOURNAL.md"
    if not path.exists():
        path.write_text(
            "# StockLens live journal\n\nEach entry is written when a new US market day is scored. "
            "Scores use the deployed model; this is a paper record, not financial advice.\n\n",
            encoding="utf-8",
        )
    text = path.read_text(encoding="utf-8")
    if f"## {data_date}" in text:
        return
    L = [f"## {data_date}", ""]
    L.append(f"- Written: {state['last_run_utc']} | scored {len(todays)} stocks | "
             f"Buy {sum(1 for r in todays if r['label']=='Buy')} | "
             f"Leans up {sum(1 for r in todays if r['label']=='Leans up')}")
    top = sorted(todays, key=lambda r: -float(r["p"]))[:6]
    L.append("- Top scores: " + ", ".join(
        f"{r['ticker']} {float(r['p']):.3f} ({r['label']}, {float(r['close']):.2f})" for r in top))
    if new_picks:
        story_by_t = {}
        for s in stories:
            if s["date"] == data_date and s["ticker"] not in story_by_t:
                story_by_t[s["ticker"]] = s["title"]
        L.append("- New paper picks:")
        for p in new_picks:
            story = story_by_t.get(p["ticker"], "no headline captured")
            L.append(f"  - {p['ticker']} {p['label']} p={float(p['p']):.3f} at {float(p['entry_price']):.2f} "
                     f"({names.get(p['ticker'], '')}); story: {story}")
    else:
        L.append("- New paper picks: none")
    if closed_now:
        L.append("- Closed paper positions:")
        for p in closed_now:
            L.append(f"  - {p['ticker']} {float(p['ret_pct']):+.2f}% net vs SPY {float(p['spy_ret_pct']):+.2f}% "
                     f"(edge {float(p['edge_net_pts']):+.2f} pts)")
    if outcomes:
        s = band_stats(outcomes)
        L.append(f"- Matured live rows: {len(outcomes)} | all scored: up {s['win']:.1f}%, beat SPY {s['beat']:.1f}%, "
                 f"avg excess {pct(s['exc'])}")
    L.append("")
    with path.open("a", encoding="utf-8") as f:
        f.write("\n".join(L) + "\n")


if __name__ == "__main__":
    sys.exit(main())
