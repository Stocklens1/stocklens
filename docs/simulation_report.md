=== Dataset ===
stocks: 58, SPY bars: 2512
  AAPL   bars=2512  2016-12-22..2026-12-21  tone_days=336
  ABBV   bars=2512  2016-12-22..2026-12-21  tone_days=0
  ADBE   bars=2512  2016-12-22..2026-12-21  tone_days=0
  AMAT   bars=2512  2016-12-22..2026-12-21  tone_days=0
  AMD    bars=2512  2016-12-22..2026-12-21  tone_days=0
  AMZN   bars=2512  2016-12-22..2026-12-21  tone_days=0
  AVGO   bars=2512  2016-12-22..2026-12-21  tone_days=0
  BA     bars=2512  2016-12-22..2026-12-21  tone_days=0
  BAC    bars=2512  2016-12-22..2026-12-21  tone_days=0
  BKNG   bars=2512  2016-12-22..2026-12-21  tone_days=0
  CAT    bars=2512  2016-12-22..2026-12-21  tone_days=0
  COST   bars=2512  2016-12-22..2026-12-21  tone_days=0
  CRM    bars=2512  2016-12-22..2026-12-21  tone_days=0
  CSCO   bars=2512  2016-12-22..2026-12-21  tone_days=0
  CVX    bars=2512  2016-12-22..2026-12-21  tone_days=0
  DIS    bars=2512  2016-12-22..2026-12-21  tone_days=0
  GE     bars=2512  2016-12-22..2026-12-21  tone_days=0
  GOOGL  bars=2512  2016-12-22..2026-12-21  tone_days=0
  GS     bars=2512  2016-12-22..2026-12-21  tone_days=0
  HD     bars=2512  2016-12-22..2026-12-21  tone_days=0
  IBM    bars=2512  2016-12-22..2026-12-21  tone_days=0
  INTC   bars=2512  2016-12-22..2026-12-21  tone_days=0
  INTU   bars=2512  2016-12-22..2026-12-21  tone_days=0
  JNJ    bars=2512  2016-12-22..2026-12-21  tone_days=0
  JPM    bars=2512  2016-12-22..2026-12-21  tone_days=0
  KO     bars=2512  2016-12-22..2026-12-21  tone_days=0
  LLY    bars=2512  2016-12-22..2026-12-21  tone_days=0
  LOW    bars=2512  2016-12-22..2026-12-21  tone_days=0
  LRCX   bars=2512  2016-12-22..2026-12-21  tone_days=0
  MA     bars=2512  2016-12-22..2026-12-21  tone_days=0
  MCD    bars=2512  2016-12-22..2026-12-21  tone_days=0
  META   bars=2512  2016-12-22..2026-12-21  tone_days=0
  MRK    bars=2512  2016-12-22..2026-12-21  tone_days=0
  MS     bars=2512  2016-12-22..2026-12-21  tone_days=0
  MSFT   bars=2512  2016-12-22..2026-12-21  tone_days=336
  NFLX   bars=2512  2016-12-22..2026-12-21  tone_days=0
  NKE    bars=2512  2016-12-22..2026-12-21  tone_days=0
  NOW    bars=2512  2016-12-22..2026-12-21  tone_days=0
  NVDA   bars=2512  2016-12-22..2026-12-21  tone_days=336
  ORCL   bars=2512  2016-12-22..2026-12-21  tone_days=0
  PANW   bars=2512  2016-12-22..2026-12-21  tone_days=0
  PEP    bars=2512  2016-12-22..2026-12-21  tone_days=0
  PFE    bars=2512  2016-12-22..2026-12-21  tone_days=0
  PLTR   bars=1564  2020-09-30..2026-12-21  tone_days=0
  PM     bars=2512  2016-12-22..2026-12-21  tone_days=0
  QCOM   bars=2512  2016-12-22..2026-12-21  tone_days=0
  SBUX   bars=2512  2016-12-22..2026-12-21  tone_days=0
  T      bars=2512  2016-12-22..2026-12-21  tone_days=0
  TGT    bars=2512  2016-12-22..2026-12-21  tone_days=0
  TSLA   bars=2512  2016-12-22..2026-12-21  tone_days=336
  TXN    bars=2512  2016-12-22..2026-12-21  tone_days=0
  UBER   bars=1915  2019-05-10..2026-12-21  tone_days=0
  UNH    bars=2512  2016-12-22..2026-12-21  tone_days=0
  UPS    bars=2512  2016-12-22..2026-12-21  tone_days=0
  V      bars=2512  2016-12-22..2026-12-21  tone_days=0
  VZ     bars=2512  2016-12-22..2026-12-21  tone_days=0
  WMT    bars=2512  2016-12-22..2026-12-21  tone_days=0
  XOM    bars=2512  2016-12-22..2026-12-21  tone_days=0
tone files: 4 stocks, 1344 tone days
decision rows: 128781 total, 110805 development (train 65905, valid 22450, test 22450), built in 13.5 s

=== Rule scan (development tickers only) ===
market above 200d
  TRAIN n=49057 win5= 54.8% mean5= +0.31% ex5= +0.13%
  VALID n=22200 win5= 54.8% mean5= +0.48% ex5= +0.12%
  TEST  n=19100 win5= 52.1% mean5= +0.25% ex5= +0.10%
market below 200d
  TRAIN n=16848 win5= 55.8% mean5= +0.52% ex5= +0.18%
  VALID n=  250 win5= 89.2% mean5= +4.84% ex5= +0.68%
  TEST  n= 3350 win5= 59.7% mean5= +1.24% ex5= +0.14%
