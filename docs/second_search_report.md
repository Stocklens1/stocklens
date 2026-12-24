# StockLens training marathon - final report

clock: started 2026-12-23 00:15:47, deadline 2026-12-24 06:28:29, finalized 2026-12-24 06:30:39
candidates tried: 3726
rows: dev 878940, holdout 63386
Selection rule: mean over the yearly walk-forward folds (2005-2024, development stocks only) of (0.5 x top-5% net + 0.5 x top-10% net), minus 0.35 x fold-to-fold spread. Fits use data before each test year with a 10-day gap. The 12 holdout tickers never entered fitting or selection.

## Best candidate
features: spy_ddown252
lambda: 0.003
recency half-life (years): 1.5
score: 1.6243
fold means: top5 +2.484%  top10 +1.461%  top20 +0.923%  win10 68.8%  auc 0.5024  logloss 0.6932  positive folds 20/20

Walk-forward folds (fit on earlier dev data, trade the test year, 0.10% cost, no overlap):
  2005  top5=+1.655%  top10=+1.313%  x=+1.484%  win10=68.8%  auc=0.5142
  2006  top5=+1.534%  top10=+0.245%  x=+0.890%  win10=63.3%  auc=0.5011
  2007  top5=+1.749%  top10=+1.131%  x=+1.440%  win10=63.6%  auc=0.5015
  2008  top5=+7.088%  top10=+2.084%  x=+4.586%  win10=68.1%  auc=0.5003
  2009  top5=+4.097%  top10=+2.240%  x=+3.168%  win10=60.9%  auc=0.5113
  2010  top5=+2.565%  top10=+2.266%  x=+2.415%  win10=83.1%  auc=0.5050
  2011  top5=+3.975%  top10=+3.173%  x=+3.574%  win10=78.2%  auc=0.4983
  2012  top5=+1.444%  top10=+0.521%  x=+0.983%  win10=68.9%  auc=0.5084
  2013  top5=+1.415%  top10=+1.748%  x=+1.582%  win10=77.0%  auc=0.5127
  2014  top5=+2.971%  top10=+1.531%  x=+2.251%  win10=77.2%  auc=0.5082
  2015  top5=+2.307%  top10=+0.236%  x=+1.272%  win10=65.5%  auc=0.5019
  2016  top5=+0.977%  top10=+0.733%  x=+0.855%  win10=61.8%  auc=0.5033
  2017  top5=+0.930%  top10=+0.767%  x=+0.848%  win10=64.5%  auc=0.4915
  2018  top5=+2.076%  top10=+1.183%  x=+1.630%  win10=57.2%  auc=0.5069
  2019  top5=+1.954%  top10=+2.160%  x=+2.057%  win10=78.2%  auc=0.5099
  2020  top5=+4.491%  top10=+1.311%  x=+2.901%  win10=62.1%  auc=0.4988
  2021  top5=+2.418%  top10=+2.516%  x=+2.467%  win10=74.4%  auc=0.5097
  2022  top5=+2.786%  top10=+1.510%  x=+2.148%  win10=72.9%  auc=0.5001
  2023  top5=+1.419%  top10=+1.116%  x=+1.268%  win10=62.9%  auc=0.4710
  2024  top5=+1.831%  top10=+1.434%  x=+1.633%  win10=67.8%  auc=0.4944

## Development time test (model fit on dev TRAIN+VALID data; ranges below)
VALID range: 2016-01-04..2018-12-31
VALID slices
  top 5%         n=    0  win=  0.0%  median= +0.00%  mean= +0.00%  ex5= +0.00%  beatSPY=  0.0%
  top 10%        n=    0  win=  0.0%  median= +0.00%  mean= +0.00%  ex5= +0.00%  beatSPY=  0.0%
  top 20%        n= 1571  win= 63.9%  median= +1.35%  mean= +1.35%  ex5= +0.31%  beatSPY= 53.5%
  middle         n=73556  win= 55.6%  median= +0.36%  mean= +0.28%  ex5= +0.09%  beatSPY= 51.1%
  bottom 20%     n=15579  win= 55.3%  median= +0.28%  mean= +0.29%  ex5= +0.11%  beatSPY= 51.6%
  bottom 10%     n=    0  win=  0.0%  median= +0.00%  mean= +0.00%  ex5= +0.00%  beatSPY=  0.0%
  bottom 5%      n=16848  win= 56.9%  median= +0.38%  mean= +0.41%  ex5= +0.12%  beatSPY= 51.9%
