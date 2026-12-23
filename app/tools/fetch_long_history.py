#!/usr/bin/env python3
"""Download long daily history for StockLens training data (dev tool).

Fetches adjusted close and volume from the Yahoo Finance chart API for every
stock in data/prices, the new holdout stocks and the 11 SPDR sector ETFs, and
writes data/prices/TICKER.csv, data/sectors/TICKER.csv, .name files and
data/sector_map.csv. Raw JSON responses are cached under /tmp only.

Usage:
    python3 tools/fetch_long_history.py [--check] [--symbols A,B] [--no-cache]
"""
from __future__ import annotations

import datetime as dt
import html.parser
import json
import os
import pathlib
import sys
import time
import urllib.error
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent
CACHE = pathlib.Path("/tmp/sl_yahoo_cache")
UA = ("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
      "(KHTML, like Gecko) Chrome/131.0 Safari/537.36")
PERIOD1 = 946684800    # 2000-01-01
PERIOD2 = 1800000000   # 2027-01-15
NEW_HOLDOUT = ["AON", "ADSK", "CHTR", "CMG", "DXCM", "FAST", "IDXX", "TTWO",
               "VRSK", "WDAY", "ON", "KEYS"]
SECTORS = ["XLK", "XLF", "XLV", "XLY", "XLP", "XLE", "XLI", "XLB", "XLU",
           "XLRE", "XLC"]
GICS_TO_ETF = {
    "Information Technology": "XLK",
    "Financials": "XLF",
    "Health Care": "XLV",
    "Consumer Discretionary": "XLY",
    "Consumer Staples": "XLP",
    "Energy": "XLE",
    "Industrials": "XLI",
    "Materials": "XLB",
    "Utilities": "XLU",
    "Real Estate": "XLRE",
    "Communication Services": "XLC",
}


def fetch_raw(ticker: str, use_cache: bool = True) -> dict:
    CACHE.mkdir(parents=True, exist_ok=True)
    cpath = CACHE / (ticker.replace("/", "_") + ".json")
    if use_cache and cpath.exists() and cpath.stat().st_size > 5000:
        try:
            return json.loads(cpath.read_text())
        except Exception:
            pass
    last_err = None
    for host in ("query1", "query2"):
        url = (f"https://{host}.finance.yahoo.com/v8/finance/chart/{ticker}"
               f"?period1={PERIOD1}&period2={PERIOD2}&interval=1d&events=div%2Csplit")
        for attempt in range(4):
            try:
                req = urllib.request.Request(url, headers={"User-Agent": UA, "Accept": "*/*"})
                with urllib.request.urlopen(req, timeout=25) as resp:
                    data = json.loads(resp.read().decode("utf-8", "replace"))
                res = data.get("chart", {}).get("result")
                if not res:
                    raise RuntimeError(data.get("chart", {}).get("error") or "empty result")
                cpath.write_text(json.dumps(data))
                return data
            except urllib.error.HTTPError as e:
                last_err = f"HTTP {e.code}"
                if e.code == 429:
                    time.sleep(2.0 + attempt * 2.0)
                else:
                    time.sleep(0.8 + attempt)
            except Exception as e:  # noqa: BLE001
                last_err = str(e)
                time.sleep(0.8 + attempt)
    raise RuntimeError(f"{ticker}: fetch failed ({last_err})")


def parse_raw(data: dict):
    r = data["chart"]["result"][0]
    meta = r.get("meta", {})
    name = meta.get("longName") or meta.get("shortName") or ""
    ts = r.get("timestamp") or []
    q = (r.get("indicators", {}).get("quote") or [{}])[0]
    closes = q.get("close") or []
    vols = q.get("volume") or []
    adj_series = (r.get("indicators", {}).get("adjclose") or [{}])[0]
    adj = adj_series.get("adjclose") or []
    rows = []
    for i, t in enumerate(ts):
        c = adj[i] if i < len(adj) and adj[i] is not None else (closes[i] if i < len(closes) else None)
        if c is None or c <= 0:
            continue
        v = vols[i] if i < len(vols) and vols[i] is not None else 0
        d = dt.datetime.fromtimestamp(t, tz=dt.timezone.utc).date().isoformat()
        rows.append((d, float(c), int(round(v))))
    rows.sort()
    return rows, name.strip()