market up 20d
  TRAIN n=43459 win5= 54.1% mean5= +0.28% ex5= +0.12%
  VALID n=17000 win5= 55.2% mean5= +0.51% ex5= +0.15%
  TEST  n=14350 win5= 54.2% mean5= +0.49% ex5= +0.14%
market down 5d (< -3%)
  TRAIN n= 6470 win5= 58.3% mean5= +0.80% ex5= +0.29%
  VALID n=  800 win5= 65.5% mean5= +1.77% ex5= +0.22%
  TEST  n= 1100 win5= 67.5% mean5= +3.03% ex5= +0.07%
stock 1d drop (< -3%)
  TRAIN n= 4158 win5= 55.6% mean5= +0.70% ex5= +0.48%
  VALID n=  865 win5= 56.3% mean5= +1.13% ex5= +0.63%
  TEST  n= 1617 win5= 54.4% mean5= +1.17% ex5= +0.63%
stock 5d drop (< -5%)
  TRAIN n= 6666 win5= 55.7% mean5= +0.78% ex5= +0.41%
  VALID n= 1621 win5= 56.8% mean5= +0.98% ex5= +0.51%
  TEST  n= 2652 win5= 56.7% mean5= +1.29% ex5= +0.56%
stock 5d pop (> +5%)
  TRAIN n= 7797 win5= 53.1% mean5= +0.29% ex5= +0.09%
  VALID n= 2531 win5= 55.4% mean5= +0.61% ex5= +0.12%
  TEST  n= 3167 win5= 52.5% mean5= +0.29% ex5= +0.09%
above 200d & 5d drop (< -5%)
  TRAIN n= 3389 win5= 54.7% mean5= +0.52% ex5= +0.16%
  VALID n= 1567 win5= 55.6% mean5= +0.77% ex5= +0.41%
  TEST  n= 1952 win5= 52.7% mean5= +0.74% ex5= +0.40%
above 200d & 1d drop (< -3%)
  TRAIN n= 2052 win5= 57.2% mean5= +0.79% ex5= +0.27%
  VALID n=  833 win5= 54.7% mean5= +0.96% ex5= +0.55%
  TEST  n= 1215 win5= 51.3% mean5= +0.63% ex5= +0.45%
above 200d & 20d drop (< -10%)
  TRAIN n= 2264 win5= 56.5% mean5= +0.53% ex5= +0.18%
  VALID n= 1104 win5= 59.1% mean5= +1.23% ex5= +0.58%
  TEST  n= 1714 win5= 52.3% mean5= +0.39% ex5= +0.39%
above 200d & 20d pop (> +10%)
  TRAIN n= 6787 win5= 52.7% mean5= +0.33% ex5= +0.27%
  VALID n= 3344 win5= 55.4% mean5= +0.65% ex5= +0.27%
  TEST  n= 3334 win5= 54.4% mean5= +0.67% ex5= +0.47%
above 200d & near 52w high (> -3%)
  TRAIN n=14604 win5= 55.0% mean5= +0.23% ex5= +0.14%
  VALID n= 6792 win5= 55.8% mean5= +0.47% ex5= +0.14%
  TEST  n= 3946 win5= 53.1% mean5= +0.27% ex5= +0.12%
above 200d & deep 52w drawdown (< -20%)
  TRAIN n= 6282 win5= 53.2% mean5= +0.43% ex5= +0.26%
  VALID n= 3100 win5= 52.5% mean5= +0.50% ex5= +0.13%
  TEST  n= 4790 win5= 49.4% mean5= +0.10% ex5= +0.03%
above 200d & volume z > 1.0
  TRAIN n= 7093 win5= 53.3% mean5= +0.22% ex5= +0.10%
  VALID n= 3255 win5= 54.7% mean5= +0.57% ex5= +0.17%
  TEST  n= 2841 win5= 53.7% mean5= +0.51% ex5= +0.29%
above 200d & volume z > 1.5 & 5d down
  TRAIN n= 1937 win5= 54.7% mean5= +0.26% ex5= +0.04%
  VALID n=  866 win5= 53.5% mean5= +0.59% ex5= +0.22%
  TEST  n=  843 win5= 55.3% mean5= +0.79% ex5= +0.46%
above 200d & below 200d MA (< -5%)
  TRAIN n= 5478 win5= 54.0% mean5= +0.30% ex5= +0.13%
  VALID n= 3011 win5= 52.9% mean5= +0.39% ex5= -0.01%
  TEST  n= 4208 win5= 50.5% mean5= +0.24% ex5= +0.09%
above 200d & analog edge > 5pt
  TRAIN n=14048 win5= 55.4% mean5= +0.37% ex5= +0.13%
  VALID n= 6273 win5= 54.8% mean5= +0.48% ex5= +0.15%
  TEST  n= 5333 win5= 52.8% mean5= +0.26% ex5= +0.10%
above 200d & analog median > base
  TRAIN n=22986 win5= 55.3% mean5= +0.36% ex5= +0.12%
  VALID n=10257 win5= 55.0% mean5= +0.48% ex5= +0.12%
  TEST  n= 8980 win5= 52.1% mean5= +0.19% ex5= +0.07%
all days (baseline)
  TRAIN n=65905 win5= 55.1% mean5= +0.36% ex5= +0.14%
  VALID n=22450 win5= 55.2% mean5= +0.53% ex5= +0.13%
  TEST  n=22450 win5= 53.2% mean5= +0.40% ex5= +0.11%

