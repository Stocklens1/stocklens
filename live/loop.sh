#!/bin/bash
# StockLens background supervisor (Linux side; not part of the Windows app).
#  1. Keeps the marathon2 training search alive until marathon2/DONE.txt exists.
#  2. Rebuilds live/score when native/analysis.cpp or core.h changes.
#  3. Runs run_daily.py every 15 minutes; it exits fast unless a new market day
#     (new SPY daily bar) exists.
#  4. Writes a heartbeat line so progress is visible after a break.
# Start:  (setsid nohup bash live/loop.sh > live/supervisor.out 2>&1 < /dev/null &)
cd "$(dirname "$0")/.." || exit 1
LIVE=live
HEART=$LIVE/heartbeat.log
STARTED=$(date -u +"%Y-%m-%dT%H:%M:%SZ")
echo "[$STARTED] supervisor start pid $$" >> "$LIVE/supervisor.log"
while true; do
  ts=$(date -u +"%Y-%m-%dT%H:%M:%SZ")
  train="done"
  if [ ! -f marathon2/DONE.txt ]; then
    if ps -C sl_train -o pid= >/dev/null 2>&1; then
      train="running"
    else
      echo "[$ts] sl_train not running; restarting marathon2" >> "$LIVE/supervisor.log"
      setsid nohup ./sl_train --train-loop --hours 12 --out marathon2 --dir data >> marathon2/stdout.log 2>&1 < /dev/null &
      sleep 3
      train="restarted"
    fi
  fi
  if [ ! -x "$LIVE/score" ] || [ native/analysis.cpp -nt "$LIVE/score" ] || [ native/core.h -nt "$LIVE/score" ]; then
    echo "[$ts] rebuilding live/score" >> "$LIVE/supervisor.log"
    g++ -std=c++17 -O2 -I native "$LIVE/score_main.cpp" -o "$LIVE/score" >> "$LIVE/supervisor.log" 2>&1
  fi
  python3 "$LIVE/run_daily.py" >> "$LIVE/run.log" 2>&1
  status=$(python3 -c "import json;s=json.load(open('$LIVE/state.json'));print('date='+str(s.get('last_data_date','?')),'rows='+str(s.get('prediction_rows',0)),'paper='+str(s.get('paper_positions',0)),'matured='+str(s.get('matured_rows',0)))" 2>/dev/null || echo "no-state")
  echo "$ts train=$train live: $status" >> "$HEART"
  if [ "$(wc -l < "$HEART" 2>/dev/null || echo 0)" -gt 2000 ]; then
    tail -n 1500 "$HEART" > "$HEART.tmp" && mv "$HEART.tmp" "$HEART"
  fi
  sleep 900
done