def read_csv_rows(path: pathlib.Path):
    out = []
    if not path.exists():
        return out
    with path.open() as f:
        next(f, None)
        for line in f:
            p = line.strip().split(",")
            if len(p) >= 2:
                out.append((p[0], float(p[1]), float(p[2]) if len(p) > 2 and p[2] else 0.0))
    return out


def check_overlap(tickers):
    ok = True
    for t in tickers:
        rows, _ = parse_raw(fetch_raw(t))
        new = {d: (c, v) for d, c, v in rows}
        old = read_csv_rows(ROOT / "data" / "prices" / f"{t}.csv")
        diffs = 0
        for d, c, v in old:
            if d not in new:
                diffs += 1
                if diffs <= 3:
                    print(f"  {t} missing old date {d}")
                continue
            nc, nv = new[d]
            if abs(nc - c) > 0.006 or abs(nv - v) > 1:
                diffs += 1
                if diffs <= 3:
                    print(f"  {t} {d}: old {c} / {v} vs new {nc:.4f} / {nv}")
        print(f"{t}: old {len(old)} rows, new {len(rows)} rows "
              f"({rows[0][0]}..{rows[-1][0]}), overlaps with diffs={diffs}")
        ok = ok and diffs == 0
    return ok


def write_symbol(ticker: str, directory: pathlib.Path, rows, name: str):
    directory.mkdir(parents=True, exist_ok=True)
    lines = ["date,close,volume"]
    for d, c, v in rows:
        lines.append(f"{d},{c:.4f},{v}")
    (directory / f"{ticker}.csv").write_text("\n".join(lines) + "\n")
    if name:
        (directory / f"{ticker}.name").write_text(name + "\n")


class ConstituentsParser(html.parser.HTMLParser):
    def __init__(self):
        super().__init__()
        self.in_table = False
        self.depth = 0
        self.in_row = False
        self.in_cell = False
        self.rows = []
        self.cur_row = []
        self.buf = []

    def handle_starttag(self, tag, attrs):
        d = dict(attrs)
        if tag == "table":
            if d.get("id") == "constituents" and not self.in_table:
                self.in_table = True
                self.depth = 1
            elif self.in_table:
                self.depth += 1
        elif self.in_table and tag == "tr":
            self.in_row = True
            self.cur_row = []
        elif self.in_row and tag in ("td", "th"):
            self.in_cell = True
            self.buf = []

    def handle_endtag(self, tag):
        if self.in_table and tag == "table":
            self.depth -= 1
            if self.depth == 0:
                self.in_table = False
        elif self.in_table and tag in ("td", "th") and self.in_cell:
            self.cur_row.append("".join(self.buf).strip())
            self.in_cell = False
        elif self.in_table and tag == "tr" and self.in_row:
            if self.cur_row:
                self.rows.append(self.cur_row)
            self.in_row = False

    def handle_data(self, data):
        if self.in_cell:
            self.buf.append(data)


def wiki_sector_map():
    cached = CACHE / "wiki_sp500.html"
    CACHE.mkdir(parents=True, exist_ok=True)
    html_text = ""
    if cached.exists() and cached.stat().st_size > 50000:
        html_text = cached.read_text(errors="ignore")
    else:
        try:
            req = urllib.request.Request(
                "https://en.wikipedia.org/wiki/List_of_S%26P_500_companies",
                headers={"User-Agent": UA})
            with urllib.request.urlopen(req, timeout=25) as resp:
                html_text = resp.read().decode("utf-8", "ignore")
            cached.write_text(html_text)
        except Exception as e:  # noqa: BLE001
            print("wiki fetch failed:", e)
    p = ConstituentsParser()
    p.feed(html_text)
    out = {}
    for row in p.rows:
        if len(row) >= 3 and row[0] and row[2] in GICS_TO_ETF:
            sym = row[0].strip().upper().replace(".", "-")
            out[sym] = GICS_TO_ETF[row[2]]
    return out