=== Feature diagnostics ===
=== Baseline: every stock-day in the period ===
  TRAIN n=65905  win= 55.1%  mean5= +0.36%  ex5= +0.14% | beat SPY  50.9% of n=65905
  VALID n=22450  win= 55.2%  mean5= +0.53%  ex5= +0.13% | beat SPY  50.2% of n=22450
  TEST  n=22450  win= 53.2%  mean5= +0.40%  ex5= +0.11% | beat SPY  49.7% of n=22450

=== Single feature quintiles ===
mom5 (%)
  TRAIN n=13182  win= 55.5%  mean5= +0.59%  ex5= +0.29% | win% Q1..Q5: 55.5 54.4 55.2 56.6 53.7 | mean5 Q5-Q1: -0.30
  VALID n= 3956  win= 54.8%  mean5= +0.68%  ex5= +0.22% | win% Q1..Q5: 54.8 54.9 54.2 55.9 56.0 | mean5 Q5-Q1: -0.11
  TEST  n= 5196  win= 56.1%  mean5= +0.90%  ex5= +0.43% | win% Q1..Q5: 56.1 53.1 51.8 50.9 53.3 | mean5 Q5-Q1: -0.55
     (Q1 low..Q5 high; splits from TRAIN 20/40/60/80 percentiles)
mom20 (%)
  TRAIN n=13182  win= 56.3%  mean5= +0.63%  ex5= +0.29% | win% Q1..Q5: 56.3 54.8 55.2 54.5 54.6 | mean5 Q5-Q1: -0.24
  VALID n= 3524  win= 57.5%  mean5= +0.88%  ex5= +0.29% | win% Q1..Q5: 57.5 54.9 54.1 54.4 55.4 | mean5 Q5-Q1: -0.29
  TEST  n= 5322  win= 55.0%  mean5= +0.68%  ex5= +0.28% | win% Q1..Q5: 55.0 51.4 50.8 52.5 55.4 | mean5 Q5-Q1: +0.01
     (Q1 low..Q5 high; splits from TRAIN 20/40/60/80 percentiles)
mom60 (%)
  TRAIN n=13182  win= 57.4%  mean5= +0.89%  ex5= +0.41% | win% Q1..Q5: 57.4 54.9 54.3 54.5 54.3 | mean5 Q5-Q1: -0.58
  VALID n= 3370  win= 56.4%  mean5= +0.95%  ex5= +0.36% | win% Q1..Q5: 56.4 53.7 55.3 57.2 53.7 | mean5 Q5-Q1: -0.38
  TEST  n= 5388  win= 54.4%  mean5= +0.70%  ex5= +0.24% | win% Q1..Q5: 54.4 51.8 52.3 54.5 52.8 | mean5 Q5-Q1: -0.28
     (Q1 low..Q5 high; splits from TRAIN 20/40/60/80 percentiles)
vola20 (%)
  TRAIN n=13182  win= 55.1%  mean5= +0.14%  ex5= -0.01% | win% Q1..Q5: 55.1 55.1 56.1 54.5 54.7 | mean5 Q5-Q1: +0.51
  VALID n= 5504  win= 54.8%  mean5= +0.29%  ex5= -0.07% | win% Q1..Q5: 54.8 55.0 55.8 55.8 54.4 | mean5 Q5-Q1: +0.50
  TEST  n= 2370  win= 50.3%  mean5= +0.15%  ex5= -0.19% | win% Q1..Q5: 50.3 54.2 52.2 53.8 53.9 | mean5 Q5-Q1: +0.70
     (Q1 low..Q5 high; splits from TRAIN 20/40/60/80 percentiles)
pvolz (log volume z)
  TRAIN n=13182  win= 56.2%  mean5= +0.39%  ex5= +0.10% | win% Q1..Q5: 56.2 54.8 54.8 55.4 54.1 | mean5 Q5-Q1: -0.08
  VALID n= 3764  win= 53.3%  mean5= +0.32%  ex5= +0.10% | win% Q1..Q5: 53.3 53.9 55.6 56.7 56.0 | mean5 Q5-Q1: +0.40
  TEST  n= 4113  win= 52.7%  mean5= +0.36%  ex5= +0.04% | win% Q1..Q5: 52.7 52.7 53.2 52.9 54.4 | mean5 Q5-Q1: +0.25
     (Q1 low..Q5 high; splits from TRAIN 20/40/60/80 percentiles)
dist200 (%)
  TRAIN n=13182  win= 55.6%  mean5= +0.65%  ex5= +0.27% | win% Q1..Q5: 55.6 55.9 55.1 54.2 54.5 | mean5 Q5-Q1: -0.26
  VALID n= 2679  win= 53.2%  mean5= +0.47%  ex5= -0.00% | win% Q1..Q5: 53.2 55.2 55.9 57.5 53.8 | mean5 Q5-Q1: +0.01
  TEST  n= 5221  win= 52.9%  mean5= +0.60%  ex5= +0.11% | win% Q1..Q5: 52.9 52.7 53.3 55.3 52.1 | mean5 Q5-Q1: -0.03
     (Q1 low..Q5 high; splits from TRAIN 20/40/60/80 percentiles)
ddown252 (%)
  TRAIN n=13182  win= 55.2%  mean5= +0.74%  ex5= +0.35% | win% Q1..Q5: 55.2 55.8 55.4 54.0 55.0 | mean5 Q5-Q1: -0.51
  VALID n= 2634  win= 53.0%  mean5= +0.59%  ex5= +0.13% | win% Q1..Q5: 53.0 56.0 55.3 54.6 56.0 | mean5 Q5-Q1: -0.14
  TEST  n= 5514  win= 51.7%  mean5= +0.50%  ex5= +0.12% | win% Q1..Q5: 51.7 53.4 55.0 54.0 52.2 | mean5 Q5-Q1: -0.39
     (Q1 low..Q5 high; splits from TRAIN 20/40/60/80 percentiles)
