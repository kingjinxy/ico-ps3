# The cutscenes, one after the other

`SCENES=1 TIMED=1 SECONDS_MAX=14400 STATE=1 PART=80 WORK=99999999 ps3/tests/console.sh` builds the game so that it plays its cutscenes by
itself in the story's order and logs each frame (`ps3/tests/scenes.c`: how); `ps3/tests/scenes.py LOG` makes the table below. SCENES=N starts
with the Nth. Rooms are not as a player leaves them, so it is for times and crashes, not for looks. Not in it: the pipe in room 32 (Ico must hang on it).

## With the drawing list on its own thread, 2026-12-28 and 29, 512x448

Scenes 1 to 107 in one run, which froze at 108 (a fault of the new thread, fixed since), and 107 to 119 with the fix. The same 142 parts (a scene in a room), 72,300 frames:

| | before | with the thread |
|---|---|---|
| Frames each second | 23.8 | 29.3 |
| Late frames | 25.8% | 2.2% |
| Parts with 29 or more | 66 | 128 |
| 25 to 29; 20 to 25; under 20 | 23; 18; 35 | 11; 1; 2 |
| Median ms: the game's part, the list, the RSX | 27.6*, 11.2, 16.6 | 20.2, 14.6, 19.1 |

\* with the list in it, as the game waited for that.

Still under 27 FPS: scene 5 in room 4 (14.9), scene 4 in room 4 (23.0), scene 118 in room 47 (25.5, 21% late), scene 52 in room 19 (25.9); scenes 1 and 2 in room 3 (26.1) and
119 in room 63 (3 frames) mostly for loading. The staff roll's last part went from 15.5 to 29.6. Of the late frames most still have over 33.4 ms in the game's own part, then the RSX.
Scenes 13, 16 and 17 (room 8) did not begin: the test's fault (the switch's message came before the room listened), fixed on 2026-12-29.

## As fast as the PS3 can, 2026-12-29

All 119 scenes in one run without waiting for the clock or the TV (`SCENES=1` without `TIMED`), with the faster shadow edges, lightning and mist, 512x448: 25 minutes of scenes, 72,844 frames, no freeze.

| | |
|---|---|
| Frames each second, on average | 48.7 |
| A frame: median, 95%, 99% | 20.0, 28.9, 34.0 ms |
| Frames within 33.4 ms (30 FPS); within 16.7 ms (60) | 98.8%; 26% |
| Median ms: the game's part, the list, the RSX | 17.4, 13.0, 17.9 |
| Parts (a scene in a room) with 60 or more; 50 to 60; 40 to 50; 30 to 40; under 30 | 15; 50; 58; 20; 0 |
| The largest part of the frames over 16.7 ms | RSX 61%, the game 37%, the list 2% |

- Least to spare: scene 5 in room 4 (32.2 FPS), 26 and 25 in room 10 (32.7, 34.2), 66 in room 22 (35.4), 37 in room 16 (35.7), 77 in room 26 (35.9). Most: scenes 1 to 3 in rooms 40 and 3 (66 to 73).
- The 849 frames over 33.4 ms: most in rooms 4 (139), 31 (128), 47 (77), 56 (71), 62 (57), 19 (42).
- The RSX's time also holds its waiting for commands that the list's thread still makes. In 85% of the frames where it is the largest it is more than 2 ms above the list's own time, so there it is the slow part itself;
  of the 483 such frames over 33.4 ms only in 303. In room 31's slow stretch the list's thread is the slow part (about 36 of 40 ms), not the RSX.
- The game's part is a little too high: in such runs it mixes the sound itself, else the sound's own thread does (17.4 ms here, 15.5 in the run at 30 FPS). The list's own time here leaves out waiting for the RSX.
- At a real 60 FPS the game counts in smaller steps; what that costs is not measured.

The same again with a faster search for textures (`docs/walkthrough.md`, room 31), 72,839 frames, no freeze:

| | before | now |
|---|---|---|
| Frames each second, on average | 48.7 | 52.6 |
| A frame: median, 95%, 99% | 20.0, 28.9, 34.0 ms | 18.7, 26.3, 30.2 ms |
| Frames within 33.4 ms; within 16.7 ms | 98.8%; 26% | 99.5%; 35% |
| Median ms: the game's part, the list, the RSX | 17.4, 13.0, 17.9 | 16.7, 11.2, 16.4 |
| Parts with 60 or more; 50 to 60; 40 to 50; 30 to 40; under 30 | 15; 50; 58; 20; 0 | 27; 58; 51; 7; 0 |

- Room 31's slow stretch: 23 ms a frame instead of 40; none of the scene's frames is over 33.4 ms (128 before).
- Least to spare now: scene 5 in room 4 (34.9 FPS), 26 in room 10 (36.5), 66 in room 22 (37.4). Of the 385 frames over 33.4 ms: rooms 4 (64), 62 (51), 37 (24).

And once more with the shadow volumes' corners in main memory (`docs/walkthrough.md`, room 4 again), 72,844 frames, no freeze:

| | first run | texture search | shadow corners |
|---|---|---|---|
| Frames each second, on average | 48.7 | 52.6 | 57.9 |
| A frame: median, 95%, 99% | 20.0, 28.9, 34.0 ms | 18.7, 26.3, 30.2 ms | 17.1, 23.0, 26.6 ms |
| Frames over 33.4 ms | 849 | 385 | 321 |
| Frames within 16.7 ms | 26% | 35% | 47% |
| Median ms: the game's part, the list, the RSX | 17.4, 13.0, 17.9 | 16.7, 11.2, 16.4 | 16.4, 8.5, 13.8 |
| Parts with 60 or more; 50 to 60; 40 to 50; 30 to 40 | 15; 50; 58; 20 | 27; 58; 51; 7 | 49; 59; 34; 1 |

- **The game's own part is now the largest** in 77% of the frames over 16.7 ms, the RSX in 23%. Within 16.7 ms by themselves: the game's part in 53% of all frames, the RSX in 74%, the list in 98%.
  The game's part holds the mixing of the sound in these runs (above), so in play it is smaller.
- Least to spare: scene 5 in room 4 (39.1 FPS), 66 in room 22 (40.8), 37 in room 16 (43.3), 25 in room 10 (44.1).
- Of the 321 frames over 33.4 ms: the game's part 249, the RSX 3, the list 3; in 66 none of them explains it. 54 are among the first five of a scene in a room. Rooms 11 (32), 62 (18), 4, 37 (13).

## With faster shadow edges, 2026-12-29

All 119 scenes in one run (54 minutes), none left out, no freeze; sound 1 block of 606,494 too late. The same 142 parts as above (the others are scenes 13, 16 and 17):

| | before | now |
|---|---|---|
| Frames each second | 29.3 | 29.6 |
| Late frames | 2.2% | 1.3% |
| Parts with 29 or more | 128 | 133 |
| 25 to 29; 20 to 25; under 20 | 11; 1; 2 | 8; 0; 1 |
| Median ms: the game's part, the list, the RSX | 20.2, 14.6, 19.1 | 15.5, 14.5, 18.9 |

Of the 967 late frames 479 have over 32.5 ms in the game's part, 318 more on the RSX. The parts under 29 FPS now:

- Loading only: scene 119 in room 63 (4 frames), scenes 1 and 2 in room 3 (26.2; two pauses of a second), scene 118 in room 49 (28.0; one pause of a second).
- The RSX: scene 52 in room 19 (26.1, 23% late), scene 99 in room 31 (27.6, 17%; 28.1 before), scene 5 in room 4 (28.8, 7%; 14.9 before).
  Later that day, with a faster search in the mist: scene 52 has 16 late frames instead of 60 (a run of that scene alone).
- The game's own part: scene 118 in room 47 (27.0, 11% late; 25.5 and 21% before), in some stretches only.
  Later that day, with faster lightning: 29.4 in its first visit (26.1 there in this run), 3% late instead of 15%.