# Manual fallback sectors for tickers not in the current S&P 500 table.
MANUAL_SECTOR = {
    "PLTR": "XLK",      # Information Technology
    "UBER": "XLI",      # Industrials
    "CEG": "XLU",       # Utilities
    "GE": "XLI",        # Industrials
    "DOW": "XLB",       # Materials
    "OXY": "XLE",       # Energy
    "KMI": "XLE",       # Energy
    "WMB": "XLE",       # Energy
    "OKE": "XLE",       # Energy
    "MPC": "XLE",       # Energy
    "PSX": "XLE",       # Energy
    "HAL": "XLE",       # Energy
    "EOG": "XLE",       # Energy
    "SLB": "XLE",       # Energy
    "COP": "XLE",       # Energy
    "CVX": "XLE",       # Energy
    "XOM": "XLE",       # Energy
    "T": "XLC",         # Communication Services
    "VZ": "XLC",        # Communication Services
    "TMUS": "XLC",      # Communication Services
    "CMCSA": "XLC",     # Communication Services
    "GOOGL": "XLC",     # Communication Services
    "META": "XLC",      # Communication Services
    "NFLX": "XLC",      # Communication Services
    "DIS": "XLC",       # Communication Services
    "CHTR": "XLC",      # Communication Services
    "TTWO": "XLC",      # Communication Services
    "AON": "XLF",       # Financials
    "GS": "XLF",        # Financials
    "MS": "XLF",        # Financials
    "SCHW": "XLF",      # Financials
    "ICE": "XLF",       # Financials
    "CME": "XLF",       # Financials
}


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    use_cache = "--no-cache" not in argv
    if "--check" in argv:
        ok = check_overlap(["AAPL", "SPY"])
        print("overlap ok" if ok else "OVERLAP DIFFERS")
        return 0 if ok else 1
    if "--symbols" in argv:
        tickers = argv[argv.index("--symbols") + 1].split(",")
        for t in tickers:
            rows, name = parse_raw(fetch_raw(t, use_cache))
            write_symbol(t, ROOT / "data" / "prices", rows, name)
            print(f"{t}: {len(rows)} rows {rows[0][0]}..{rows[-1][0]} {name}")
        return 0
    if "--map" in argv:
        build_map()
        return 0
    # Full data refresh.
    existing = sorted(p.stem for p in (ROOT / "data" / "prices").glob("*.csv"))
    existing = [t for t in existing if t != "SPY"]
    stocks = sorted(set(existing) | set(NEW_HOLDOUT))
    check_overlap(["AAPL", "SPY"])
    failures = []
    for i, t in enumerate(stocks + ["SPY"]):
        try:
            rows, name = parse_raw(fetch_raw(t, use_cache))
            if len(rows) < 1000:
                raise RuntimeError(f"only {len(rows)} rows")
            write_symbol(t, ROOT / "data" / "prices", rows, name)
            if i % 10 == 0:
                print(f"[{i + 1}/{len(stocks) + 1}] {t}: {len(rows)} rows "
                      f"{rows[0][0]}..{rows[-1][0]}", flush=True)
        except Exception as e:  # noqa: BLE001
            failures.append(f"{t}: {e}")
            print("FAILED", t, e, flush=True)
        time.sleep(0.35)
    for t in SECTORS:
        try:
            rows, name = parse_raw(fetch_raw(t, use_cache))
            write_symbol(t, ROOT / "data" / "sectors", rows, name)
            print(f"sector {t}: {len(rows)} rows {rows[0][0]}..{rows[-1][0]}", flush=True)
        except Exception as e:  # noqa: BLE001
            failures.append(f"{t}: {e}")
            print("FAILED sector", t, e, flush=True)
        time.sleep(0.35)
    build_map()
    print("failures:", failures if failures else "none")
    return 0 if not failures else 1


def build_map():
    wiki = wiki_sector_map()
    existing = sorted(p.stem for p in (ROOT / "data" / "prices").glob("*.csv"))
    existing = [t for t in existing if t != "SPY"]
    stocks = sorted(set(existing) | set(NEW_HOLDOUT))
    rows = []
    manual = []
    missing = []
    for t in stocks:
        etf = wiki.get(t)
        if not etf:
            etf = MANUAL_SECTOR.get(t)
            if etf:
                manual.append(t)
        if not etf:
            missing.append(t)
            etf = "SPY"  # placeholder; reported below
        rows.append((t, etf))
    out = "ticker,sector_etf\n" + "\n".join(f"{t},{e}" for t, e in rows) + "\n"
    (ROOT / "data" / "sector_map.csv").write_text(out)
    print(f"sector map: {len(rows)} stocks, wiki={len(wiki)} matches, "
          f"manual={len(manual)} {manual}, missing={missing}")


if __name__ == "__main__":
    raise SystemExit(main())