ret1 (%)
  TRAIN n=13182  win= 55.3%  mean5= +0.54%  ex5= +0.26% | win% Q1..Q5: 55.3 55.5 55.4 55.7 53.5 | mean5 Q5-Q1: -0.28
  VALID n= 3707  win= 54.9%  mean5= +0.76%  ex5= +0.35% | win% Q1..Q5: 54.9 54.8 54.1 55.9 56.4 | mean5 Q5-Q1: -0.09
  TEST  n= 4893  win= 53.6%  mean5= +0.66%  ex5= +0.20% | win% Q1..Q5: 53.6 53.5 53.9 51.2 53.6 | mean5 Q5-Q1: -0.25
     (Q1 low..Q5 high; splits from TRAIN 20/40/60/80 percentiles)

=== Price/volume analog engine ===
  TRAIN analog win>base+5pt: n=20282 win=55.3% ex5=+0.15 | win<base-5pt: n=22258 win=54.8% ex5=+0.13 | between: n=23365 win=55.2% ex5=+0.14
  VALID analog win>base+5pt: n=6363 win=55.4% ex5=+0.15 | win<base-5pt: n=7576 win=54.6% ex5=+0.12 | between: n=8511 win=55.5% ex5=+0.12
  TEST  analog win>base+5pt: n=6452 win=54.6% ex5=+0.13 | win<base-5pt: n=7703 win=52.5% ex5=+0.16 | between: n=8295 win=52.8% ex5=+0.04
analog win minus base win (pts)
  TRAIN n=13182  win= 54.6%  mean5= +0.35%  ex5= +0.14% | win% Q1..Q5: 54.6 55.1 55.1 55.3 55.3 | mean5 Q5-Q1: +0.05
  VALID n= 4271  win= 54.6%  mean5= +0.51%  ex5= +0.08% | win% Q1..Q5: 54.6 55.3 54.6 55.7 55.6 | mean5 Q5-Q1: +0.07
  TEST  n= 4589  win= 52.3%  mean5= +0.37%  ex5= +0.17% | win% Q1..Q5: 52.3 52.9 53.6 52.7 54.8 | mean5 Q5-Q1: +0.15
     (Q1 low..Q5 high; splits from TRAIN 20/40/60/80 percentiles)
analog median 5d minus base median (pts)
  TRAIN n=13182  win= 54.6%  mean5= +0.43%  ex5= +0.21% | win% Q1..Q5: 54.6 55.0 55.3 55.3 55.2 | mean5 Q5-Q1: +0.05
  VALID n= 4980  win= 54.4%  mean5= +0.57%  ex5= +0.16% | win% Q1..Q5: 54.4 55.0 55.8 54.8 55.8 | mean5 Q5-Q1: +0.12
  TEST  n= 5417  win= 52.3%  mean5= +0.45%  ex5= +0.21% | win% Q1..Q5: 52.3 53.3 52.7 53.4 54.2 | mean5 Q5-Q1: +0.18
     (Q1 low..Q5 high; splits from TRAIN 20/40/60/80 percentiles)


=== Trained verdict models (iteration 2) ===
samples: dev train 65905, valid 22450, test 22450; final holdout 17976 (recent 3592)

--- Target: HIGHER after 5 days ---
  S1 core          lambda=0.0003  logloss=0.6881 auc=0.4906 top10win=62.1% (base 55.2%)
  S1 core          lambda=0.003   logloss=0.6881 auc=0.4905 top10win=62.0% (base 55.2%)
  S2 momentum      lambda=0.0003  logloss=0.6878 auc=0.5241 top10win=52.2% (base 55.2%)
  S2 momentum      lambda=0.003   logloss=0.6877 auc=0.5231 top10win=52.8% (base 55.2%)
  S3 dip           lambda=0.0003  logloss=0.6886 auc=0.4901 top10win=57.4% (base 55.2%)
  S3 dip           lambda=0.003   logloss=0.6885 auc=0.4901 top10win=57.6% (base 55.2%)
  S4 wide          lambda=0.0003  logloss=0.6892 auc=0.5081 top10win=50.6% (base 55.2%)
  S4 wide          lambda=0.003   logloss=0.6892 auc=0.5062 top10win=50.5% (base 55.2%)
  S5 core+analog   lambda=0.0003  logloss=0.6882 auc=0.4892 top10win=59.4% (base 55.2%)
  S5 core+analog   lambda=0.003   logloss=0.6882 auc=0.4892 top10win=59.4% (base 55.2%)
chosen on VALID: S2 momentum lambda=0.003 (logloss 0.6877 auc 0.5231)
  weights:
    mom5               w=-0.0403  mean=   +0.365  sd=  4.966
    mom20              w=-0.0092  mean=   +1.461  sd=  9.797
    mom60              w=-0.2372  mean=   +4.325  sd= 16.801
    rel20              w=+0.0186  mean=   +0.540  sd=  7.974
    rel60              w=+0.2079  mean=   +1.638  sd= 14.273
    dist200            w=-0.0139  mean=   +5.713  sd= 17.370
    spy_above200       w=+0.0708  mean=   +0.744  sd=  0.436
    spy_mom20          w=-0.0451  mean=   +0.921  sd=  5.278
    range20            w=+0.0544  mean=   +0.137  sd=  0.717
    intercept 0.2046
  cuts from TRAIN: p05=0.508 p10=0.518 p20=0.530 p80=0.571 p90=0.582 p95=0.593
