# World 16, the final boss and the ending: what the GPU is full of (#334)

2026-12-26. An investigation; nothing in the port changed. **Work in progress: the pixel counts are not in yet.**

The owner's final-boss run on 0.8.282 drops to 15-20 pictures/s in several stretches of 2-6 s. This note names them.

## Result so far

- **The GPU is full, the thread is not.** In the slow windows every picture is submitted with the one before still
  drawing. The GPU thread's own work is 14.7-17.9 ms a picture, less than in the same rooms at 30 pictures/s.
- **Submit is 51-53 ms a picture, not 27.** The issue divided by recorded frames; two were recorded for each picture
  submitted. 41-44 ms of it is one wait a picture, for a CLUT readback. That wait is the symptom, not the cost.
- **The rooms are 36, 37 and 38, not 33.** The issue's table names the room entered next.

## Costs a picture (0.8.282, console)

| | 36, end | 37, end | 38, end | 36, play | 37, play | 38, play |
|---|---|---|---|---|---|---|
| frames | 49,478-49,596 | 57,625-57,745 | 64,570-64,687 | 47,600-49,118 | 55,000-57,300 | 62,700-64,200 |
| pictures/s | 16.5 | 16.5 | 16.0 | 30.0 | 30.0 | 29.7 |
| GPU thread, CPU ms | 14.7 | 17.4 | 17.9 | 20.5 | 19.6 | 23.4 |
| submitted with the frame before still drawing | 100 % | 100 % | 100 % | 7 % | 2 % | 20 % |
| recording, ms | 6.6 | 8.3 | 9.7 | 5.9 | 5.7 | 7.8 |
| submit, ms | 52.5 | 51.2 | 52.6 | 9.7 | 8.7 | 11.6 |
| of it waiting for the GPU | 44.3 | 41.0 | 43.1 | 0.5 | 0.07 | 1.0 |
| draws | 78 | 101 | 114 | 145 | 110 | 143 |
| triangles | 5,258 | 9,938 | 12,290 | 8,829 | 10,119 | 17,683 |
| effect primitives | 481 | 465 | 470 | 223 | 132 | 190 |
