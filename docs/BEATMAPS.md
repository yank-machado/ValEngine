# Beatmaps

The rhythm mode lists every `.beatmap` file in `beatmaps/` and its subfolders. To share a song, copy its folder with the video
inside; the editor has a button that brings the video there.

It is a UTF-8 text file:

```
VALBEAT1
title My song
video My song.mp4
approach 900
size 0.085
perfect 80
late 250
bpm 120
first_beat 0
division 2
start 12.5
end 95
tap 2.0 0.30 0.35
hold 6.5 0.50 0.50 1000
```

- `video`: a file beside the beatmap or a full path on a drive. A network address (`\\server\...`) is not opened, since a beatmap may come
  from anybody: the file of that name beside the beatmap is used instead.
- `approach`, `perfect`, `late`: milliseconds to prepare, around the timing for a perfect, and after the timing before a miss.
- `size`: radius of the orbs, compared to the height of the video.
- `bpm`, `first_beat`, `division`: beat grid of the editor.
- `start`, `end`: the part of the video that is played, in seconds. Without them, all of it. Orbs outside are kept but not played.
- `tap`: second of the video, then position from the top left corner, 0 to 1. `hold` has the duration in milliseconds at the end.

A new beatmap comes with orbs already placed from the sound of the video (`src/game/rhythm/auto_map.cpp`): taps on the beats and
holds on long notes. In the editor, Alt with the mouse wheel moves through the song.

Only the first line, `video` and the orbs are needed.