VALID
  top 5%         n=  425  win= 33.6%  median= -1.61%  mean= -1.69%  ex5= -0.88%  beatSPY= 38.4%
  top 10%        n=  798  win= 55.8%  median= +0.47%  mean= +0.67%  ex5= +0.14%  beatSPY= 50.1%
  top 20%        n= 1512  win= 57.8%  median= +0.80%  mean= +0.83%  ex5= +0.13%  beatSPY= 50.7%
  middle         n=14591  win= 56.7%  median= +0.55%  mean= +0.67%  ex5= +0.19%  beatSPY= 50.6%
  bottom 20%     n= 3126  win= 51.4%  median= +0.15%  mean= +0.15%  ex5= +0.05%  beatSPY= 50.2%
  bottom 10%     n= 1299  win= 53.1%  median= +0.25%  mean= +0.39%  ex5= +0.16%  beatSPY= 50.0%
  bottom 5%      n=  699  win= 50.6%  median= +0.04%  mean= +0.00%  ex5= -0.21%  beatSPY= 48.8%
DEV TEST (time holdout, 2025-2026)
  top 5%         n=  902  win= 59.8%  median= +1.21%  mean= +1.86%  ex5= +0.56%  beatSPY= 54.4%
  top 10%        n=  971  win= 46.1%  median= -0.50%  mean= -0.07%  ex5= +0.06%  beatSPY= 50.1%
  top 20%        n= 2289  win= 56.1%  median= +0.63%  mean= +0.59%  ex5= +0.32%  beatSPY= 51.9%
  middle         n=13981  win= 52.9%  median= +0.28%  mean= +0.33%  ex5= +0.05%  beatSPY= 48.8%
  bottom 20%     n= 2081  win= 53.0%  median= +0.33%  mean= +0.45%  ex5= +0.17%  beatSPY= 50.0%
  bottom 10%     n= 1202  win= 54.4%  median= +0.40%  mean= +0.58%  ex5= +0.36%  beatSPY= 52.8%
  bottom 5%      n= 1024  win= 51.5%  median= +0.15%  mean= -0.26%  ex5= -0.35%  beatSPY= 47.9%
FINAL HOLD-OUT TICKERS (unseen, all years)
  top 5%         n=  814  win= 58.0%  median= +0.83%  mean= +0.99%  ex5= +0.03%  beatSPY= 49.9%
  top 10%        n=  824  win= 53.3%  median= +0.28%  mean= +0.21%  ex5= -0.17%  beatSPY= 45.9%
  top 20%        n= 1670  win= 58.9%  median= +0.75%  mean= +0.73%  ex5= +0.20%  beatSPY= 52.9%
  middle         n=10996  win= 54.4%  median= +0.34%  mean= +0.25%  ex5= +0.04%  beatSPY= 50.0%
  bottom 20%     n= 1884  win= 49.8%  median= +0.00%  mean= +0.02%  ex5= -0.12%  beatSPY= 45.2%
  bottom 10%     n=  947  win= 54.7%  median= +0.38%  mean= +0.29%  ex5= -0.04%  beatSPY= 49.5%
  bottom 5%      n=  841  win= 52.3%  median= +0.21%  mean= +0.11%  ex5= -0.01%  beatSPY= 48.6%
FINAL HOLD-OUT TICKERS (unseen, recent)
  top 5%         n=  157  win= 49.7%  median= -0.02%  mean= +0.18%  ex5= -0.67%  beatSPY= 47.8%
  top 10%        n=  159  win= 44.0%  median= -0.54%  mean= -0.67%  ex5= -0.63%  beatSPY= 40.9%
  top 20%        n=  358  win= 51.7%  median= +0.19%  mean= -0.10%  ex5= -0.11%  beatSPY= 49.2%
  middle         n= 2272  win= 52.9%  median= +0.32%  mean= +0.31%  ex5= -0.03%  beatSPY= 49.7%
  bottom 20%     n=  336  win= 45.5%  median= -0.33%  mean= -0.03%  ex5= -0.17%  beatSPY= 44.3%
  bottom 10%     n=  177  win= 47.5%  median= -0.21%  mean= -0.28%  ex5= -0.58%  beatSPY= 46.3%
  bottom 5%      n=  133  win= 51.9%  median= +0.29%  mean= -0.49%  ex5= -0.65%  beatSPY= 46.6%
Trading VALID:
  all days raw   n=22450  win= 55.2%  median= +0.43%  mean= +0.53%  ex5= +0.13%  beatSPY= 50.2%
  long top 20%     trades= 798  win= 55.6%  avg= +0.58%  median= +0.55%  ex5= -0.03%  tickers+ 34/50
  long top 10%     trades= 407  win= 55.0%  avg= +0.49%  median= +0.31%  ex5= -0.07%  tickers+ 29/50
  long top 5%      trades= 157  win= 39.5%  avg= -1.10%  median= -1.14%  ex5= -0.85%  tickers+ 17/49
  short bottom 10% trades= 647  win= 47.0%  avg= -0.31%  median= -0.18%  ex5= -0.17%  tickers+ 17/50
  short bottom 5%  trades= 273  win= 46.2%  avg= -0.16%  median= -0.22%  ex5= -0.04%  tickers+ 17/50
  random-entry luck p: top10 0.005, top5 1.000