- Scene 118 in room 52 (28.8, 1% late).

The tables above and below are from before.

## Beside the PS2 game in PCSX2, 2026-12-29

`tools/ps2_record/scenes.py NAME`: all 119 scenes begin and end, in 20 minutes. The 141 parts that both logs have:

| | PS2 game in PCSX2 | PS3 |
|---|---|---|
| Frames each second | 30.0 in every part, none late | 29.35 |
| Median ms: the game's work (PS3: without the list) | 9.5* | 20.5 |

\* without waiting for memory, which PCSX2 leaves out: a real PS2 needs more, and may be late where this is not. The PS3 takes 2.2 times as long (median of the parts).
The most work on the PS2: scene 20 in room 9 (15.7 ms; PS3 29.7), scene 18 in room 9 (15.1; 28.1), scene 5 in room 4 (14.9; 37.8). Scene 4 in room 4: 11.7; 28.7. Scene 118 in room 47: 7.2; 19.9.
The parts' lengths differ by the loading at their start. Two differed more, both by how the test begins them, not by the port:
- Scene 5 (342 frames, PS3 217): on the PS3 the switch's message came while Ico still arrived, which cut off his movement of 160 frames. Now it is sent after 300 frames: 334 (RPCS3).
- Scene 38 (202, PS3 365): Ico was in another movement when it began. In a run that began at scene 35 he was not: 194.

## Before that, on the PS3, 2026-12-28, 512x448, 30 FPS wanted

- 74,966 frames in 52 minutes, 23.9 a second; 25% late. 97% of the late frames had over 33.4 ms of PPU work, 2% over 33.4 ms of the RSX's.
- Median of the late frames: PPU 38.5 ms, of which 16.5 ms turning the game's list into the RSX's commands (gs.c) and 21 ms the rest; RSX 22.8 ms.
- A late frame takes 67 ms, not 50: the game's scheduler looks for a finished frame at every second screen only (main.c). So a little too much
  work halves the speed, and a little less work brings it back: with 5 ms less, 14% would be late instead of 25%; 8 ms, 5%; 10 ms, 3%.
