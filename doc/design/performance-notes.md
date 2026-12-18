# Performance notes

Measurements kept for later decisions. Each says what was measured, on what, and what it
suggests. Numbers from a different machine or build are not comparable.

## Reduced levels: JPEG scaled decode vs full decode and halving (2026-11-07)

### Why it was measured

A JPEG and the JPEG XL repacked from it without loss look the same at 1:1, but not at fit.
The JPEG XL is up to 3 levels brighter and slightly less saturated in detailed mid-shadows,
and its histogram differs. Measured from the screen under Xvfb, JPEG XL minus JPEG:

| Luma | At fit | At 1:1 |
|---|---|---|
| 0-32 | +2.4 | +0.05 |
| 64-96 | +3.0, saturation -0.7 | +0.03 |
| 96-128 | +1.5 | ±0.04 |
| 128-255 | ±0.1 | ±0.1 |

The cause is how each format reaches the level shown at fit:

* JPEG: libjpeg's scaled decode (1/2, 1/4, 1/8) uses only the low frequencies of each block.
  This is roughly a block average of gamma-encoded values, and no full-size image exists.
* Everything else (JPEG XL, PNG, WebP, AVIF, and TIFF below its stored levels): the full image
  is halved repeatedly with 1-3-3-1 weights in linear light (`halve` in `image_ops.cpp`).

Averaging in linear light is the physically right way to shrink: fine dark detail such as
leaves against shadow keeps its share of light. Averaging gamma-encoded values darkens it and
keeps more of its colour. The JPEG path matches what most viewers show; the other path is
more correct. The histogram is taken from a reduced level, so it differs the same way.

### Setup

* Intel Core i5-8350U (4 cores, 8 threads, 2017 laptop), 24 GB RAM, Linux, power profile
  "balanced", so clocks were likely below the 3.6 GHz maximum. The ratios matter more than the
  absolute times.
* RelWithDebInfo build. libjpeg-turbo 3.2.1, libjxl 0.12.
* A 5776x4336 (25 MP) camera JPEG, 13 MB, 4:2:0, and the JPEG XL repacked from it, 10.7 MB.
* Median of 7 runs, the file already in memory.

### Results

| Way to the 1/4 level used at fit | Time |
|---|---|
| Today: 1/8 preview, then the 1/4 level, both scaled by libjpeg | 246 ms (106 + 140) |
| Full decode | 213 ms |
| Halving in linear light, to 1/2 then to 1/4 | 237 ms (190 + 47) |
| Full decode + halving | 450 ms |
| Same, with the 1/8 preview first | 556 ms |
| JPEG XL open + full decode (libjxl on all threads) | 175 ms |

### Observations

* Entropy decoding dominates a JPEG decode: the full decode costs only about 50% more than the
  1/4 scaled one. Decoding at full size is not the expensive part of making JPEG consistent.
* The halving is as slow as the decode. It runs on one thread, converting every sample through
  a table to float and back. The first halving reads 100 MB and writes 25 MB, which takes this
  machine's memory a few milliseconds, so at 190 ms it is limited by computation, not by memory
  bandwidth. It should parallelize well across rows, and narrower arithmetic (16-bit linear
  values) or SIMD would help further. Estimated, not measured: around 50 ms on 8 threads.
* Every non-JPEG format pays for the halving after its decode, so speeding it up helps them all.
* Making JPEG consistent with the others would cost about +310 ms per open with today's
  halving, or perhaps +100-150 ms with a parallel one, plus about 100 MB for the full-size image
  while levels are built.
* Averaging in gamma space for 8-bit images instead would remove the difference at no cost,
  at the price of the less correct, though familiar, result.

### Making the halving faster

In order of effort:

1. Threads. Rows of the target are independent once their four source rows are known, so
   bands of rows can run on the worker queue. Up to 4x on this machine.
2. Integer arithmetic the compiler vectorizes on its own. Decode through a 256-entry table to
   16-bit linear values, sum the 1-3-3-1 weights in 32-bit integers (64 x 65535 fits), and
   encode back through a table only for the output pixels, a quarter of the input. The row
   sums are plain vector additions that GCC, Clang and MSVC vectorize at -O2 without
   intrinsics. Today's loop goes through floats and a table lookup per sample, which does not
   vectorize.
3. Explicit SIMD, only if the above is not enough. x86-64 guarantees SSE2 only, AVX2 needs a
   check at run time, and ARM machines (Apple, Snapdragon laptops) need NEON. Highway
   (Apache 2.0 or BSD-3) covers all of them with dispatch at run time, and libjxl already
   depends on it. xsimd (BSD-3) is an alternative. Hand-written intrinsics per platform are
   the last resort.

libjpeg-turbo and libjxl already use SIMD internally, so the decoders need nothing from us.

### Measuring it properly