Trading DEV TEST:
  all days raw   n=22450  win= 53.2%  median= +0.32%  mean= +0.40%  ex5= +0.11%  beatSPY= 49.7%
  long top 20%     trades=1291  win= 53.7%  avg= +0.48%  median= +0.38%  ex5= +0.19%  tickers+ 35/50
  long top 10%     trades= 632  win= 47.8%  avg= +0.26%  median= -0.20%  ex5= +0.01%  tickers+ 25/50
  long top 5%      trades= 316  win= 56.3%  avg= +1.04%  median= +0.87%  ex5= +0.29%  tickers+ 34/50
  short bottom 10% trades= 660  win= 46.7%  avg= -0.28%  median= -0.35%  ex5= -0.05%  tickers+ 20/50
  short bottom 5%  trades= 337  win= 49.9%  avg= +0.17%  median= -0.02%  ex5= +0.30%  tickers+ 22/50
  random-entry luck p: top10 0.343, top5 0.010
Trading FINAL HOLD-OUT (all years):
  all days raw   n=17976  win= 54.4%  median= +0.35%  mean= +0.30%  ex5= +0.02%  beatSPY= 49.5%
  long top 20%     trades= 942  win= 56.2%  avg= +0.58%  median= +0.72%  ex5= +0.00%  tickers+ 8/8
  long top 10%     trades= 504  win= 54.0%  avg= +0.41%  median= +0.35%  ex5= -0.19%  tickers+ 5/8
  long top 5%      trades= 267  win= 56.9%  avg= +0.59%  median= +0.61%  ex5= -0.17%  tickers+ 7/8
  short bottom 10% trades= 540  win= 45.9%  avg= -0.38%  median= -0.38%  ex5= -0.15%  tickers+ 1/8
  short bottom 5%  trades= 286  win= 46.5%  avg= -0.18%  median= -0.28%  ex5= +0.07%  tickers+ 2/8
  random-entry luck p: top10 0.154, top5 0.075
Trading FINAL HOLD-OUT (recent):
  all days raw   n= 3592  win= 51.2%  median= +0.15%  mean= +0.13%  ex5= -0.16%  beatSPY= 48.4%
  long top 20%     trades= 196  win= 48.0%  avg= -0.20%  median= -0.27%  ex5= -0.52%  tickers+ 3/8
  long top 10%     trades= 100  win= 44.0%  avg= -0.56%  median= -0.63%  ex5= -0.65%  tickers+ 3/8
  long top 5%      trades=  58  win= 48.3%  avg= -0.19%  median= -0.14%  ex5= -0.86%  tickers+ 3/8
  short bottom 10% trades=  96  win= 52.1%  avg= +0.01%  median= +0.79%  ex5= +0.34%  tickers+ 3/8
  short bottom 5%  trades=  42  win= 54.8%  avg= +0.92%  median= +0.32%  ex5= +1.25%  tickers+ 4/8
  random-entry luck p: top10 0.587, top5 0.418
Top 5% long trades by year - DEV TEST:
  2025  trades=149  win= 63.1%  avg net= +2.28%
  2026  trades=167  win= 50.3%  avg net= -0.07%
Top 5% long trades by year - FINAL HOLD-OUT:
  2018  trades= 53  win= 62.3%  avg net= +0.19%
  2019  trades= 13  win= 84.6%  avg net= +2.49%
  2020  trades= 40  win= 50.0%  avg net= +1.51%
  2021  trades=  1  win=100.0%  avg net= +1.34%
  2022  trades= 65  win= 60.0%  avg net= +0.69%
  2023  trades= 25  win= 56.0%  avg net= +0.19%
  2024  trades=  6  win= 83.3%  avg net= +6.53%
  2025  trades= 33  win= 48.5%  avg net= -1.15%
  2026  trades= 31  win= 41.9%  avg net= +0.07%
DEPLOY up model (trained on TRAIN+VALID, lambda=0.003):
    feat mom5  mu=+0.422114  sd=4.855634  w=-0.02804306
    feat mom20  mu=+1.714480  sd=9.616232  w=-0.01033296
    feat mom60  mu=+5.124160  sd=16.777627  w=-0.21959926
    feat rel20  mu=+0.554913  sd=8.064826  w=+0.00948408
    feat rel60  mu=+1.632060  sd=14.581603  w=+0.19253209
    feat dist200  mu=+7.111014  sd=17.588679  w=-0.00643171
    feat spy_above200  mu=+0.806485  sd=0.395055  w=+0.04844725
    feat spy_mom20  mu=+1.159566  sd=4.819570  w=-0.03648699
    feat range20  mu=+0.141301  sd=0.717221  w=+0.04849105
    intercept +0.20522802
    DEPLOY cuts on fit rows: p05=0.5155 p10=0.5236 p20=0.5330 p50=0.5505 p80=0.5682 p90=0.5788 p95=0.5883 p99=0.6166

--- Target: BEATS SPY after 5 days ---
  S1 core          lambda=0.0003  logloss=0.6933 auc=0.5011 top10win=51.6% (base 50.2%)
  S1 core          lambda=0.003   logloss=0.6933 auc=0.5010 top10win=51.6% (base 50.2%)
  S2 momentum      lambda=0.0003  logloss=0.6933 auc=0.5006 top10win=51.8% (base 50.2%)
  S2 momentum      lambda=0.003   logloss=0.6933 auc=0.5005 top10win=51.9% (base 50.2%)
  S3 dip           lambda=0.0003  logloss=0.6934 auc=0.5020 top10win=51.4% (base 50.2%)
  S3 dip           lambda=0.003   logloss=0.6934 auc=0.5020 top10win=51.4% (base 50.2%)
  S4 wide          lambda=0.0003  logloss=0.6934 auc=0.5011 top10win=51.5% (base 50.2%)
  S4 wide          lambda=0.003   logloss=0.6934 auc=0.5012 top10win=51.8% (base 50.2%)
  S5 core+analog   lambda=0.0003  logloss=0.6934 auc=0.4993 top10win=51.8% (base 50.2%)
  S5 core+analog   lambda=0.003   logloss=0.6934 auc=0.4992 top10win=51.9% (base 50.2%)
