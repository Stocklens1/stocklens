# StockLens training marathon - final report

clock: started 2026-12-22 06:35:11, deadline 2026-12-22 21:35:11, finalized 2026-12-22 21:35:11
candidates tried: 166493
rows: dev 308951, holdout 17976
Selection rule: mean over the yearly walk-forward folds (2019-2024, development stocks only) of (0.5 x top-5% net + 0.5 x top-10% net), minus 0.35 x fold-to-fold spread. Fits use data before each test year with a 10-day gap. The 8 holdout tickers never entered fitting or selection.

## Best candidate
features: mkt_drop5 spy_ret1 spy_dist200
lambda: 0.000440922
recency half-life (years): 1.5
score: 2.2391
fold means: top5 +3.518%  top10 +1.645%  top20 +1.268%  win10 68.8%  auc 0.4880  logloss 0.6934  positive folds 6/6

Walk-forward folds (fit on earlier dev data, trade the test year, 0.10% cost, no overlap):
  2019  top5=+2.731%  top10=+1.828%  x=+2.279%  win10=79.2%  auc=0.5147
  2020  top5=+7.121%  top10=+1.741%  x=+4.431%  win10=58.8%  auc=0.4983
  2021  top5=+3.304%  top10=+2.260%  x=+2.782%  win10=74.9%  auc=0.5010
  2022  top5=+3.434%  top10=+1.319%  x=+2.377%  win10=58.5%  auc=0.4861
  2023  top5=+2.352%  top10=+1.330%  x=+1.841%  win10=67.6%  auc=0.4605
  2024  top5=+2.166%  top10=+1.392%  x=+1.779%  win10=73.8%  auc=0.4676

## Development time test (2025-2026; model fit on dev data through the VALID cut)
VALID range: 2023-05-17..2025-03-03
VALID slices
  top 5%         n=    0  win=  0.0%  median= +0.00%  mean= +0.00%  ex5= +0.00%  beatSPY=  0.0%
  top 10%        n=    0  win=  0.0%  median= +0.00%  mean= +0.00%  ex5= +0.00%  beatSPY=  0.0%
  top 20%        n= 1112  win= 72.7%  median= +2.19%  mean= +2.39%  ex5= -0.27%  beatSPY= 43.8%
  middle         n=44897  win= 55.2%  median= +0.39%  mean= +0.42%  ex5= -0.02%  beatSPY= 48.4%
  bottom 20%     n= 9452  win= 51.3%  median= +0.09%  mean= +0.15%  ex5= -0.09%  beatSPY= 47.2%
  bottom 10%     n= 6116  win= 54.4%  median= +0.33%  mean= +0.39%  ex5= +0.22%  beatSPY= 51.7%
  bottom 5%      n=  834  win= 51.1%  median= +0.05%  mean= -0.42%  ex5= +0.70%  beatSPY= 62.5%
Trading VALID:
  all days raw   n=62411  win= 54.8%  median= +0.36%  mean= +0.40%  ex5= -0.00%  beatSPY= 48.6%
  long top 20%     trades= 278  win= 68.3%  avg= +1.91%  median= +1.96%  tickers+ 109/139
  long top 10%     trades=   0  win=  0.0%  avg= +0.00%  median= +0.00%  tickers+ 0/0
  long top 5%      trades=   0  win=  0.0%  avg= +0.00%  median= +0.00%  tickers+ 0/0
  short bottom 10% trades=2085  win= 49.5%  avg= -0.07%  median= -0.05%  tickers+ 64/139
  short bottom 5%  trades= 278  win= 32.4%  avg= -0.80%  median= -1.23%  tickers+ 44/139
  random-entry luck p: top10 1.000, top5 1.000
DEV TEST range: 2025-03-04..2026-12-14
DEV TEST slices
  top 5%         n=  695  win= 66.5%  median= +2.41%  mean= +2.44%  ex5= -0.03%  beatSPY= 48.1%
  top 10%        n= 1390  win= 69.4%  median= +1.58%  mean= +2.12%  ex5= -0.34%  beatSPY= 46.8%
  top 20%        n= 7506  win= 57.1%  median= +0.74%  mean= +0.49%  ex5= -0.29%  beatSPY= 47.4%
  middle         n=48928  win= 52.9%  median= +0.27%  mean= +0.28%  ex5= +0.09%  beatSPY= 49.3%
  bottom 20%     n= 3197  win= 46.2%  median= -0.34%  mean= -0.32%  ex5= +0.36%  beatSPY= 53.7%
  bottom 10%     n=  695  win= 47.3%  median= -0.17%  mean= -0.31%  ex5= +0.02%  beatSPY= 54.1%
  bottom 5%      n=    0  win=  0.0%  median= +0.00%  mean= +0.00%  ex5= +0.00%  beatSPY=  0.0%
Trading DEV TEST:
  all days raw   n=62411  win= 53.5%  median= +0.32%  mean= +0.33%  ex5= +0.04%  beatSPY= 49.3%
  long top 20%     trades=2641  win= 53.3%  avg= +0.39%  median= +0.33%  tickers+ 79/139
  long top 10%     trades= 834  win= 69.3%  avg= +2.32%  median= +1.84%  tickers+ 130/139
  long top 5%      trades= 278  win= 85.3%  avg= +4.71%  median= +4.32%  tickers+ 129/139
  short bottom 10% trades= 417  win= 44.4%  avg= -0.38%  median= -0.40%  tickers+ 54/139
  short bottom 5%  trades=   0  win=  0.0%  avg= +0.00%  median= +0.00%  tickers+ 0/0
  random-entry luck p: top10 0.003, top5 0.003
