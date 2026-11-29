# vocoder — orientation for another LLM (or a newcomer)

**What it is:** an FFGL 2.1 **effect** (`VC01`, `SW Vocoder`) for Resolume
Arena/Avenue that treats the picture as a vocoder's carrier and the audio as its
modulator. C++17 + GLSL 4.10, CMake, universal macOS `.bundle` and a Windows
`.dll`. MIT. Intended home `github.com/stoatworks-labs/vocoder`.

`CLAUDE.md` is the command reference — build, verify, the one-line rules. This
file is the *why*: read it before touching the pyramid, the reconstruction
recursion, or the audio analysis.

---

## The one idea

A channel vocoder splits the **carrier** into frequency bands and sets each
band's gain from the matching band of the **modulator**. Here the carrier is the
picture and its frequency axis is **spatial**: the frame becomes a Laplacian
pyramid of eight octave bands plus a residual, each band is multiplied by a
gain, and the bands are summed back.

Almost everything else follows from that rather than having been arranged.

- **The null is the identity.** Every gain at 1× returns the input exactly. An
  effect whose neutral position is provably "do nothing" can be dropped on a
  layer without deciding anything first, and every other claim can be stated as
  a departure from it.
- **Without audio it is still a whole plugin.** Nine faders across scale is a
  graphic EQ for detail: cut at 4 px and only 4 px detail goes; boost and the
  picture rings at that scale; tilt and it sharpens or softens. That this is
  useful with nothing routed to it is the reason the audio side can be honest
  about being a modulation source rather than the point.
- **"Spectrum only" is not a mode.** It is the Residual fader at zero, which
  removes the picture's DC and coarsest shapes and leaves the detail bands. No
  branch anywhere implements it.
- **Audio multiplies, never adds.** A band cut to zero stays cut however loud
  the music is. That is what makes the two halves composable instead of
  fighting.

### The exactness is load-bearing, and it is not luck

The obvious reconstruction stores every Laplacian band, scales each and sums
them. It costs a full-resolution buffer per band and its exactness depends on
the buffer precision.

This one walks a recursion down the pyramid instead:

    R_L = r · G_L
    R_k = EXPAND( R_{k+1} − g_k · G_{k+1} ) + g_k · G_k

By linearity that equals `Σ g_k L_k + r G_L` with `L_k = G_k − EXPAND(G_{k+1})`,
so it is the same effect. But when every gain is 1, the thing being expanded is
`G_{k+1} − G_{k+1}` — **identically zero in floating point** — and the output is
`G_0` to the bit. `vctest --identity` therefore asserts a maximum difference of
exactly **0**, not a tolerance, at 720p, 1080p and 4K.

If someone ever "simplifies" this into the textbook form, that check will start
reporting 1e-7 and the temptation will be to loosen it. Do not. The zero is the
design.

---

## What is genuinely verified, and what is assumed

**Verified, by measurement, on this machine (M4 Max, macOS 26.4), through
`tools/verify.sh` against a fresh universal Release build:**

- **The reconstruction is exact.** Max difference **0** over RGBA at 1280×720,
  1920×1080 and 3840×2160, every gain at 1×. Through the Luma carrier — which
  adds a Y/Cb/Cr round trip — **5.96e-08**.
- **The bands are a partition, not merely something that cancels.** The eight
  single-band cuts sum to `(L−1)·input + G_L` to **9.54e-07**. This is the check
  that matters more than the identity, because it drives every expand at every
  level with a *non-zero* difference; the identity's zeros could hide a broken
  expand and this cannot.
- **The shipped shaders compute what the CPU pyramid computes.** `vctest --band`
  puts a one-pixel vertical line through the GPU, reads the row back, and
  compares it against `Pyramid.cpp`'s one-dimensional Burt–Adelson: worst
  disagreement **1.2e-07** over all eight bands. The comparison is legitimate
  because a vertical line is constant in y, so every vertical pass returns its
  input and the row *is* the 1-D pipeline.