chosen on VALID: S2 momentum lambda=0.003 (logloss 0.6933 auc 0.5005)
  weights:
    mom5               w=-0.0497  mean=   +0.365  sd=  4.966
    mom20              w=-0.0090  mean=   +1.461  sd=  9.797
    mom60              w=-0.0501  mean=   +4.325  sd= 16.801
    rel20              w=+0.0011  mean=   +0.540  sd=  7.974
    rel60              w=+0.0126  mean=   +1.638  sd= 14.273
    dist200            w=+0.0519  mean=   +5.713  sd= 17.370
    spy_above200       w=-0.0172  mean=   +0.744  sd=  0.436
    spy_mom20          w=-0.0184  mean=   +0.921  sd=  5.278
    range20            w=+0.0119  mean=   +0.137  sd=  0.717
    intercept 0.0346
  cuts from TRAIN: p05=0.485 p10=0.492 p20=0.498 p80=0.519 p90=0.527 p95=0.535
VALID
  top 5%         n=  474  win= 61.4%  median= +1.56%  mean= +1.75%  ex5= +0.98%  beatSPY= 55.9%
  top 10%        n=  660  win= 55.0%  median= +0.64%  mean= +1.03%  ex5= +0.50%  beatSPY= 53.6%
  top 20%        n= 1633  win= 55.4%  median= +0.55%  mean= +0.62%  ex5= +0.14%  beatSPY= 49.7%
  middle         n=15025  win= 55.0%  median= +0.38%  mean= +0.47%  ex5= +0.08%  beatSPY= 49.8%
  bottom 20%     n= 2756  win= 55.8%  median= +0.41%  mean= +0.57%  ex5= +0.23%  beatSPY= 50.5%
  bottom 10%     n= 1118  win= 57.0%  median= +0.63%  mean= +0.43%  ex5= +0.13%  beatSPY= 53.5%
  bottom 5%      n=  784  win= 49.6%  median= -0.06%  mean= +0.23%  ex5= -0.12%  beatSPY= 47.2%
DEV TEST (time holdout, 2025-2026)
  top 5%         n= 1259  win= 63.6%  median= +2.42%  mean= +2.68%  ex5= +1.15%  beatSPY= 54.8%
  top 10%        n= 1152  win= 55.9%  median= +0.76%  mean= +0.58%  ex5= +0.01%  beatSPY= 49.4%
  top 20%        n= 2106  win= 50.2%  median= +0.03%  mean= -0.11%  ex5= -0.13%  beatSPY= 49.6%
  middle         n=12459  win= 53.0%  median= +0.28%  mean= +0.27%  ex5= +0.07%  beatSPY= 49.9%
  bottom 20%     n= 2485  win= 53.0%  median= +0.29%  mean= +0.35%  ex5= +0.07%  beatSPY= 49.3%
  bottom 10%     n= 1452  win= 52.4%  median= +0.20%  mean= +0.42%  ex5= +0.23%  beatSPY= 49.1%
  bottom 5%      n= 1537  win= 49.8%  median= -0.03%  mean= +0.19%  ex5= -0.04%  beatSPY= 45.4%
FINAL HOLD-OUT TICKERS (unseen, all years)
  top 5%         n=  553  win= 61.8%  median= +1.72%  mean= +1.60%  ex5= +0.23%  beatSPY= 53.0%
  top 10%        n=  727  win= 55.4%  median= +0.61%  mean= +0.49%  ex5= -0.04%  beatSPY= 48.6%
  top 20%        n= 1582  win= 55.1%  median= +0.53%  mean= +0.41%  ex5= -0.02%  beatSPY= 50.8%
  middle         n=11598  win= 54.7%  median= +0.34%  mean= +0.26%  ex5= +0.06%  beatSPY= 50.0%
  bottom 20%     n= 1946  win= 53.1%  median= +0.26%  mean= +0.22%  ex5= -0.02%  beatSPY= 48.7%
  bottom 10%     n=  918  win= 50.3%  median= +0.07%  mean= -0.04%  ex5= -0.28%  beatSPY= 44.4%
  bottom 5%      n=  652  win= 48.5%  median= -0.15%  mean= -0.02%  ex5= -0.08%  beatSPY= 44.6%
FINAL HOLD-OUT TICKERS (unseen, recent)
  top 5%         n=  157  win= 61.8%  median= +2.13%  mean= +1.47%  ex5= -0.59%  beatSPY= 46.5%
  top 10%        n=  163  win= 57.7%  median= +0.96%  mean= +0.96%  ex5= +0.05%  beatSPY= 50.3%
  top 20%        n=  348  win= 47.1%  median= -0.49%  mean= -0.68%  ex5= -0.60%  beatSPY= 48.3%
  middle         n= 2003  win= 52.2%  median= +0.21%  mean= +0.13%  ex5= -0.05%  beatSPY= 49.8%
  bottom 20%     n=  430  win= 47.9%  median= -0.13%  mean= +0.16%  ex5= -0.17%  beatSPY= 43.7%
  bottom 10%     n=  249  win= 45.4%  median= -0.46%  mean= -0.44%  ex5= -0.64%  beatSPY= 44.6%
  bottom 5%      n=  242  win= 50.0%  median= +0.04%  mean= +0.45%  ex5= +0.21%  beatSPY= 48.8%