Trading VALID:
  all days raw   n=107554  win= 55.9%  median= +0.36%  mean= +0.32%  ex5= +0.10%  beatSPY= 51.3%
  long top 20%     trades= 427  win= 65.3%  avg= +1.58%  median= +3.82%  tickers+ 115/143
  long top 10%     trades=   0  win=  0.0%  avg= +0.00%  median= +0.00%  tickers+ 0/0
  long top 5%      trades=   0  win=  0.0%  avg= +0.00%  median= +0.00%  tickers+ 0/0
  short bottom 10% trades=6141  win= 40.0%  avg= -0.61%  median= -0.52%  tickers+ 5/143
  short bottom 5%  trades=6141  win= 40.0%  avg= -0.61%  median= -0.52%  tickers+ 5/143
  random-entry luck p: top10 1.000, top5 1.000
DEV TEST range: 2019-01-02..2026-12-15
DEV TEST slices
  top 5%         n=  715  win= 74.8%  median= +9.33%  mean= +9.38%  ex5= +2.52%  beatSPY= 55.1%
  top 10%        n= 5223  win= 71.6%  median= +2.88%  mean= +3.01%  ex5= +0.30%  beatSPY= 52.2%
  top 20%        n=30902  win= 55.0%  median= +0.50%  mean= +0.29%  ex5= +0.05%  beatSPY= 51.3%
  middle         n=185108  win= 55.0%  median= +0.41%  mean= +0.36%  ex5= +0.02%  beatSPY= 49.1%
  bottom 20%     n=23027  win= 52.5%  median= +0.18%  mean= +0.20%  ex5= +0.14%  beatSPY= 49.9%
  bottom 10%     n=    0  win=  0.0%  median= +0.00%  mean= +0.00%  ex5= +0.00%  beatSPY=  0.0%
  bottom 5%      n=46635  win= 52.2%  median= +0.16%  mean= +0.12%  ex5= +0.04%  beatSPY= 49.5%
Trading DEV TEST:
  all days raw   n=291610  win= 54.7%  median= +0.38%  mean= +0.37%  ex5= +0.05%  beatSPY= 49.5%
  long top 20%     trades=8154  win= 55.5%  avg= +0.69%  median= +0.61%  tickers+ 136/147
  long top 10%     trades=1596  win= 61.8%  avg= +2.35%  median= +1.64%  tickers+ 144/146
  long top 5%      trades= 286  win= 60.1%  avg= +6.61%  median= +6.43%  tickers+ 137/143
  short bottom 10% trades=16617  win= 45.8%  avg= -0.30%  median= -0.28%  tickers+ 15/147
  short bottom 5%  trades=16617  win= 45.8%  avg= -0.30%  median= -0.28%  tickers+ 15/147
  random-entry luck p: top10 0.003, top5 0.003
Top 5% long trades by year - DEV TEST:
  2020  trades=286  win= 60.1%  avg net= +6.61%

## Final holdout (12 unseen tickers; model refit on ALL dev data, scored once)
Holdout range: 2001-01-12..2026-12-15
HOLD-OUT slices (all years)
  top 5%         n= 8756  win= 51.5%  median= +0.13%  mean= +0.09%  ex5= +0.02%  beatSPY= 49.7%
  top 10%        n=    0  win=  0.0%  median= +0.00%  mean= +0.00%  ex5= +0.00%  beatSPY=  0.0%
  top 20%        n= 4483  win= 53.2%  median= +0.25%  mean= +0.17%  ex5= +0.06%  beatSPY= 50.1%
  middle         n=38939  win= 55.0%  median= +0.46%  mean= +0.41%  ex5= +0.16%  beatSPY= 51.1%
  bottom 20%     n= 5944  win= 54.6%  median= +0.62%  mean= +0.81%  ex5= +0.56%  beatSPY= 53.1%
  bottom 10%     n= 2642  win= 55.4%  median= +0.75%  mean= +0.56%  ex5= +0.49%  beatSPY= 54.4%
  bottom 5%      n= 2622  win= 52.6%  median= +0.55%  mean= +0.87%  ex5= +0.26%  beatSPY= 50.6%