* Google Benchmark (Apache 2.0) as an optional `iv_benchmarks` target, built only when
  `find_package(benchmark)` finds it, like the optional formats. Worth adding with the first
  change whose before and after numbers decide something, which is the faster halving. The
  numbers above came from a throwaway program using `std::chrono`.
* Tests make their images in memory, in the test or the fixture's constructor, with flat
  colours and gradients at 64x64, so that a wrong turn or crop shows as a large difference.
  Nothing is generated before the tests and no image files are in the repository.
* Benchmarks need realistic content instead, as detail and noise drive the entropy-coded size,
  and entropy decoding was most of the JPEG time. Start with our own generator of about 30
  lines (value noise over a few octaves plus per-pixel grain, fixed seed), and take FastNoise
  Lite (MIT, one header) only if that looks too unlike photos. Generate a 24 MP image once per
  process, lazily into a static, not per iteration. Accept an optional path to a real photo,
  as synthetic JPEGs compress somewhat differently.

### Where Magic Kernel Sharp runs

* On the GPU: the optional sharp resampling of the view (M), as two shader passes over the
  level chosen for the zoom. It does not build levels.
* On the CPU: `resize`, used for thumbnails and meant for exports. It is not used for levels.
* Levels are made by the 1-3-3-1 halving on the CPU, which is cheaper than MKS and never
  overshoots.

### Why levels are not GPU mipmaps

A mipmap needs the full-size texture on the GPU, which a gigapixel TIFF cannot have. Tiled
levels serve a photo and a gigapixel image the same way, with only the visible tiles uploaded.
The CPU halving also filters better than a hardware 2x2 box filter, and JPEG gets its levels
straight from the scaled decode.

### JPEG XL progressive decoding