Trading VALID:
  all days raw   n=22450  win= 55.2%  median= +0.43%  mean= +0.53%  ex5= +0.13%  beatSPY= 50.2%
  long top 20%     trades= 859  win= 54.7%  avg= +0.76%  median= +0.50%  ex5= +0.26%  tickers+ 35/50
  long top 10%     trades= 393  win= 57.0%  avg= +1.27%  median= +0.99%  ex5= +0.72%  tickers+ 33/46
  long top 5%      trades= 177  win= 56.5%  avg= +1.39%  median= +0.94%  ex5= +0.81%  tickers+ 27/35
  short bottom 10% trades= 661  win= 44.0%  avg= -0.52%  median= -0.56%  ex5= -0.20%  tickers+ 16/50
  short bottom 5%  trades= 293  win= 46.1%  avg= -0.48%  median= -0.39%  ex5= -0.13%  tickers+ 21/44
  random-entry luck p: top10 0.005, top5 0.005
Trading DEV TEST:
  all days raw   n=22450  win= 53.2%  median= +0.32%  mean= +0.40%  ex5= +0.11%  beatSPY= 49.7%
  long top 20%     trades=1315  win= 51.6%  avg= +0.49%  median= +0.19%  ex5= +0.07%  tickers+ 32/50
  long top 10%     trades= 749  win= 54.7%  avg= +0.91%  median= +0.70%  ex5= +0.31%  tickers+ 32/50
  long top 5%      trades= 436  win= 59.2%  avg= +1.75%  median= +1.62%  ex5= +0.69%  tickers+ 42/50
  short bottom 10% trades= 964  win= 46.8%  avg= -0.43%  median= -0.34%  ex5= -0.16%  tickers+ 15/50
  short bottom 5%  trades= 539  win= 50.5%  avg= -0.12%  median= +0.11%  ex5= +0.11%  tickers+ 23/48
  random-entry luck p: top10 0.020, top5 0.005
Trading FINAL HOLD-OUT (all years):
  all days raw   n=17976  win= 54.4%  median= +0.35%  mean= +0.30%  ex5= +0.02%  beatSPY= 49.5%
  long top 20%     trades= 864  win= 55.1%  avg= +0.47%  median= +0.52%  ex5= -0.02%  tickers+ 8/8
  long top 10%     trades= 424  win= 58.0%  avg= +0.77%  median= +0.92%  ex5= +0.05%  tickers+ 8/8
  long top 5%      trades= 203  win= 56.2%  avg= +1.05%  median= +0.78%  ex5= -0.01%  tickers+ 8/8
  short bottom 10% trades= 531  win= 47.1%  avg= -0.17%  median= -0.35%  ex5= +0.04%  tickers+ 4/8
  short bottom 5%  trades= 249  win= 49.8%  avg= -0.19%  median= -0.00%  ex5= +0.05%  tickers+ 2/8
  random-entry luck p: top10 0.035, top5 0.010
Trading FINAL HOLD-OUT (recent):
  all days raw   n= 3592  win= 51.2%  median= +0.15%  mean= +0.13%  ex5= -0.16%  beatSPY= 48.4%
  long top 20%     trades= 204  win= 51.5%  avg= +0.08%  median= +0.31%  ex5= -0.34%  tickers+ 4/8
  long top 10%     trades= 103  win= 56.3%  avg= +0.72%  median= +0.99%  ex5= -0.18%  tickers+ 6/8
  long top 5%      trades=  54  win= 59.3%  avg= +1.67%  median= +1.66%  ex5= -0.02%  tickers+ 8/8
  short bottom 10% trades= 159  win= 50.3%  avg= -0.12%  median= +0.11%  ex5= +0.22%  tickers+ 4/8
  short bottom 5%  trades=  80  win= 50.0%  avg= -0.60%  median= +0.02%  ex5= -0.33%  tickers+ 4/8
  random-entry luck p: top10 0.075, top5 0.005
Top 5% long trades by year - DEV TEST:
  2025  trades=188  win= 57.4%  avg net= +1.53%
  2026  trades=248  win= 60.5%  avg net= +1.92%
Top 5% long trades by year - FINAL HOLD-OUT:
  2018  trades= 32  win= 56.2%  avg net= +1.02%
  2019  trades=  6  win=100.0%  avg net= +5.64%
  2020  trades= 42  win= 47.6%  avg net= +1.64%
  2021  trades=  3  win= 66.7%  avg net= -0.18%
  2022  trades= 50  win= 62.0%  avg net= +0.10%
  2023  trades=  8  win= 12.5%  avg net= -1.84%
  2024  trades=  6  win= 50.0%  avg net= +0.20%
  2025  trades= 31  win= 54.8%  avg net= +0.52%
  2026  trades= 25  win= 64.0%  avg net= +2.82%
DEPLOY beat model (trained on TRAIN+VALID, lambda=0.003):
    feat mom5  mu=+0.422114  sd=4.855634  w=-0.04135094
    feat mom20  mu=+1.714480  sd=9.616232  w=-0.01057360
    feat mom60  mu=+5.124160  sd=16.777627  w=-0.04135221
    feat rel20  mu=+0.554913  sd=8.064826  w=-0.00341044
    feat rel60  mu=+1.632060  sd=14.581603  w=+0.00403784
    feat dist200  mu=+7.111014  sd=17.588679  w=+0.05735619
    feat spy_above200  mu=+0.806485  sd=0.395055  w=-0.02291938
    feat spy_mom20  mu=+1.159566  sd=4.819570  w=-0.01539009
    feat range20  mu=+0.141301  sd=0.717221  w=+0.01923615
    intercept +0.02807522
    DEPLOY cuts on fit rows: p05=0.4874 p10=0.4929 p20=0.4979 p50=0.5061 p80=0.5159 p90=0.5231 p95=0.5299 p99=0.5480