- The sound goes on at its own speed, so in a slow scene it ends early. The mixer took 0.65 of each 5.33 ms and was late once.
- Scenes 13 and 17 (room 8's door and curtain) did not begin on the PS3; both did in RPCS3. Not looked into.

```
scene  room object  frames  seconds    FPS  late   PPU 50%  95%   RSX 50%  95%
    1    41      0    1289     44.0   29.3    2%      27.7 29.0      19.5 22.2
    1    42      0    1532     67.8   22.6   32%      32.3 37.1      19.7 23.6
    1    43      0    1150     69.3   16.6   81%      40.1 42.8      22.7 25.2
    1    45      0    3435    145.8   23.6   27%      24.4 41.7      12.8 23.9
    1    40      0    1808     60.8   29.7    1%      18.1 26.7      11.3 17.0
    1     3      0     418     15.9   26.4    1%      16.5 18.1      11.6 13.4
    2    40      0    1772     59.2   29.9    0%      18.2 25.9      11.3 17.0
    2     3      0     418     15.8   26.5    1%      16.6 18.0      11.7 13.5
    3     3    116     355     11.8   30.0    0%      16.6 17.2      11.7 13.1
    4     4    153     716     36.2   19.8   52%      33.6 48.9      18.0 31.8
    5     4    164     217     14.5   14.9  100%      49.6 52.5      27.5 29.2
    6     4    156    2221    115.1   19.3   55%      33.8 41.0      20.6 25.1
    7     4    158     162      5.4   29.8    1%      30.8 31.9      15.7 16.2
    8     4    161     365     21.4   17.0   76%      41.3 42.8      22.8 24.2
    9     6    261     169      5.7   29.6    2%      29.2 30.5      14.5 16.0
   10     6    249     171      5.7   29.8    1%      22.1 29.0      10.8 17.3
   11     7    293     426     14.3   29.8    1%      22.7 30.9      14.6 19.0
   12     7    294     250      8.4   29.9    1%      24.5 26.6      14.9 19.2
   13     8    379  did not begin
   14     8    333     151      5.5   27.7    9%      30.5 33.8      12.9 14.2
   15     8    340     135      9.0   15.0  100%      35.8 37.5      15.4 17.3
   16     8    370     281     10.4   27.1   11%      28.1 35.0      13.4 16.7
   17     8    371  did not begin
   18     9    458     754     45.3   16.6   80%      39.1 41.6      17.9 20.9
   19     9    459     407     26.1   15.6   92%      37.8 40.3      18.3 20.8
   20     9    406     330     17.7   18.7   61%      39.2 44.6      18.9 20.0
   21     9    464     249     11.6   21.4   40%      33.1 35.5      14.4 15.3
   22    10    526     304     15.5   19.6   53%      33.7 38.3      20.6 21.6
   23    10    535     358     12.0   29.8    1%      27.1 28.5      14.6 15.9
   24    10    528     164      5.5   29.8    1%      29.4 30.3      16.2 17.8
   25    10    533     295     18.6   15.9   88%      44.1 46.0      26.3 27.6
   26    10    534     295     18.7   15.8   90%      44.4 46.3      26.9 28.1
   27    10    527     195     11.5   16.9   77%      36.2 39.4      20.0 22.2
   28    11    597    3669    159.4   23.0   30%      29.9 38.8      14.2 18.1
   29    11    555     392     13.2   29.8    1%      25.0 26.9      12.8 14.5
   30    13    775     150      5.0   29.8    1%      21.4 25.7      15.9 18.9
   31    13    779     105      3.5   29.7    2%      22.5 23.1      16.3 17.3
   32    14    825     259      8.8   29.5    3%      31.7 32.8      15.4 16.7
   33    14    842     165      5.6   29.6    2%      23.3 28.1       9.3 12.4
   34    14    824     195      9.8   19.9   50%      33.4 35.7      15.1 16.5
   35    15    951     244      8.7   27.9    7%      31.7 33.3      16.9 19.3
   36    15    949     194     12.8   15.1   98%      35.8 37.8      17.2 17.8
   37    16    897     360     23.3   15.4   94%      38.2 43.7      23.7 26.4
   38    16    887     366     17.0   21.5   39%      31.5 36.5      21.3 23.5
   39    17   1017     287     12.7   22.6   32%      28.3 38.8      21.0 27.7
   40    17    999     270     14.0   19.3   56%      35.1 37.9      22.1 24.1
   41    17   1012     350     17.6   19.9   51%      33.6 42.0      21.9 28.5
   42    17   1013     212     11.4   18.6   62%      34.3 37.0      23.1 25.8
   43    17   1015     244     11.0   22.2   35%      33.0 35.4      22.2 25.0
   44    18   1076     284     11.2   25.3   19%      32.0 34.3      22.1 24.2
   45    18   1062     301     15.3   19.6   53%      33.7 40.8      22.4 24.5
   46    19   1167     452     18.6   24.3   23%      29.7 39.7      19.1 25.8
   47    19   1128     120      4.0   29.9    1%      24.9 26.5      16.0 16.8
   48    19   1127     196      6.6   29.7    2%      28.0 30.4      17.8 19.5
   49    19   1131     214      7.2   29.6    2%      29.8 32.0      19.6 20.3
   50    19   1129     227      8.2   27.6   10%      32.4 33.9      21.6 22.6
   50    21   1129     325     11.0   29.5    2%      20.7 31.6      12.2 19.1
   50    50   1129     784     26.3   29.8    1%      19.1 26.4      17.5 20.5
   51    19   1130     335     11.3   29.8    1%      25.9 27.7      16.1 17.6
   52    19   1153     271     14.4   18.9   58%      35.3 56.0      24.4 51.8
   53    19   1161     135      6.7   20.1   51%      33.4 36.3      27.9 34.7
   54    20   1210     501     22.8   22.0   36%      31.2 40.7      20.1 24.6
   55    20   1243     196      6.6   29.8    1%      25.0 26.5      16.2 16.9
   56    20   1213     214      7.2   29.8    1%      30.3 32.1      19.3 21.0
   57    20   1214     214      7.2   29.8    1%      26.0 29.3      16.7 18.7
   58    20   1230     335     19.8   16.9   78%      36.0 37.4      23.3 24.6
   59    20   1231     235      7.9   29.7    2%      27.2 28.2      18.0 19.1
   60    20   1227     211     10.9   19.4   55%      35.6 40.7      22.4 26.6
   61    20   1228     211     11.5   18.4   63%      39.1 42.7      25.4 31.5
   62    21   1294     240      8.0   29.9    0%      29.5 31.6      15.6 19.1
   63    21   1303     268     10.7   25.1   19%      26.3 38.3      13.6 22.1
   63    50   1303      25      0.8   29.4   20%      10.0 48.1       1.3  1.3
   64    22   1718      94      6.2   15.2   98%      37.3 38.6      23.9 25.1
   65    22   1720     250      8.3   30.0    0%      28.7 30.2      18.5 19.6
   66    22   1729     195     10.7   18.2   66%      34.1 36.3      26.6 30.6
   67    23   1795     379     13.9   27.2   10%      27.0 37.6      16.4 26.0
   68    23   1799     180      9.1   19.7   53%      35.5 38.0      22.1 24.4
   69    23   1791     446     15.9   28.0    7%      23.9 36.2      15.1 22.7
   70    23   1814     151      5.1   29.9    1%      24.3 25.2      16.7 18.1
   71    23   1816     303     12.3   24.7   21%      24.8 36.7      14.8 23.6
   72    23   1824     232     10.7   21.7   39%      31.6 43.1      20.0 28.5
   73    26   1645     123      4.2   29.5    2%      27.9 32.2      19.8 21.3
   74    26   1649     135      4.5   29.7    1%      25.9 30.8      19.7 21.2
   75    26   1651     596     25.1   23.8   26%      27.3 35.9      22.5 26.7
   76    26   1650     135      4.5   30.0    0%      22.9 31.2      14.8 21.6
   77    26   1643     195     11.0   17.7   69%      36.5 39.1      24.8 29.5
   78    27   1359     284     12.2   23.3   29%      32.1 34.9      22.1 24.7
   79    28   1412      75      2.5   29.7    1%      24.6 25.7      14.7 16.1
   80    28   1413      75      2.5   29.7    1%      23.0 25.2      13.5 16.0
   81    28   1411     195      6.5   29.8    1%      28.8 31.4      17.8 19.1
   82    28   1435     214      7.2   29.8    1%      30.3 32.5      18.8 19.8
   83    28   1416     217     11.1   19.6   53%      33.8 35.9      21.4 22.8
   84    28   1417     335     11.2   29.8    1%      29.5 30.9      18.6 19.2
   85    28   1445     152      5.1   30.0    0%      28.3 29.8      17.3 18.8
   86    29   1505     501     20.2   24.8   21%      29.7 39.5      18.9 22.9
   87    29   1524     196      6.6   29.9    1%      23.2 24.6      14.3 14.9
   88    29   1503     210     10.8   19.5   54%      35.6 39.3      22.1 25.3
   89    29   1504     210     11.5   18.2   65%      36.9 39.0      23.0 24.7
   90    29   1509     214      7.2   29.8    1%      28.3 29.5      17.5 18.7
   91    29   1510     214      7.2   29.8    1%      25.4 29.2      15.6 17.6
   92    29   1508     235      7.9   29.6    2%      29.0 30.4      16.4 17.3
   93    29   1515     152      5.1   30.0    1%      26.7 28.2      16.2 17.3
   94    30   1573     240      9.9   24.2   25%      31.9 34.9      17.1 19.8
   95    30   1577     152      5.1   29.8    1%      27.2 29.0      13.3 15.8
   96    30   1564     322     12.9   25.0   21%      27.1 40.4      14.6 24.0
   96    51   1564     788     26.4   29.8    1%      17.9 25.8      16.1 19.1
   97    12    689    1031     34.7   29.7    1%      23.6 31.2      17.0 20.9
   98    12    704     750     25.4   29.5    2%      25.9 31.5      18.3 21.8
   99    31   1856     769     30.3   25.4   18%      22.3 50.0      12.0 37.0
  100    32   1992     329     11.9   27.7    8%      26.6 33.9      20.7 28.6
  101    32   1981     252      8.5   29.7    1%      21.7 25.1      15.8 19.5
  102    32   1986     150      5.1   29.6    3%      21.3 22.6      15.7 16.8
  103    32   1989     301     10.2   29.4    3%      27.3 29.6      23.4 27.7
  104    25   2042     571     19.9   28.8    4%      26.3 33.1      18.4 23.4
  105    25   2043     165      6.1   26.9   12%      32.4 34.1      23.0 25.2
  106    35   2099     330     11.0   30.0    0%      19.4 27.1      12.4 18.0
  107    35   2101     235      7.9   29.9    0%      17.2 22.1       9.8 13.5
  108    34   2083     186      6.2   29.9    1%      23.5 25.9      17.9 18.7
  109    34   2079     383     13.0   29.4    3%      18.6 32.1      13.4 23.2
  109    46   2079     323     11.0   29.3    4%      26.0 28.9      11.6 13.9
  110    34   2081     445     15.6   28.6    5%      30.9 33.3      21.8 23.7
  111    46   2499     233      8.5   27.5    9%      25.9 34.0      11.3 17.1
  112    46   2503     485     17.3   28.1    7%      25.0 36.1      10.7 25.0
  113    46   2488     244      8.3   29.5    2%      25.6 32.6      10.6 16.0
  114    46   2489     185     11.7   15.8   90%      34.4 35.6      17.9 18.8
  115    46   2483     264      8.8   30.0    0%      25.4 26.2      10.9 11.8
  116    37   2169     351     11.7   29.9    0%      24.6 30.4      13.4 16.0
  117    37   2171    2414     86.8   27.8    8%      27.3 34.4      14.6 19.4
  118    37   2190    1450     48.5   29.9    0%      24.7 29.3      15.0 19.2
  118    47   2190    2089    100.5   20.8   44%      29.5 52.4      11.8 27.4
  118    54   2190    1288     43.5   29.6    1%      22.1 27.3      11.1 15.3
  118    48   2190     363     12.6   28.9    2%      29.1 32.2      17.1 20.9
  118    53   2190     717     24.4   29.4    1%      22.9 26.4      18.2 20.9
  118    52   2190     385     13.4   28.8    1%      22.8 24.0      16.2 17.9
  118    44   2190     402     14.7   27.4    9%      31.0 34.1      17.3 22.3
  118    36   2190    1489     56.7   26.3   14%      25.2 41.8      15.4 24.3
  118    55   2190     713     33.1   21.5   40%      31.2 38.6      20.1 23.6
  118    49   2190     467     16.6   28.1    1%      16.3 23.1      10.0 27.2
  118    56   2190     860     43.6   19.7   52%      35.2 44.4      20.6 28.9
  118    60   2190    1202     40.1   30.0    0%      19.0 22.0      13.8 17.2
  118    61   2190    1824     61.0   29.9    0%      28.3 31.7      15.8 19.0
  118    62   2190    3963    255.8   15.5   93%      38.7 41.5      23.2 25.1
  118    39   2190    1378     46.2   29.8    0%      23.3 27.6      11.4 14.9
  119    39   2275     624     21.0   29.7    1%      19.4 20.8      11.2 11.9
  119    63   2275       4      0.5    7.9   25%      33.6 38.3       1.3  1.3
```
