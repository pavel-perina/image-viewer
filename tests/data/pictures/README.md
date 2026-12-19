# Test pictures

Pictures for looking at, and for tests that need more than a few made-up pixels. Keep them few
and small, and say here what each shows. Nothing from a camera goes in without its author's
consent and with its metadata removed.

## spheres.jxl

Coloured balls over a chessboard, rendered by `tools/render_spheres.py`. Floats in linear
Display P3, lossy JPEG XL (`cjxl -d 1`), with light far past white. Any sRGB monitor will do.

**Auto Contrast must be off**, as it is by itself for float colours with a profile, unless it was
left on. It stretches the range to the brightest light, so the scene looks dark and its colours
are not managed.

What to look at:

* **The white lamp, front right.** At Exposure 0 it is plain white. Lower Exposure to -2: rings
  must appear on it, from 1.2 to 4 times white. An even gray means the preview cut the light off
  before Exposure saw it.
* **The red ball, around its highlight.** That red is brighter than sRGB can show, so its rings
  almost vanish there. At Exposure -2 they must run evenly to the highlight.
* **The green ball.** It must stay the same green while Exposure moves, not turn bluish. If it
  does, the preview fits colours to the screen's range rather than to the picture's.
* **Apply.** Nothing may jump when the preview gives way to the result.