- **Each band is an octave band-pass in the right place.** Measured, by the
  radial peak of the band's own power spectrum:

  | band | level pitch | peak period | ÷ pitch |
  |---|---|---|---|
  | 1 | 1 px | 2.00 px | 2.00 |
  | 2 | 2 px | 10.11 px | 5.05 |
  | 3 | 4 px | 21.47 px | 5.37 |
  | 4 | 8 px | 43.52 px | 5.44 |
  | 5 | 16 px | 87.32 px | 5.46 |
  | 6 | 32 px | 174.54 px | 5.45 |
  | 7 | 64 px | 347.04 px | 5.42 |
  | 8 | 128 px | 677.13 px | 5.29 |

  The peaks double, as an octave bank must. They sit at about **5.4× the level's
  pitch** rather than at the pitch itself, which is the actual physics of a
  Burt–Adelson band — the generating kernel's response is `cos⁴(ω/2)`, so one
  reduce-and-expand is `cos⁸(ω/2)` and the band is centred well below its
  level's Nyquist. Band 1 is the exception at exactly 2.00 px, because
  `1 − cos⁸(ω/2)` peaks at Nyquist. **The sliders are named for the pitch, not
  the peak**, and the README says so; naming them for the peak would be more
  accurate and less usable.
- **Audio band *k* drives picture band *k* and no other.** Sixteen cases (eight
  bands × two mappings) exact as gains, and ten of them re-checked *through the
  picture*: the frame rendered with audio in band *k* is byte-identical (max
  difference **0**) to the frame rendered with the corresponding slider at the
  gain the Drive implies. That second half is what proves the gain reaches the
  right level of the pyramid rather than the right slot in an array.
- **The followers keep their time constants.** Attack and release measured to
  **0.0%** error at three settings, by finding where a step crosses 63.2% and
  36.8% with log interpolation between frames (exact for an exponential, so
  60 fps does not limit the measurement).