VarDCT JPEG XL keeps the DC of every 8x8 block as a 1/8 image (a repacked JPEG keeps exactly
the JPEG's DC there), and an encoder may add further DC layers at 1/64 and 1/512. libjxl's API
hands out only full-size buffers, though: a progressive flush returns the 1/8 data upsampled to
full size. That suits an early blurry preview on a slow load, but not a cheap reduced level the
way libjpeg's scaled decode is. The viewer does not use progressive decoding yet.

### Open decision

Make the levels consistent across formats: speed up the halving first, measure again, then
choose between a full decode for JPEG (correct, slower to open) and halving in gamma space for
8-bit images (familiar, free). Decided after the measurements below: a full decode for JPEG,
keeping libjpeg's scaled decode as the first rough preview.

## Faster halving (2026-11-07)

Done as planned: steps 1 and 2 above, no explicit SIMD.

* 8-bit images go through integers. Each sample becomes 16-bit linear light through a 256-entry
  table, the 1-3-3-1 weights are summed in 32-bit integers, and the average is encoded through a
  table with an entry for each of the 65536 linear values. The other formats keep the float path.
* `halveRows` splits the target rows into bands on up to 8 threads, from 512K output pixels up.
  Bands only read the source, so the result is byte for byte the same as one band at a time,
  which a test checks for every format.
* The finer encoding table makes 8-bit results more accurate, not only faster. Against the same
  halving computed in doubles, on 2.7 million samples of a noisy 25 MP image: the float path
  with its 4096-step table was one level off in 52,490 samples, the integer path in 3,625. 1.6%
  of samples differ from the old output, all by one level. 16-bit and float output is unchanged.

Same machine and image size as above, the first halving of a 25 MP image, median of 7. The
machine warms up during long runs, so the same build measured 23 to 36 ms for 8-bit in one
afternoon; compare within one run.

| Format | Before | Integers, one core | Integers and threads |
|---|---|---|---|
| 8-bit | 192 ms | 99 ms | 23-36 ms |
| 16-bit | 121 ms | 125 ms | 32-51 ms |
| float | 135 ms | | 68-113 ms |

Float now reads 400 MB and writes 100 MB per halving, so it is bound by memory bandwidth.

Explicit SIMD is still not needed. Highway is at hand, as libjxl depends on it, but nothing
measured so far needs it: float is bound by memory, and threads made 8-bit a small part of an
open. It is the step to take if the CPU resize or a multi-stage filter shows up in a profile.

How to judge it on this laptop: it is held back by its power limit and heat once all cores run,
so on all threads a filter measured with AVX and without came out the same, within the noise,
while on one thread AVX clearly won. Compare SIMD on one thread; the threaded time shows only
what a machine with power to spare, or with fewer cores, would gain.

`iv_benchmarks` (Google Benchmark, built only when it is installed) measures these on a
synthetic image of smooth noise over four scales plus grain, generated once per process.
`IV_BENCHMARK_IMAGE=path` adds a real file: its full decode, the full decode with two halvings,
and its 1/4 level as the viewer reads it. A source keeps what it decodes, so each iteration
opens the file again.

### JPEG levels, measured again

A synthetic 25 MP JPEG, 4:2:0, quality 92, 10 MB:

| Way to the 1/4 level | Time |
|---|---|
| Today: libjpeg's scaled decode (open + 1/4) | 149 ms |
| Full decode | 230 ms |
| Full decode + halving twice | 258 ms |

Halving was 237 of the 450 ms that the consistent path cost; it is now about 30-45 ms. A full
decode for JPEG would cost about +110 ms against the 1/4 decode alone, plus about 100 MB while
levels are made. Today the viewer also decodes a 1/8 preview first (about 106 ms on the camera
JPEG above) so that something shows early. Replacing both with the full decode takes about as
long in total but shows nothing until it is done; keeping the preview and then decoding fully
costs about +110 ms before the sharp image at fit. libjpeg decodes on one thread, which is now
most of the time.

## Half floats for deep tiles (2026-12-18)

Tiles of pictures with more than 8 bits become half floats for the texture. QImage's conversion
from RGBA64 took about 9 ms for a 256 × 256 tile, more than the colour transform before it, and
so set how soon full resolution appeared while panning a deep picture. Converting a row at a
time to floats and then with `qFloatToFloat16` takes about 0.15 ms. Measured outside the
program, on a laptop in power-saving mode.

## Tile textures on the linear preview path (2026-12-18)

Each tile that comes into view is converted by a worker before upload, so its cost sets how
soon full resolution appears while panning and zooming. `iv_benchmarks --benchmark_filter=^tile`
measures one 256 × 256 tile on each path, on a laptop in power-saving mode, so only the ratios
mean much.

| Tile | Wide (16-bit, encoded) | Linear, first version | Linear, tables |
| --- | --- | --- | --- |
| 8-bit sRGB | 0.03 µs (no copy) | 11.7 ms | 0.24 ms |
| 16-bit sRGB | 0.5 ms | 13.0 ms | 0.63 ms |
| float sRGB | 0.6–1.0 ms | 10.1 ms | 1.6 ms |
| 8-bit Adobe RGB | 2.0 ms | 63.7 ms | 2.2 ms |
| 16-bit Adobe RGB | 5.8–7.7 ms | 52.3 ms | 2.8 ms |
| float Adobe RGB | 6.4–10.9 ms | 53.5 ms | 2.5 ms |

* The first version took a power per sample and Little CMS's float transform, which computes
  the curves for every sample, where its 8- and 16-bit transforms use tables.
* The fast path samples each profile's curves at 4097 points and multiplies by one matrix
  between the primaries; integers without conversion are looked up in a table per range, kept
  per worker thread. Little CMS's float transform stays as the reference in the tests, which
  agree within 2·10⁻⁴, and for pictures with both a profile and transparency.
* After the worker the tile becomes half floats for the texture. Qt's own conversion takes
  0.47 ms from floats; the wide path converts a row at a time instead (above).

## The guided filter of Clarity and Local tone (2026-12-18)

`iv_benchmarks --benchmark_filter='guided|box'` filters a plane of noise with a radius of 1/40 of
its long edge, on the laptop in power-saving mode.

| Plane | Box mean | Guided filter, first version | Planes reused |
| --- | --- | --- | --- |
| 1500 × 1125 | 7.5 ms | 258 ms | 70 ms |
| 3000 × 2250 | 109 ms | 1085 ms | 320 ms |

* Running sums make the cost the same for any radius. Both passes are split over threads, the
  vertical one by bands of columns, so each thread sums whole rows of its band at once.
* Fresh memory cost more than the sums: two new planes of 1500 × 1125 took 13–24 ms of page faults,
  and the first version made sixteen. The filter now computes its means in place through one
  scratch plane, and a plane guided by itself, as Clarity and Local tone are, skips two of the
  four means.
* It runs once for each input to the edit, in Restore, on the background, on a reduced level
  with a long edge of about 1500; the coefficients are read back for the full size.
* Not needed so far: hand-written SIMD, as the vertical pass vectorises as written, and compute
  shaders, which would need code of their own for each graphics API.

### Clarity and Local tone in Apply

`--benchmark_filter=applyLocal` applies Shadows to a 24 MP 8-bit picture of noise, without and
with Clarity. The laptop was busy, so the times wander; the ratio is what holds.

| Version | Without | With Clarity |
| --- | --- | --- |
| First, the base read on one thread, the base and its log per pixel in doubles | 2.4 s | 10.2 s |
| The base read on threads, the log once per pixel | 2.0 s | 4.9 s |
| Coefficients read once a row, stops and Clarity's bell from tables, floats | 1.8 s | 3.9 s |

* Per pixel, on one thread, reading the base by bilinear interpolation took 45 ns and the gain
  170 ns, mostly logarithms and powers in doubles. Reading the base now costs a multiply and an add.
* What remains is the base itself, about 0.8 s, mostly decoding sRGB for luminance, and a few
  logarithms per pixel. The preview reads the base from a texture and pays none of this.