Top 5% long trades by year - DEV TEST:
  2025  trades=278  win= 85.3%  avg net= +4.71%

## Final holdout (8 unseen tickers; model refit on ALL dev data, scored once)
Holdout range: 2018-01-05..2026-12-14
HOLD-OUT slices (all years)
  top 5%         n=  904  win= 54.9%  median= +0.42%  mean= +0.29%  ex5= +0.17%  beatSPY= 51.9%
  top 10%        n=  896  win= 51.3%  median= +0.13%  mean= -0.03%  ex5= +0.06%  beatSPY= 49.1%
  top 20%        n= 1800  win= 57.1%  median= +0.47%  mean= +0.47%  ex5= +0.15%  beatSPY= 50.2%
  middle         n=10776  win= 53.0%  median= +0.23%  mean= +0.14%  ex5= -0.03%  beatSPY= 48.6%
  bottom 20%     n= 1800  win= 55.0%  median= +0.46%  mean= +0.43%  ex5= +0.00%  beatSPY= 50.5%
  bottom 10%     n=  896  win= 60.4%  median= +1.20%  mean= +1.09%  ex5= +0.22%  beatSPY= 53.9%
  bottom 5%      n=  904  win= 60.5%  median= +1.10%  mean= +1.04%  ex5= +0.04%  beatSPY= 51.2%
Trading HOLD-OUT (all years):
  all days raw   n=17976  win= 54.4%  median= +0.35%  mean= +0.30%  ex5= +0.02%  beatSPY= 49.5%
  long top 20%     trades=2008  win= 53.2%  avg= +0.15%  median= +0.26%  tickers+ 7/8
  long top 10%     trades=1264  win= 52.6%  avg= +0.12%  median= +0.20%  tickers+ 5/8
  long top 5%      trades= 728  win= 53.2%  avg= +0.13%  median= +0.29%  tickers+ 7/8
  short bottom 10% trades= 672  win= 40.2%  avg= -0.83%  median= -1.01%  tickers+ 0/8
  short bottom 5%  trades= 512  win= 39.5%  avg= -0.91%  median= -1.07%  tickers+ 0/8
  random-entry luck p: top10 0.289, top5 0.282
HOLD-OUT recent range: 2025-03-04..2026-12-14
HOLD-OUT slices (recent)
  top 5%         n=  176  win= 54.0%  median= +0.39%  mean= +0.29%  ex5= -0.38%  beatSPY= 50.6%
  top 10%        n=   80  win= 43.8%  median= -0.51%  mean= -0.98%  ex5= -0.65%  beatSPY= 42.5%
  top 20%        n=  344  win= 52.6%  median= +0.22%  mean= +0.37%  ex5= +0.00%  beatSPY= 47.1%
  middle         n= 2392  win= 50.2%  median= +0.04%  mean= +0.09%  ex5= -0.04%  beatSPY= 48.9%
  bottom 20%     n=  328  win= 45.4%  median= -0.54%  mean= -0.48%  ex5= -0.56%  beatSPY= 48.5%
  bottom 10%     n=  120  win= 65.0%  median= +1.91%  mean= +0.22%  ex5= -0.10%  beatSPY= 54.2%
  bottom 5%      n=  152  win= 66.4%  median= +2.31%  mean= +1.82%  ex5= -1.05%  beatSPY= 38.8%
Trading HOLD-OUT (recent):
  all days raw   n= 3592  win= 51.2%  median= +0.15%  mean= +0.13%  ex5= -0.16%  beatSPY= 48.4%
  long top 20%     trades= 384  win= 47.1%  avg= -0.28%  median= -0.24%  tickers+ 3/8
  long top 10%     trades= 208  win= 49.5%  avg= -0.17%  median= -0.04%  tickers+ 4/8
  long top 5%      trades= 152  win= 54.6%  avg= +0.30%  median= +0.51%  tickers+ 6/8
  short bottom 10% trades= 112  win= 36.6%  avg= -0.66%  median= -1.52%  tickers+ 1/8
  short bottom 5%  trades=  88  win= 38.6%  avg= -0.99%  median= -1.81%  tickers+ 1/8
  random-entry luck p: top10 0.369, top5 0.140
Top 5% long trades by year - HOLD-OUT:
  2018  trades= 48  win= 35.4%  avg net= -1.65%
  2019  trades= 24  win= 66.7%  avg net= +0.40%
  2020  trades=160  win= 49.4%  avg net= -0.92%
  2021  trades=104  win= 62.5%  avg net= +0.92%
  2022  trades=136  win= 52.9%  avg net= +0.54%
  2023  trades= 48  win= 47.9%  avg net= +0.35%
  2024  trades= 48  win= 52.1%  avg net= +1.08%
  2025  trades= 88  win= 58.0%  avg net= +0.49%
  2026  trades= 72  win= 54.2%  avg net= +0.41%

## Deploy model (refit on all dev rows)
rows=308951  lambda=0.000440922  halflife=1.5  bias=-0.02151256
  term mkt_drop5 mu=0.099582 sd=0.299443 w=-0.02972005
  term spy_ret1 mu=0.055259 sd=1.200431 w=0.02483860
  term spy_dist200 mu=5.591998 sd=6.663851 w=0.00541521
cut_p05=0.4661 cut_p10=0.4810 cut_p20=0.4926 cut_p50=0.4975 cut_p80=0.5012 cut_p90=0.5033 cut_p95=0.5051 cut_p99=0.5098