Trading HOLD-OUT (all years):
  all days raw   n=63386  win= 54.3%  median= +0.39%  mean= +0.41%  ex5= +0.19%  beatSPY= 51.2%
  long top 20%     trades=3873  win= 50.9%  avg= +0.08%  median= +0.09%  tickers+ 7/12
  long top 10%     trades=3186  win= 49.8%  avg= +0.02%  median= -0.02%  tickers+ 7/12
  long top 5%      trades=3186  win= 49.8%  avg= +0.02%  median= -0.02%  tickers+ 7/12
  short bottom 10% trades=1186  win= 45.0%  avg= -0.89%  median= -0.98%  tickers+ 0/12
  short bottom 5%  trades= 614  win= 46.9%  avg= -1.07%  median= -0.59%  tickers+ 0/12
  random-entry luck p: top10 0.731, top5 0.731
HOLD-OUT recent range (2025 onward): 2025-01-02..2026-12-15
HOLD-OUT slices (recent)
  top 5%         n=  864  win= 45.8%  median= -0.36%  mean= -0.60%  ex5= -0.50%  beatSPY= 47.1%
  top 10%        n=    0  win=  0.0%  median= +0.00%  mean= +0.00%  ex5= +0.00%  beatSPY=  0.0%
  top 20%        n=  372  win= 45.7%  median= -0.65%  mean= -0.64%  ex5= -0.39%  beatSPY= 48.1%
  middle         n= 4464  win= 51.1%  median= +0.11%  mean= +0.19%  ex5= -0.05%  beatSPY= 47.1%
  bottom 20%     n=  168  win= 65.5%  median= +2.47%  mean= +3.07%  ex5= +0.12%  beatSPY= 50.6%
  bottom 10%     n=   12  win=100.0%  median=+10.10%  mean= +9.64%  ex5= +1.36%  beatSPY= 58.3%
  bottom 5%      n=    0  win=  0.0%  median= +0.00%  mean= +0.00%  ex5= +0.00%  beatSPY=  0.0%
Trading HOLD-OUT (recent):
  all days raw   n= 5880  win= 50.5%  median= +0.05%  mean= +0.12%  ex5= -0.13%  beatSPY= 47.3%
  long top 20%     trades= 360  win= 42.5%  avg= -0.67%  median= -0.81%  tickers+ 4/12
  long top 10%     trades= 324  win= 43.5%  avg= -0.75%  median= -0.71%  tickers+ 4/12
  long top 5%      trades= 324  win= 43.5%  avg= -0.75%  median= -0.71%  tickers+ 4/12
  short bottom 10% trades=  12  win=  0.0%  avg= -9.74%  median=-10.20%  tickers+ 0/12
  short bottom 5%  trades=   0  win=  0.0%  avg= +0.00%  median= +0.00%  tickers+ 0/0
  random-entry luck p: top10 0.917, top5 0.917
Top 5% long trades by year - HOLD-OUT:
  2003  trades= 60  win= 50.0%  avg net= +0.04%
  2004  trades= 72  win= 48.6%  avg net= -0.37%
  2005  trades= 54  win= 40.7%  avg net= -0.26%
  2006  trades=134  win= 41.0%  avg net= -0.15%
  2007  trades= 93  win= 50.5%  avg net= -0.51%
  2009  trades= 48  win= 54.2%  avg net= +0.26%
  2010  trades=109  win= 56.0%  avg net= +0.50%
  2011  trades= 69  win= 50.7%  avg net= +0.93%
  2012  trades=100  win= 44.0%  avg net= -0.63%
  2013  trades=277  win= 44.8%  avg net= +0.40%
  2014  trades=209  win= 49.3%  avg net= -0.11%
  2015  trades= 77  win= 36.4%  avg net= -0.85%
  2016  trades=132  win= 54.5%  avg net= +0.46%
  2017  trades=288  win= 51.7%  avg net= +0.19%
  2018  trades= 96  win= 71.9%  avg net= +1.76%
  2019  trades=168  win= 56.0%  avg net= +0.38%
  2020  trades=168  win= 62.5%  avg net= +0.78%
  2021  trades=312  win= 51.0%  avg net= -0.01%
  2022  trades= 12  win=  0.0%  avg net= -8.29%
  2023  trades=120  win= 55.0%  avg net= +0.39%
  2024  trades=264  win= 45.8%  avg net= -0.41%
  2025  trades=192  win= 42.2%  avg net= -0.97%
  2026  trades=132  win= 45.5%  avg net= -0.43%

## Deploy model (refit on all dev rows)
rows=878940  lambda=0.003  halflife=1.5  bias=-0.02759232
  term spy_ddown252 mu=-5.999661 sd=8.656369 w=0.02136604
cut_p05=0.4820 cut_p10=0.4854 cut_p20=0.4902 cut_p50=0.4955 cut_p80=0.4967 cut_p90=0.4968 cut_p95=0.4968 cut_p99=0.4968
