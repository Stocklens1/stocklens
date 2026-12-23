#!/usr/bin/env python3
"""Independent check of one live-tracker day.

  python3 verify_day.py guard <date>   date must NOT be scored yet (intraday guard held)
  python3 verify_day.py final <date>   date scored once from the final close; SPY close matches Yahoo

Exit code 0 = all checks passed, 1 = at least one failed.
Standalone (no import of run_daily.py). Read-only: only reads live files and Yahoo.
"""
from __future__ import annotations

import csv
import datetime as dt
import json
import sys
import time
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
UA = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"
NFEAT = 55


def read_rows(name: str) -> list[dict]:
    p = HERE / name
    if not p.exists():
        return []
    with p.open(newline="", encoding="utf-8") as f:
        return list(csv.DictReader(f))


def state() -> dict:
    return json.loads((HERE / "state.json").read_text(encoding="utf-8"))


def yahoo_spy_bar(date: str) -> tuple[float | None, str]:
    """Final SPY close for `date` from Yahoo's daily chart (bar close, else meta close)."""
    now = int(time.time())
    last = "no reply"
    for host in ("query1", "query2"):
        url = (
            f"https://{host}.finance.yahoo.com/v8/finance/chart/SPY"
            f"?period1={now - 8 * 86400}&period2={now + 86400}&interval=1d&includeAdjustedClose=true"
        )
        try:
            req = urllib.request.Request(url, headers={"User-Agent": UA})
            with urllib.request.urlopen(req, timeout=20) as r:
                data = json.loads(r.read().decode("utf-8", "replace"))
            res = data["chart"]["result"][0]
            meta = res.get("meta") or {}
            ts = res.get("timestamp") or []
            q = res["indicators"]["quote"][0]
            closes = q.get("close") or []
            adj = (res["indicators"].get("adjclose") or [{}])[0].get("adjclose") or closes
            for i, t in enumerate(ts):
                d = dt.datetime.fromtimestamp(t, dt.timezone.utc).strftime("%Y-%m-%d")
                if d == date:
                    c = adj[i] if adj and i < len(adj) and adj[i] else (closes[i] if i < len(closes) else None)
                    if c:
                        return float(c), f"bar close ({host})"
            rt = meta.get("regularMarketTime")
            mp = meta.get("regularMarketPrice")
            if rt and mp:
                rd = dt.datetime.fromtimestamp(rt, dt.timezone.utc).strftime("%Y-%m-%d")
                if rd == date:
                    return float(mp), f"meta regularMarketPrice ({host}, regularMarketTime {rd})"
            last = f"no {date} bar or meta close yet ({host})"
        except Exception as e:  # noqa: BLE001
            last = f"{host}: {e}"
        time.sleep(1.5)
    return None, last


def guard(date: str) -> int:
    ok = True
    st = state()
    ldd = st.get("last_data_date", "")
    rows = [r for r in read_rows("predictions.csv") if r["date"] == date]
    feats = [r for r in read_rows("features.csv") if r["date"] == date]
    checks = [
        (ldd != date and ldd < date, f"state last_data_date={ldd} (must be before {date})"),
        (len(rows) == 0, f"predictions for {date}: {len(rows)} (must be 0 while market open / just closed)"),
        (len(feats) == 0, f"features for {date}: {len(feats)} (must be 0)"),
    ]
    for good, msg in checks:
        print(("PASS " if good else "FAIL ") + msg)
        ok = ok and good
    return 0 if ok else 1


def final(date: str) -> int:
    ok = True
    st = state()
    ldd = st.get("last_data_date", "")
    preds_all = read_rows("predictions.csv")
    rows = [r for r in preds_all if r["date"] == date]
    feats = [r for r in read_rows("features.csv") if r["date"] == date]
    dates = sorted({r["date"] for r in preds_all})
    per_day = {d: sum(1 for r in preds_all if r["date"] == d) for d in dates}
    bad_days = {d: n for d, n in per_day.items() if n != 147}
    tickers = {r["ticker"] for r in rows}
    buys = sum(1 for r in rows if r["label"].strip().lower() == "buy")
    leans = sum(1 for r in rows if "leans" in r["label"].strip().lower())
    spy_cache = read_rows("cache/SPY.csv")
    last_spy = spy_cache[-1] if spy_cache else {}
    yclose, yhow = yahoo_spy_bar(date)
    close_cache = float(last_spy.get("close") or "nan") if last_spy else float("nan")
    diff = abs(close_cache - yclose) if yclose else float("nan")
    feat_cols = (len(feats[0]) - 2) if feats else 0

    checks = [
        (ldd == date, f"state last_data_date={ldd} (want {date})"),
        (dates and dates[-1] == date, f"latest predictions date={dates[-1] if dates else 'none'}"),
        (not bad_days, f"rows per day all 147 (bad: {bad_days or 'none'})"),
        (len(rows) == 147 and len(tickers) == 147, f"predictions for {date}: {len(rows)} rows, {len(tickers)} unique tickers"),
        (len(feats) == 147, f"features for {date}: {len(feats)} rows"),
        (feat_cols == NFEAT, f"feature columns: {feat_cols} (want {NFEAT})"),
        (last_spy.get("date") == date and close_cache > 0, f"cache SPY last bar {last_spy.get('date')} close {close_cache:.2f}"),
        (yclose is not None and diff <= 0.02, f"Yahoo SPY {date} close {yclose} vs cache {close_cache:.4f} diff {diff:.4f} [{yhow}]"),
        (isinstance(st.get("prediction_rows"), int) and st["prediction_rows"] == len(preds_all),
         f"state prediction_rows={st.get('prediction_rows')} vs csv rows {len(preds_all)}"),
    ]
    for good, msg in checks:
        print(("PASS " if good else "FAIL ") + msg)
        ok = ok and good
    print(f"SUMMARY {date}: rows={len(rows)} Buy={buys} LeansUp={leans} spy_close={close_cache:.4f} yahoo={yclose} paper_open={st.get('paper_positions')} matured={st.get('matured_rows')}")
    return 0 if ok else 1


if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[1] not in ("guard", "final"):
        print(__doc__)
        sys.exit(2)
    mode, d = sys.argv[1], sys.argv[2]
    dt.date.fromisoformat(d)
    print(f"check {mode} {d} at {dt.datetime.now(dt.timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ')}")
    sys.exit(guard(d) if mode == "guard" else final(d))