- **Premultiplied in, premultiplied out.** `vctest --alpha` keys the test card
  with a soft-edged matte and a half-alpha strip, then pushes it: bands 2 and 3
  at 4× with Master at 1.5×, RGB and Luma, leave **0** pixels with colour above
  their alpha (v0.1.0's code lit 5,851 where they should be clear). A hard white
  disc with bands 1-3 cut keeps a white edge (darkened by 4.5e-06, the
  threshold is 1e-3), so a soften draws no dark outline. An opaque card with
  every band at 4×, the tilt, Master at 2× and no residual stays alpha **1**
  everywhere, and a keyed card on the defaults comes back within 3e-08.
- **The host gets its GL state back.** `vctest --glstate` sets every piece of
  state the plugin could touch to something that is not the default (three
  texture units, the active unit, program, VAO, array buffer, separate draw and
  read framebuffers, viewport, clear colour, blending on with a non-default
  function, pack and unpack alignment), renders, and reads it all back, on the
  frame that allocates and the frame after. The picture under that state must
  match the picture at FFGL's defaults.
- **The constructor takes microseconds and touches no disk.** `vctest --ctor`:
  the first construction in the process takes 13 µs against a 1 ms limit, the
  slowest of the next 50 takes 6 µs, nothing exists on disk until `InitGL`
  logs, and the log is then written under a folder with a quote and a space in
  its path.
- **Drawing an instant more than once changes nothing.** `--repeat N` draws
  every frame N times at the same host time, as Resolume does. Forty
  audio-driven frames drawn three times each are byte-identical to drawn once,
  and `--envelope --repeat 3` keeps the time constants. This passed on v0.1.0's
  code too; it is a guard, not a fix.
- **No dead controls.** All **19** swept parameters measurably change the
  picture. Two are skipped with reasons: `Audio` (the FFT buffer, whose scalar
  value is meaningless) and the About block (browser buttons).
- **The bundle is what a host thinks it is.** `oxbow probe` reads **SW
  Vocoder**, `VC01`, effect, 2.1, 24 parameters in four groups, no name
  truncated. A local build is universal (`arm64 x86_64`), exports `plugMain`, ad-hoc signs, and
  `CFBundleExecutable`/`CFBundleIdentifier` both check out.
- **The bundled presets are current.** `verify.sh`'s "Arena presets" step runs
  the kit's `arena_presets.py build . --check`: `presets/arena/**.xml` is what
  `presets/arena.json` says.
- **Render cost**, 60 frames after a 20-frame warm-up with `glFinish` on both
  sides: **0.67 ms** at 720p, **0.64 ms** at 1080p, **1.90 ms** at 4K. 1080p
  being faster than 720p is real and repeatable: there are 33 passes for eight
  levels and most are tiny, so per-pass overhead dominates until the pixels
  start to matter.

**Verified in a real host, on macOS, v0.1.1:**

Loaded in **Resolume Arena 7.29** on the same M4 Max, from a local build in
Extra Effects, and driven through Arena's REST API by the preset kit's
`arena_presets.py check`: all six presets are listed under the effect, and
adding the effect with each one gives exactly the values `presets/arena.json`
asks for. That run proved the presets and the install path. Resolume's own
audio did not reach the plugin there either.

**Verified in a real host, on Windows, v0.1.1:** In Resolume Arena 7.27.1 on software rendering, v0.1.1 passes the fleet's Arena gate apart from one control it can't show: it loads, draws, stays up and recalls all 6 presets exactly, and 13 controls change the picture (Carrier and Mix once a band is cut). Opacity shows nothing there because at its defaults Vocoder leaves a still picture unchanged, and the seven audio controls need a sound input the virtual machine doesn't have.

**Verified in a real host, on Windows, 2026-09-21 (v0.1.0):**

Everything above is macOS. On 2026-09-21 the plugin met **Resolume
Arena 7.27.1** (build 15990) on **win-lab** — an x64 Windows 11 Pro VM with no
GPU, so OpenGL came from **Mesa llvmpipe** dropped in beside Arena
(`opengl32.dll` + `libgallium_wgl.dll`, `GALLIUM_DRIVER=llvmpipe`). The plugin
reported the renderer itself:
`Mesa … llvmpipe (LLVM 22.1.8, 256 bits) … 4.5 (Core Profile) Mesa 26.2.0`.

- **The x64 DLL builds and exports the entry point.** Cross-compiled in the
  Parallels guest on the Mac (ARM64 Windows 11, MSVC 2022 Build Tools,
  `cmake -A x64`, vcpkg triplet `x64-windows-static-md`) — the same route the
  fleet's `~/Projects/resolume/winbuild` scripts use, because there is no x64
  Windows machine in the *local* build loop. **372,736 bytes**, and
  `dumpbin /EXPORTS` shows `plugMain`. CI builds x64 Windows itself, but that
  build has never been in front of Arena.
- **Arena registers it.** Arena's own REST API lists **SW Vocoder** among 112
  video effects, under `idstring` `VC01`, with the description the plugin
  declares.
- **Arena loads the DLL.** The plugin wrote `plugin loaded build=<stamp>` to its
  diag log under `%LOCALAPPDATA%\vocoder\`, with the stamp of the DLL built
  minutes earlier. (v0.1.0 wrote that line from the constructor. From 0.1.1 it
  arrives with the first line logged, so it proves an instance got that far,
  not that the DLL was scanned: see the constructor trap below.)
- **Arena instantiates it and the shaders compile.** It was applied from Arena's
  own effects browser and logged the GL strings followed by `initialised`, and
  Arena drew its inspector for it, groups and all.
- **The host clock unit detection works in a real host.** Under oxbow the plugin
  sees seconds; in Arena it decided **milliseconds** — it logged `host clock
  unit decided: milliseconds` there against `scale 1.0 (seconds)` offline. This
  is the first time that code has met a real host, and it is the one piece of
  the millisecond-bug machinery that could only ever be confirmed in one.
- **It instantiates and renders headlessly on x64 Windows too.** oxbow, built
  x64 in the same guest, ran `selftest`: **120 frames, gl error 0x0, PASS**, and
  921,600/921,600 lit pixels (100%).
- **No warnings or errors.** The diag log is clean of WARN/ERROR/FAIL.

**Assumed, or not done:**

- **No GPU was involved on Windows, and nothing was timed there.** Everything in
  Arena ran on llvmpipe, a software rasteriser. Nothing from that run says
  anything about performance on Windows; the ms/frame figures above stay
  macOS-only. It has **never run on a real Windows graphics driver in
  Resolume**.
- **The numbers above are offline.** They were all compiled, rendered and
  measured against the real plugin class in a headless CGL context. The Arena
  7.29 run on macOS checked the presets, not these.
- **No real audio has ever reached it, in Arena or anywhere else.** The harness
  writes a synthetic spectrum. See the trap below — this is still the biggest
  open question in the repo, and no host run has settled it.
- **No long session, no composition save/reload, no show.** In the v0.1.0
  Windows run the effect was applied to the **composition**, not to a clip:
  `/api/v1/…/clips/1` still showed only `Transform` afterwards, so the proof of
  instantiation there is the diag log, not the clip's effect list.
- **No user guide, no OpenFX port.** There is a browser
  demo (see below), and it deliberately carries no audio side.
  `StoatworksAbout.h` is **generated** by `sync-about.py` now — the project is
  registered in the website's `projects.json`, in that script's TARGETS and in
  `attributions/names.json` — so do not hand-edit it; it still carries `guide=""`
  because no user guide exists. A `static_assert` in `Vocoder.cpp` fires if a
  regenerated About header changes the button count. `ATTRIBUTIONS.md` is still a
  provisional hand copy, because `sync-attributions.py`'s master lists do not know
  this repo yet.

---

## The traps

Ordered by how much time they will cost you.

**What Resolume's FFT bins mean is an assumption, and it is written down in one
place.** FFGL says a buffer with `FF_USAGE_FFT` "expects a spectrum" and says
nothing whatever about its frequency axis, its scale or its units.
`Audio.h`'s `kBandEdges` assumes **64 bins linear in frequency from 0 to
Nyquist** and partitions them as close to geometrically as that allows. Nothing
in this fleet has measured it — regauss, tinsel and macroblock all split at
fixed indices and call the bottom slice the woofer, which is the same assumption
wearing different trousers. If the bins turn out to be log-spaced, the partition
is still monotone, the bands still do not overlap, and every check in the
harness still passes; only the frequencies quoted in `Audio.h` are wrong.

The first host run has now happened — Arena 7.27.1 on win-lab, 2026-09-21 — and
it **did not settle this**: no real audio reached the plugin, because the run
proved registration, loading and instantiation and got no further. Nor did the
second, Arena 7.29 on the M4 Max for v0.1.1, which checked the presets. The
assumption is exactly where it was. **The next host run should check this before
anything else**, and it needs a host with audio actually routed in, which
win-lab (a headless VM on a software rasteriser) is not.

**An ssh session on Windows has no desktop, so Arena must be launched through a
scheduled task.** An ssh login lands on the *service* window station, which has
no desktop at all: Arena started from there sits at about 31 MB doing nothing,
never draws, and cannot be screenshotted. It has to be started in the console
session (session 1) through the scheduled-task wrapper `C:\arena-lab\s1.ps1`.
Every observation in the Windows run above depended on that, and an hour goes
into rediscovering it.

**Arena's add-effect endpoint answers 200 whether or not it added anything.**
`/api/v1/effects` and `/api/v1/sources` list every plugin by its **FFGL id** as
`idstring` — `VC01` here, not `SW Vocoder` — which is how registration was
proven on win-lab. The add there **returned 200 and added nothing**: nothing
appeared, and no log line was written, so instantiation was driven from Arena's
own effects browser in the GUI (double-click applies to the current
selection). The fleet's preset kit has since found why an add does that: the
`effect:///video/<name>[/<preset>]` URI must be **percent-encoded**, and
unencoded it answers 200 and adds nothing. `arena_presets.py check` encodes it,
and that is how v0.1.1 was added, with each preset, in Arena 7.29 on macOS.
Whatever you send, read the clip's effects back; never take the 200 as a plugin
that loaded.

**A follower has one coefficient at a time, so Attack is dead in a decay.** The
sweep reported `Attack` DEAD and was entirely right: it sampled the last frame
of a 20-frame run, which lands mid-decay, where the envelope is on its release
coefficient and has long since converged on the falling signal — how fast it
rose 200 ms earlier leaves no trace. Attack is now swept one frame past a rising
edge and Release deep in a decay, each with the other set fast so the state
being inherited is identical in both runs. A conditional control needs the
condition that makes it *mean* something, and for a time constant that condition
is which way the signal is going.

**A sampled step arrives one frame before the frame that filters it.** The
spectrum for frame N is written and then consumed by frame N's own update, which
advances the follower by a whole frame from frame N−1's time — so in the sampled
system the step happened at frame N−1. Measured from the onset frame itself,
every attack reads exactly one frame fast: the first version of `--envelope`
reported 0.0057 s for a 0.0224 s time constant and 0.1833 for 0.2000, both one
frame (16.7 ms) early, and the implementation was correct all along. The check
now references `(onset − 1)` and the errors are 0.0%.

**Cutting the residual clamps, because the residual is the DC.** The first
partition check summed all nine cuts — eight bands and the residual — and
reported 0.06 against a plugin that partitions to 1e-6. Removing the residual
leaves the picture centred on zero, half of it negative, and the output pass
clamps to the host's range, as it must. The residual is not one of the cuts any
more, and the algebra was adjusted to match: `Σ_k (in − L_k) = (L−1)·in + G_L`,
where `G_L` is one extra render with every band cut. A check that fails because
the *check* is outside the domain is worse than no check, because it trains you
to loosen tolerances.

**The harness must flip the card, and the flip is invisible until it is not.**
FFGL textures are bottom-row-first and the card is built top-row-first. The
first `--identity` compared the readback against the unflipped card and reported
**0.83** — a plugin that was, in fact, exact to the bit. A number that large
looks like a broken algorithm and sent the first investigation into the pyramid;
it was a transpose in the *test*. The flip now happens once, in `Session::begin`.

**A harness that calls the plugin in a tight loop has no clock.** The host-clock
calibration votes on the ratio of host time to wall time, and a test driving
`UpdateAudioForTest` in a loop delivers microseconds of wall time per frame, so
nothing ever votes, the scale stays undecided, and the followers run on a clock
that does not move. Every entry point the harness uses declares the unit
outright (`SetClockScaleForTest( 1.0 )`) rather than letting the calibration
infer one. An implicit unit is what cost this fleet the millisecond bug.

**`ScopedFBOBinding` does not restore the viewport.** It restores the
framebuffer binding and only that (SDK `b1afaf9`). Every pass's
`ResizeViewPort()` leaks into the next, and the output pass draws into the
host's own framebuffer, which has no buffer of its own to size itself from.
`ProcessOpenGL` captures the host viewport up front and restores it before the
output pass. Here it would happen to survive — the last expand is already at
picture size — and *luck is not a viewport*.

**Every `ffglex::Scoped*` binding clears to 0 on exit rather than restoring, and
`FFGLFBO::Initialise` allocates under one.** So allocating a buffer silently
unbinds the input texture from the active unit. The symptom is the dangerous
part: correct on every frame except the one that allocates. Every `Ensure()` in
`ProcessOpenGL` therefore happens before anything binds a texture — and this
plugin allocates *twenty-five* buffers, so it has twenty-five chances to get
that wrong.

The same clearing is a leak into the host. Up to v0.1.0 a frame left texture
units 0 and 1, the program, the VAO and the array buffer at 0, and a frame that
allocated also left the clear colour at transparent black and both framebuffer
bindings on the draw binding. In a host at FFGL 2's default state those are the
defaults anyway, which is why nothing ever showed. `HostGLState` in
`Vocoder.cpp` now wraps `InitGL` and `ProcessOpenGL`: it reads all of that on
the way in, puts it back on the way out (every return, failures included), and
switches blending off for the frame, because the passes write signed band
values and a transparency in channel 3, and a blend left on by an earlier
plugin would mix them with last frame's buffer. It also leaves unit 0 active
for the whole frame rather than the host's unit: allocation binds its new
texture on whichever unit is active under a clearing `Scoped*` binding, so a
host that left unit 2 active lost unit 2's texture. `vctest --glstate` caught
exactly that.

**The colour is premultiplied, so the matte has to take the bands too.**
Resolume hands an effect premultiplied colour and reads its output
premultiplied. Up to v0.1.0 every gain on alpha was 1, so the colour was
filtered and the matte wasn't: a boosted band or Master pushed colour above its
own alpha (light painted into the transparent area, which the layer below then
gets added), and a soften blurred the zeros outside a keyed logo into its edge
while the matte stayed hard (a dark outline). `vctest --alpha` counted 5,851
pixels lit where they should be clear on that code. Now the copy pass writes
**transparency**, `1 - a`, into channel 3, and the matte takes each band's
gain but never the Residual's or Master's; the output pass turns it back and
clamps colour to `0..alpha`. Transparency rather than alpha is what makes this
free for an opaque clip: its transparency is zero everywhere, and zero stays
zero at any gain, so it stays exactly opaque however hard it is pushed, where a
Residual gain on alpha itself would fade it. The null survives: with every band
at 1× the matte comes back to the bit where alpha is 0.5 or more, and within
3e-08 below that, where `1 - a` rounds. `demo/plugin.js` carries the same
change, and its `gainVector` takes the alpha gain separately.

**A constructor has to take microseconds.** Arena constructs every installed
plugin at its startup scan, and Arena 7.29 builds a new instance on one thread
while it deinitialises the old one, deleting the SDK's prototype, on another: a
slow constructor gets overtaken and Arena crashes in `instantiateGL`. Up to
v0.1.0, `diag::init()` ran `std::system( "mkdir -p '<path>'" )` from the
constructor, which forked a shell (several milliseconds) and pasted `$HOME`
into a shell command, so a home folder with an apostrophe in its name made it
a syntax error and no log was ever written. Now `init()` only sets a flag, and
the folder (by `mkdir(2)`, one component at a time), today's file and the
`plugin loaded build=` line all wait for the first line logged: InitGL's GL
strings in practice. The one exception is the preset installer, which runs from
the first constructor inside Resolume and logs a line unless its ledger says
there is nothing to do, so on a first install the log starts there.
`vctest --ctor` must be the first `Vocoder` its process builds, because the log
is set up once per process and that first construction is the one a host pays
for.

**Resolume draws every instant two or three times** (preview, output,
thumbnails) at the same host time. Anything stepped per call instead of per
elapsed second shows as a different picture in each view. The followers here
already advance by host time, so this passed on v0.1.0's code; `--repeat N` and
`verify.sh`'s "repeat" step are there so it stays that way.

**`ffglex::FFGLFBO::Release()` leaks the colour texture.** It deletes the
framebuffer and the depth renderbuffer, then tests `depthBufferID` a second time
where it plainly meant `colorTextureID`. `PassBuffer::Destroy()` deletes it
first. With 25 buffers per instance this is not pedantry.

**A ranged parameter cannot have a ranged default.** `SetParamInfo` clamps an
`FF_TYPE_STANDARD` default into 0..1 *before* returning, and `SetParamRange` can
only be called afterwards. So every host parameter here is 0..1 and the
conversions live in `Controls.cpp` — including the band gains, where 1× is at
**0.25** and not 0.5.

**`SetTextParameter` must return `FF_SUCCESS` for the About block.**
`instantiateGL` pushes every declared default back through the setters and
deletes the instance the moment one returns `FF_FAIL`, which is exactly what
`CFFGLPlugin`'s stub does. Omit the override and the plugin cannot be created in
any real host, while every in-repo harness still passes — because they drive the
class directly and never go through `plugMain`.

**The plugin registers itself from a file-scope constructor.** `CFFGLPluginInfo`
is never referenced by name, so in a STATIC archive the linker may drop the whole
translation unit, giving a bundle that loads, exports `plugMain`, and reports
that it contains no plugins. `vocoder_core` is an OBJECT library and
`EffectPlugin.cpp` is listed directly in the MODULE target for that reason.

**`oxbow selftest` is the wrong check for an effect.** It renders with no input
texture, and this plugin's `ProcessOpenGL` correctly returns `FF_FAIL` when
handed no picture, so a FAIL from it would say nothing. `verify.sh` uses `oxbow
probe` and asserts the name, the id and the type — which is what the brief for
this repo asks for and what a host actually reads.

On win-lab the x64 `oxbow selftest` nonetheless reported **120 frames, gl error
0x0, PASS** with 921,600/921,600 lit pixels. That was observed, not explained:
whatever that build hands the plugin is evidently enough for `ProcessOpenGL` to
render a full frame. Read the PASS as evidence the DLL instantiates and renders
on x64 Windows, not as a check of the effect's output, and leave `verify.sh` on
`probe`.

---

## Shape of the code

    source/Pyramid.{h,cpp}   the maths, on the CPU, in 1-D. The reference.
    source/Shaders.{h,cpp}   the same arithmetic in 2-D and separable: five
                             shaders, two of which run once per level per axis.
    source/Audio.{h,cpp}     64 bins to 8 bands, and the envelope followers.
    source/Controls.{h,cpp}  0..1 host parameters to physical units; Compose().
    source/PassBuffer.*      FFGLFBO with the leak fixed. Nearest only, here.
    source/Vocoder.*         the plugin: parameters, buffers, the passes.
    source/EffectPlugin.cpp  the CFFGLPluginInfo, and nothing else.
    source/Diag.*            a log file, for the shader that will not compile.
    source/ArenaPresets.*    VENDORED: writes the bundled presets into
                             Resolume's preset folder on first load.
    cmake/ArenaPresets.cmake VENDORED: compiles presets/arena/**.xml in.
    presets/                 arena.json (the source), arena-schema.json
                             (harvested from Arena), arena/ (built XML).
    tools/vctest/            the offline harness: seven checks, --repeat, a
                             bench, --pipe.
    tools/sweep.py           no control is silently dead.
    tools/verify.sh          all of it, on a fresh universal build.
    demo/                    the browser demo. plugin.js carries a second copy
                             of every shader; check_shaders.py enforces it.

**Five shaders, 33 passes at eight levels.** `copy` once; `reduce` twice per
level (one axis each); `expandV` and `expandH` once each per level on the way
back down. `expandH` with `Final` set is also the output pass — Y/Cb/Cr back to
RGB, Master, Mix, clip, straight into the host's framebuffer.

`R_L` is never materialised (it is `r · G_L`, and the top `expandV` reads `G_L`
with that gain) and `R_0` is the host's framebuffer, which is why there are
`levels − 1` recon buffers and not `levels + 1`.

**Levels are dropped, not faked, when the picture is too small.**
`ActiveLevels()` stops when a Gaussian would be under two texels on a side, so a
320×180 frame has seven bands and the eighth slider does nothing — the honest
answer, and the reason the CI sweep runs at 320×180 with a note rather than
somewhere smaller. The browser demo is the one place this is *visible*: it
computes `activeLevels` for the canvas raster and greys out the sliders for
bands that do not exist, which the plugin has no way to do in Resolume's
inspector.

---

## The browser demo

`demo/` is the page at **vocoder-demo.stoatworks-labs.com** — a Cloudflare
static-assets Worker (`wrangler.toml`, no build step, `cf-run npx wrangler
deploy`), on the shared kit vendored from `stoatworks-backend/resolume-demo/`
into `demo/vendor/` by that directory's `sync.sh`. Do not edit `demo/vendor/`;
fix the master and re-sync.

The five shaders in `demo/plugin.js` are `source/Shaders.cpp`'s, copied across
unedited. `demo/tools/check_shaders.py` compares them character for character
and `tools/verify.sh` runs it, because two copies of a shader is exactly the
arrangement that drifts. The one backtick in `kExpandHShader`'s comments is
escaped in the JS, and the checker decodes that single escape and rejects any
other backslash.

Decisions taken when it was built, so they are not re-litigated by accident:

- **The whole Audio group is absent**, not present and dead. The spectrum
  arrives as a Resolume `FF_USAGE_FFT` parameter, a browser has no equivalent,
  and asking a visitor for a microphone to demo a video effect is not a trade
  worth making. The page says so in its disclosure. What is left is not an
  approximation of the plugin, though: with nothing routed, every envelope sits
  at zero and the default Floor of 1 makes `PictureGains` return eight ones, so
  `Compose` reduces to slider × tilt — which is exactly what the page computes.
- **`needFloat` is set and the page fails loudly without
  `EXT_color_buffer_float`.** Every pyramid buffer is RGBA32F as in the plugin;
  eight bits mid-chain would render a plausible wrong picture, which is the
  failure mode this plugin exists to avoid.
- **The page does not claim the null is bit-exact.** `--identity` measures 0
  here and one float ULP on hardware that rounds differently; a browser is a
  third such platform and nothing on the page measures anything. It offers a
  "Unity — the null" preset and says the picture comes back *unchanged*.
  For the record, and as a development check only: in Chrome on the M4 Max the
  canvas at Mix 1 is **byte-identical** to the canvas at Mix 0 across a whole
  960×540 frame — agreement to 1/255 on one GPU, through an 8-bit readback,
  which is a sanity check on the port and not a measurement of the plugin.
- **The band gain arithmetic is a hand port** of `Controls.cpp` and
  `Pyramid.cpp`. `check_shaders.py` compares GLSL text and knows nothing about
  it, so **nothing checks the port but a reader**. Change a mapping in
  `Controls.cpp` and it has to be changed in `demo/plugin.js` too.

---

## Presets in Resolume's own menu

Six presets ship inside the plugin: three graphic-EQ looks that need no audio
(Spectrum Only, Soft Focus, Ring at 4 px, each with Drive 0 and Floor 1, so
audio cannot move them) and three that follow the audio (Bass Pump, Detail
Gate, Loud Means Sharp). The arena.json `keep` list is Audio, Mix and Opacity:
no preset touches the audio routing, the dry/wet or Arena's own Opacity. A
control a preset does not name is written at its default.

**Maintaining them.** `presets/arena.json` is the source. After editing it, run
the fleet kit's builder from the repo root,

    python3 ~/Projects/infrastructure/stoatworks-backend/resolume-presets/arena_presets.py build .

which writes `presets/arena/Video Effects/SW Vocoder/*.xml`, and commit both.
Then **reconfigure CMake**: `cmake/ArenaPresets.cmake` reads the XML at
configure time and compiles it into `vocoder_core` as bytes, and its glob only
notices files coming and going, not a changed one. `verify.sh`'s "Arena
presets" step runs `arena_presets.py build . --check` and fails if the XML is
stale. The kit is outside this repo, so the step looks for it at
`$ARENA_PRESETS_KIT` or the default path above, and on a machine without it
prints "skipped" and leaves the XML unchecked. `presets/arena-schema.json` is
Arena's own names, ranges and choice values, harvested by the kit from a
running Arena (`arena_presets.py harvest`); re-harvest if a control is added or
renamed. `arena_presets.py check` against a running Arena is the host proof,
and needs Arena restarted after a rebuild, because Arena reads its presets
folder once, at startup.

`source/ArenaPresets.{h,cpp}` and `cmake/ArenaPresets.cmake` are **vendored**
from `stoatworks-backend/resolume-presets`. Do not edit the copies; fix the
master and re-run its `sync.sh`.

**What the installer does.** From the constructor, once per process, and only
when the host executable is Arena or Avenue, it writes the bundled files into
`Documents/Resolume <Edition>/Presets/Video Effects/SW Vocoder/`, before
Resolume reads that folder, so they are there on the first launch. A ledger
outside Resolume's folders
(`~/Library/Application Support/Stoatworks/arena-presets/VC01-<edition>.txt`,
`%APPDATA%\Stoatworks\arena-presets\` on Windows) records the hash of every
file it wrote. It replaces only a preset it wrote and nobody has edited; an
edited one keeps the operator's edit, a deleted one stays deleted, and deleting
the whole `SW Vocoder` folder brings them all back. It never deletes anything,
and every failure is logged and swallowed. `STOATWORKS_ARENA_PRESETS=off` stops
it writing anything. A preset renamed or dropped in a later release stays on
the operator's disk, so keep the names stable once they ship.

---

## Siblings

The CMake MODULE + FFGL-submodule pattern, the `Diag` logger, `PassBuffer`, the
`StoatworksAbout*` block, the offline-harness shape, `sweep.py` and `verify.sh`
all come from **tinsel** and **graticule**, with the audio input taken from
**regauss** and **macroblock**. The band split in `Audio.h` deliberately matches
the fleet's, so a patch that follows "low" here follows the same thing there.
Cross-cutting fleet knowledge lives in
[fleet-notes](https://github.com/stoatworks-labs/fleet-notes).
