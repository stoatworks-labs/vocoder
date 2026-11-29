# vocoder

A channel vocoder with the picture as the carrier, as an FFGL **effect**
(`VC01`) for Resolume Arena/Avenue. The frame is split into a Laplacian pyramid
— eight octave bands of spatial frequency plus a residual — each band is
multiplied by a gain, and the bands are summed back. C++/GLSL, CMake MODULE →
universal `.bundle` (macOS) + Windows `.dll`.

Read `AGENTS.md` before changing the pyramid, the reconstruction recursion or
the audio analysis.

## Commands (CMake)
- Configure: `cmake -B build -DCMAKE_BUILD_TYPE=Release`
- Fast dev build: add `-DCMAKE_OSX_ARCHITECTURES=arm64`
- Universal (what ships): `cmake -B build-universal -DCMAKE_BUILD_TYPE=Release`
- Build: `cmake --build build`
- Install to Resolume: `cmake --install build`
  (**not** from an agent session — it writes into Arena's Extra Effects)
- Render a frame offline: `./build/vctest --out /tmp/frame.png`
- The test card alone: `./build/vctest --card /tmp/card.png`
- List parameters: `./build/vctest --list`
- Set a control: `--set "Band 3 (4 px)=1.0" --set "Residual=0"` (repeatable, by
  display name)
- Feed a synthetic spectrum: `--feed 1.0` (without it the Audio group is
  correctly dead — the host is the only thing that supplies bins)
- Film a clip through the plugin: `./build/vctest --pipe --width 1920 --height
  1080 [--script cues.txt] [--set …] [--feed L]` — raw RGBA on stdin, raw RGBA
  on stdout, one frame at a time, on a synthetic clock at `--fps`. The fleet's
  frame format, identical to `tinseltest`, so one filming script drives any of
  them:
  `ffmpeg -i in.mov -f rawvideo -pix_fmt rgba - | ./build/vctest --pipe --width 1920 --height 1080 | ffmpeg -f rawvideo -pix_fmt rgba -s 1920x1080 -i - out.mov`
- A cue sheet is one `frame  Parameter Name  value` per line, held at the ends
  and interpolated between. A name that is not a parameter is refused rather
  than ignored.

## Browser demo
- The page: `demo/`, live at `vocoder-demo.stoatworks-labs.com`
- Deploy: `cf-run npx wrangler deploy` from the repo root (no build step)
- Verify by CONTENT, never by status code — a stale page answers 200
- The shaders in `demo/plugin.js` are `source/Shaders.cpp`'s, copied across:
  `python3 demo/tools/check_shaders.py` (also run by `tools/verify.sh`)
- Re-vendor the shared kit:
  `~/Projects/infrastructure/stoatworks-backend/resolume-demo/sync.sh vocoder`
  — never edit `demo/vendor/` by hand
- The **whole Audio group is absent** from the page, not present and dead, and
  the band arithmetic there is a hand port of `Controls.cpp` that only a reader
  checks. See AGENTS.md for why, before changing either.

## Verify
- Everything, on a fresh universal build: `tools/verify.sh`
- The reconstruction is exact: `./build/vctest --identity`
- Each band against the CPU pyramid: `./build/vctest --band`
- Audio band *k* drives picture band *k*: `./build/vctest --audio`
- The followers' time constants: `./build/vctest --envelope`
- Premultiplied in and out (colour never above alpha, no fringe on a soften,
  opaque stays opaque): `./build/vctest --alpha`
- The host's GL state comes back as it was left: `./build/vctest --glstate`
- The constructor takes microseconds and touches no disk: `./build/vctest --ctor`
- Resolume draws each instant 2-3 times: `--repeat N` on a still, `--pipe` or
  `--envelope`; `verify.sh`'s "repeat" step wants drawn-three-times
  byte-identical to drawn-once
- ctest (what CI runs), eight tests: `--identity`, `--band`, `--audio`,
  `--envelope`, `--alpha`, `--glstate`, `--ctor` and `--envelope --repeat 3`
- No dead controls: `python3 tools/sweep.py [--binary build/vctest]`
- Render cost: `./build/vctest --bench` (0.64 ms/frame at 1080p, 1.90 at 4K)
- Presets current: `verify.sh`'s "Arena presets" step runs the kit's
  `arena_presets.py build . --check` (skipped, and says so, when the kit isn't
  at `ARENA_PRESETS_KIT` or its default path)
- Universal + exports: `lipo -archs build-universal/Vocoder.bundle/Contents/MacOS/Vocoder`
  and `nm -gU … | grep _plugMain`
- What a host reads: `~/Projects/resolume/oxbow/build/oxbow probe <bundle>`

## Notes
- **The null is the identity.** Every gain at 1× returns the input *to the bit*,
  and `--identity` asserts exactly 0 rather than a tolerance. If that ever
  becomes approximate, the recursion in `Pyramid.h` has been changed into the
  textbook "sum the weighted bands" form and the design has been lost.
- **The reconstruction never materialises a Laplacian band.** It walks
  `R_k = EXPAND( R_{k+1} - g_k G_{k+1} ) + g_k G_k` down the pyramid. That is
  what makes the identity exact — at every gain of 1 the difference is
  literally `G - G` — and it is why there is no band buffer anywhere.
- **Everything is `texelFetch` at integer coordinates.** The reduce and expand
  kernels are exact integer-tap filters; one bilinear read anywhere adds a
  second, unaccounted-for filter and `--band` stops matching the CPU.
- **A band's name is its level's pitch, not where its power peaks.** Band 3 is
  the "4 px" band and rings with a period of about 21 px. `--band` measures it.
- **The band gain sliders are 0..4× linear, so 1× is at 0.25**, not 0.5.
- **Audio gains multiply slider gains**, never add. A band cut to 0 stays cut.
- **`Mix` and `Carrier` are dead on the defaults**, correctly — both compare a
  reconstruction against an input it is equal to. The sweep carries a context
  that cuts a band first.
- **`Attack` is dead if sampled during a decay**, correctly — a follower has one
  coefficient at a time. The sweep puts it one frame past a rising edge.
- GLSL 4.10. Reserved words to avoid as identifiers: `patch sample input output
  filter common active half layout flat`.
- `SetParamInfo` clamps a STANDARD default into 0..1 before `SetParamRange` can
  widen it, so every ranged parameter is 0..1 and `Controls.cpp` holds the
  conversions.
- Override `SetTextParameter` to return `FF_SUCCESS` for the About block, or no
  host can instantiate the plugin at all.
- `ScopedFBOBinding` does not restore the viewport; every `ffglex::Scoped*`
  clears its binding to 0 on exit rather than restoring; `FFGLFBO::Release()`
  leaks the colour texture. Allocate every buffer before binding anything.
  `HostGLState` (in `Vocoder.cpp`) wraps `InitGL` and `ProcessOpenGL`: it reads
  the host's state on the way in, switches blending off for the frame, and puts
  everything back on the way out, failures included.
- **The matte takes the bands too.** Alpha travels the pyramid as
  transparency (`1 - a`) and takes each band's gain, never the Residual's or
  Master's; the output clamps colour to `0..alpha`, because the host reads it
  premultiplied. An opaque clip's transparency is 0, so it stays exactly opaque.
- **The constructor touches no disk** (bar the preset installer, once per
  process and only inside Resolume). Arena 7.29 races a slow constructor
  against deinitialising the last instance. `diag::init()` only sets a flag;
  the log folder is made with `mkdir(2)` on the first line logged. No
  `std::system`.
- `vocoder_core` is an OBJECT library, not STATIC — the plugin registers itself
  from a file-scope constructor nothing references by name.
- macOS build must be universal. Verify with `lipo`, never the build log.
- FFGL id is `VC01`; the display name is `SW Vocoder`.

## Presets (Resolume's own menu)
- Six, in `presets/arena.json`: Spectrum Only, Soft Focus, Ring at 4 px (no
  audio needed), Bass Pump, Detail Gate, Loud Means Sharp. `keep` is Audio,
  Mix, Opacity: no preset touches them.
- To change one: edit `presets/arena.json`, then
  `python3 ~/Projects/infrastructure/stoatworks-backend/resolume-presets/arena_presets.py build .`
  to regenerate `presets/arena/**.xml`, commit both, and **reconfigure CMake**:
  the XML is read at configure time, so a stale build tree ships the old bytes.
- `source/ArenaPresets.{h,cpp}` and `cmake/ArenaPresets.cmake` are **vendored**
  from `stoatworks-backend/resolume-presets`. Fix the master and re-run its
  `sync.sh`; never edit the copies.
- The plugin writes them on first load into
  `Documents/Resolume <Edition>/Presets/Video Effects/SW Vocoder/` (from the
  constructor, only inside Arena or Avenue). The ledger is
  `~/Library/Application Support/Stoatworks/arena-presets/VC01-<edition>.txt`
  (`%APPDATA%\Stoatworks\arena-presets\` on Windows): it replaces only a preset
  it wrote and nobody edited, a deleted one stays deleted, and deleting the
  folder brings them all back. `STOATWORKS_ARENA_PRESETS=off` turns it off.
- The installer checks the host executable's name, so `vctest` and oxbow never
  write presets anywhere.

## What a real host has confirmed
**v0.1.1 on macOS:** loaded in **Resolume Arena 7.29** on the M4 Max from a
local build and driven through its REST API: all six presets listed, each
recalled with exactly the values it asks for (`arena_presets.py check`).
Resolume's own audio did not reach the plugin.

**v0.1.1 on Windows:** In Resolume Arena 7.27.1 on software rendering, v0.1.1 passes the fleet's Arena gate apart from one control it can't show: it loads, draws, stays up and recalls all 6 presets exactly, and 13 controls change the picture (Carrier and Mix once a band is cut). Opacity shows nothing there because at its defaults Vocoder leaves a still picture unchanged, and the seven audio controls need a sound input the virtual machine doesn't have.

**v0.1.0:** registered, loaded and instantiated in **Resolume Arena 7.27.1** on Windows
(win-lab, 2026-09-21), with the shaders compiling — on **Mesa llvmpipe**, a
software rasteriser, so no GPU and no timings. The x64 DLL is cross-compiled in
the Parallels guest (`cmake -A x64`, MSVC 2022, vcpkg `x64-windows-static-md`):
372,736 bytes, `dumpbin /EXPORTS` shows `plugMain`. `oxbow selftest` on x64
Windows: 120 frames, gl error 0x0, PASS, 100% lit pixels. In Arena the plugin
logged **`host clock unit decided: milliseconds`**, against seconds under oxbow
— the first time the clock-unit detection has met a real host.

## Not done yet
- Never run on a real Windows graphics driver in Resolume; never in a show.
- **No real audio has ever reached it, including in Arena**, on either
  platform. What Resolume's 64 FFT bins mean
  is still assumed rather than measured (see `AGENTS.md`), and it is still the
  repo's biggest open question.
- No user guide, no OpenFX port. The browser demo is live
  but has never been through the audio side, which it does not carry.
- `ATTRIBUTIONS.md` is still a provisional hand copy — `sync-attributions.py`
  does not know this repo. `StoatworksAbout.h` is generated by `sync-about.py`
  now, with `guide=""`; do not hand-edit it.

## Diagnostics

`source/Diag.{h,cpp}` — log file only, no crash handler (this runs inside
Resolume), no bundle command. It records which shader failed to compile, the GL
vendor/renderer/version, the host clock unit once it is decided, and — once —
whether an audio spectrum ever arrived.

    ~/Library/Logs/vocoder/vocoder.YYYY-MM-DD.log
    %LOCALAPPDATA%\vocoder\logs\   (Windows — where the Arena run was read from)

`VOCODER_LOG_DIR` overrides the folder. Since 0.1.1 nothing is written until
the first line is logged: the folder, today's file and the
`plugin loaded build=` line all arrive with it (InitGL's GL strings in
practice, or the preset installer's line from the first constructor when it
writes presets). So a plugin Arena only scanned leaves no log at all, and
`plugin loaded` no longer marks the moment the binary was loaded.
