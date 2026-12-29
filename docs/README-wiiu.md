Wii U
=====

SDL3 port for the Nintendo Wii U, built with devkitPPC and [wut](https://github.com/devkitPro/wut).

Building
--------

Install devkitPro with the `wiiu-dev` group (devkitPPC, wut) and `wiiu-cmake`, then:

```
/opt/devkitpro/portlibs/wiiu/bin/powerpc-eabi-cmake -S. -Bbuild -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$DEVKITPRO/portlibs/wiiu
cmake --build build
cmake --install build
```

Configuring the SDL build itself with `-DSDL_WIIU_TOOLS=ON` (the default on Wii U) builds the same tools next to `libSDL3.a`.

Notes
-----

* Wii U has a hardware bug in the load-exclusive and store-exclusive
  instructions (`lwarx`/`stwcx.`). GCC atomics are turned off and
  `SDL_atomic.c` and `SDL_spinlock.c` use the coreinit atomics instead.
* `SDL_MemoryBarrier*` uses a full `sync`.
* Each subsystem has a `src/<subsystem>/wiiu/` directory that CMake globs.
  Threads, mutexes, semaphores, the timer and the clock are
  real coreinit implementations; condition variables, rwlocks and TLS are the
  generic SDL3 ones built on them.
* C++ is only enabled if a `.cpp` file appears under a `wiiu` directory (it is
  needed for `nn::swkbd`).
* The joystick driver (`src/joystick/wiiu`) covers the GamePad and four Wii
  Remote channels (Wii Remote, Nunchuk, Classic Controller, Pro Controller).
  SDL sees one joystick per player. The player index is the channel the Wii U
  reports (player 1 is index 0), the GamePad is coalesced into player 1 together
  with the Wii Remote on channel 0. `docs/wiiu/hello/joystick.c` shows the raw and
  the mapped input live.
* Threads use coreinit directly: 128 KiB default stack, any core, a new thread
  inherits its creator's priority, and `SDL_SetCurrentThreadPriority` maps to
  coreinit priorities 24/16/10/3. `docs/wiiu/hello/threads.c` exercises all of it.
  `SDL_GetPrefPath(org, app)` is `fs:/vol/external01/wiiu/save/<org>/<app>/`,
  `SDL_GetBasePath()` is `.../wiiu/apps/<rpx name>/` if that folder exists and
  the SD card root otherwise, and `SDL_GetUserFolder(SDL_FOLDER_HOME)` is the
  SD card root. romfs is not supported. `docs/wiiu/hello/files.c` exercises it.

Audio
-----

Audio goes through AX (`src/audio/wiiu`). There is one playback device (TV and
GamePad together) and no recording device. The device is always stereo,
`SDL_AUDIO_S16BE`, at the rate AX renders at (48000 Hz); SDL's audio streams
convert whatever the application opens. Buffers are a whole number of AX frames
(144 samples at 48 kHz), so the default 1024-frame buffer becomes 1152 frames
(24 ms), two of them.

* If the application initialises AX itself before opening audio, the driver uses
  AX's settings and leaves AX running on close. Otherwise it initialises AX
  (48 kHz renderer) on open and quits it on close.
* AX setup runs on CPU1; from any other thread the driver borrows a short-lived 
  CPU1 thread for it.
* Set the log priority of `SDL_LOG_CATEGORY_AUDIO` to INFO to see the AX rate,
  buffer size and mix buffer address on open, and the underrun count on close.
* `docs/wiiu/hello/audio.c` is the test (target `sdl3-wiiu-audio`).
  
Video
-----

The `wiiu` video driver (`src/video/wiiu/`) has two displays: the TV (primary,
the system's output size: 1280x720, 1920x1080, 854x480 or 640x480) and the
GamePad (854x480). Each has exactly one mode. Windows are always fullscreen and
exactly as big as their display. Pick the display the usual SDL3 way, for
example with `SDL_PROP_WINDOW_CREATE_X_NUMBER` set to
`SDL_WINDOWPOS_UNDEFINED_DISPLAY(display_id)`.

The software renderer (and `SDL_GetWindowSurface()`) draws into a linear
RGBA8888 surface in MEM2. `SDL_UpdateWindowSurface()` flushes it, the GPU
converts it into a MEM1 color buffer (`GX2CopySurface`), and the color buffers 
are copied to the scan buffers and swapped.

Which screen shows a window is chosen with a window creation property, a hint,
or the display the window is on, in that order. The literal strings are:

* `SDL.window.create.wiiu.target` (string): `"tv"`, `"gamepad"` or `"both"`.
* `SDL_WIIU_WINDOW_TARGET` (hint, same values). For programs that cannot set
  window properties.
* `SDL.window.create.wiiu.prevent_swap` (boolean): the window's updates copy to
  the screen buffers but do not swap or wait. Use it for the first of two
  windows (TV and GamePad) so both flip together.

A window routed to a screen of another size shows its top left part (and the
rest of that screen stays black). `SDL_SetWindowSurfaceVSync()` sets the GX2
swap interval (default 1, a 60 Hz swap).

`PumpEvents` runs ProcUI when SDL started it (it starts ProcUI unless the
application already did): HOME releases the foreground (scan buffers and MEM1
are freed and recreated, the process blocks while in the background), and the
HOME menu's exit request becomes `SDL_EVENT_QUIT`.

`docs/wiiu/hello/video.c` builds as `sdl3-wiiu-video.rpx`.

Renderer
--------

The `gx2` render driver (`src/render/wiiu/`) is listed before the software
renderer, so `SDL_CreateRenderer(window, NULL)` uses it; set
`SDL_HINT_RENDER_DRIVER` to `software` to use the CPU renderer instead. It draws
with the GPU into the color buffer of the window's display. Textures and render
targets live in MEM2 and survive HOME; render targets must be RGBA8888 or
RGBX8888. A window routed to `"both"` screens (see Video above) is scaled to the
second screen with its aspect ratio kept. The two shaders are precompiled
(`src/render/wiiu/shaders/`, from the SDL2 port). Vsync is
`SDL_SetRenderVSync()` (GX2 swap interval). Pixels read back with
`SDL_RenderReadPixels()` from the window depend on the GPU converting the tiled
color buffer to linear.

`docs/wiiu/hello/render.c` builds as `sdl3-wiiu-render.rpx` and logs frame rates
for the GX2 and the software renderer under the same load.

HOME and exit
------------------------

* **HOME** sends `SDL_EVENT_WILL_ENTER_BACKGROUND` and, after the foreground
  is given up, `SDL_EVENT_DID_ENTER_BACKGROUND`; on return
  `SDL_EVENT_WILL_ENTER_FOREGROUND` and `SDL_EVENT_DID_ENTER_FOREGROUND`.
  Windows are minimized and restored and the keyboard focus is dropped and
  returned. Audio is paused and resumes where it was, controllers keep their
  IDs and player indexes (no removed/added events) and are sent neutral on the
  way out.
* `SDL_GetSystemRAM()` is the size of the application's MEM2 area.

`docs/wiiu/hello/lifecycle.c` builds as `sdl3-wiiu-lifecycle.rpx` (memory
cycles and a HOME test).

## GPU: the GX2 backend of SDL_gpu

`src/gpu/gx2` is an SDL_gpu driver on top of GX2. Its name is `gx2`
(`SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_PRIVATE, ..., "gx2")`, or leave the
name `NULL`: it is the only SDL_gpu driver on Wii U). It needs SDL's video to be
initialized (`SDL_Init(SDL_INIT_VIDEO)`) and, like the rest of the Wii U port,
GPU work is meant to be submitted from the main thread: the foreground is
released and regained from the event pump on that thread.

* Shaders must be `SDL_GPU_SHADERFORMAT_PRIVATE`: `.gsh` files made with
  [CafeGLSL](https://github.com/Exzap/CafeGLSL) (`glslcompiler --uniform-mode
  block`), usually from GLSL 330 produced by SPIRV-Cross from SPIR-V. SPIR-V
  and the other formats are not accepted by this driver. `build-scripts/wiiu/`
  has a tool that does those steps (see its README).
* NDC follows SDL_gpu: +Y is up. The driver mirrors the viewport for this; see
  `SDL_GPU_GX2_FLIP_VIEWPORT` below.
* Read-only storage buffers and storage textures work in vertex and fragment
  shaders; see "Read-only storage" below.
* Compute passes work, with limits; see "Compute" below.
* MSAA (2x, 4x, 8x) for color and depth targets, resolved with the
  `RESOLVE` / `RESOLVE_AND_STORE` store ops. Not for integer formats.
  Multisample targets take that many times the memory: a 720p RGBA8 target
  with its depth buffer at 4x is about 28 MB, most of MEM1, and what does not
  fit goes to MEM2.
* Not supported (the call fails with an explicit `SDL_GetError()` message, it
  never hangs): multisample textures
  other than a plain 2D image; cubemap arrays;
  `SDL_CancelGPUCommandBuffer`; copies between textures of different formats,
  partial copies of depth textures and downloads of depth textures; present
  modes other than VSYNC and IMMEDIATE; swapchain compositions other than SDR;
  texture formats, vertex attribute formats and primitive types that GX2 has
  no equivalent for.
* While the foreground is not held (HOME menu) or ProcUI has shut down, the
  driver skips the GX2 calls that flush, wait for the GPU or invalidate
  caches: they never return once the HOME menu is closing the application.
  Resources can still be released and the device destroyed at that point.
* Draws, blits and dispatches issued in the background are dropped, as in the
  render driver, and so is a whole render pass that began there. Texture
  uploads, texture copies, texture downloads and mipmap generation are queued
  and run by the first call from GX2's core after the foreground is back
  (never, if the application exits). A fence that covers a queued download is
  not signaled until then: waiting on it in the background returns false, as
  `SDL_WaitForGPUIdle()` does. If a queued download cannot be run (out of
  memory), waiting on its fence returns false after returning too.
* An upload that is queued replaces the earlier ones to the same region (or a
  part of it) if nothing queued in between uses the resource, so a texture that
  is updated every frame keeps only its last update. The queue is limited to
  8192 entries and 256 MB of uploads: what does not fit is dropped with an
  error, and a download that is dropped fails as above.
* Calls from several threads are serialized by a lock. GX2 takes commands from
  one core only, the one the device was created on (the main thread's), so
  calls from a thread that is not fixed to that core behave as in the background
  even with the foreground held: draws, blits and dispatches are dropped, and
  copy work, buffers included, is queued and run by the next call from GX2's
  core outside a render pass. The threads of `SDL_CreateThread()` are among
  them: they may change cores at any time, even in the middle of a GX2 call. A
  thread that has to draw must be created with `OSCreateThread()` and the
  affinity of that core (`OSSetThreadAffinity()` had no effect on a running
  thread on the console), and must not open a render pass while another thread
  has one open.
* HOME is handled by the event pump. It is best to pump events between render
  passes. If the foreground changes inside one, the driver restores the pass
  and the following draws work, but whatever was in MEM1 (see
  `SDL_GPU_GX2_RT_MEMORY`), including the swapchain texture, loses what had
  been drawn before HOME.
* An application that runs ProcUI itself is covered too: the driver is told
  about HOME from inside `ProcUIProcessMessages()`. Its threads on core 2 keep
  running in the background, where what is said above applies to their calls.
  A GPU device cannot be created meanwhile.
* Only one GPU device can exist at a time.
* The SDL_GPU render driver (`SDL_RENDER_GPU`) is off by default on Wii U.
  Configure SDL with `-DSDL_RENDER_GPU=ON` to build it, and select it with
  `SDL_HINT_RENDER_DRIVER` set to `gpu`; otherwise the `gx2` renderer is used.
  Its shaders are precompiled in
  `src/render/gpu/SDL_render_private_shaders.h`; regenerate them with
  `src/render/gpu/build_shaders_wiiu.sh`.

Compute:

* **Hardware only:** Cemu does not execute compute shaders.
* Indirect draws and dispatches work, but the CPU reads their arguments when the
  command is recorded. Arguments written by compute make the CPU wait for the GPU
  at that point of the frame.
* Shaders are `.gsh` files with a compute shader, made by
  `CompileComputeShader()` of the `wiiu` branch of
  [lousyphreak/CafeGLSL](https://github.com/lousyphreak/CafeGLSL), which is
  experimental, built by
  `build-scripts/wiiu/build-cafeglsl-wiiu.sh` with a small patch of ours (without
  it, a shader with constant arrays cannot use uniform slot 0; this applies to
  vertex and fragment shaders built with that branch too). `glslcompiler` and `wiiu-shaderc` only build vertex and pixel
  shaders: use `build-scripts/wiiu/build-computec.sh` (see its README).
* Uniform buffers, sampled textures, read-only storage textures and buffers,
  and writable storage buffers and textures work. Uniform blocks 14 and 15 are
  reserved by the compiler.
* All resources of a kernel share one `binding` sequence, in this order:
  samplers, read-only storage textures, read-only storage buffers, writable
  storage textures, writable storage buffers. This is not the per-set numbering
  of SDL_gpu's SPIR-V convention. Uniform blocks are numbered apart.
* Writable storage textures work on mip levels, array layers and cube faces. A
  3D texture is bound as a whole volume (`image3D`).
* **A kernel cannot read what it writes:** a writable binding is write-only
  inside the dispatch. To update data, read it from another binding, or use a
  second dispatch. Parts of a buffer that a dispatch does not write keep their
  contents, unless it was cycled.
* No atomics. Shared memory and barriers work only as far as the compiler allows:
  work groups of up to 64 invocations, each writing its own entry of the shared
  array (see the README of the CafeGLSL `wiiu` branch). `gpu_suite` tests one
  such case, with a group of 64.
* Writable texture formats: all the ones SDL_gpu guarantees for storage, plus
  `R16G16_FLOAT`, `R32_UINT` and `R32G32B32A32_UINT`. The 8 and 16-bit integer
  and signed formats need our patch of the compiler.
* **Packed data is big-endian.** A `uint` written by a shader reaches memory with
  its most significant byte first, so 8 and 16-bit values packed into it come in
  the reverse order of a PC: `0xffff0000` read as `UBYTE4_NORM` is yellow, and
  two 16-bit indices in one word are swapped. 32-bit values are not affected.
  SDL_gpu has no way to say what a word holds, so the driver cannot correct it:
  do it in the shader.

  ```glsl
  uint bswap(uint x) { return (x >> 24) | ((x >> 8) & 0xff00u) | ((x << 8) & 0xff0000u) | (x << 24); } // 4 bytes
  uint swap16(uint x) { return (x >> 16) | (x << 16); }   // 2 values of 16 bits: indices, half floats
  ```
* Work groups run on waves of 64 invocations: a group smaller than that leaves
  the rest of its wave idle.
* Cost: each writable resource is copied by the GPU into the shader export
  buffer and back on every dispatch (`cycle` skips the first copy for the first
  dispatch of the pass), so large ones are expensive. The CPU does not wait for
  compute, except when it copies to or uploads over a buffer compute is using
  (a full upload with `cycle` over a buffer being written does not).

Read-only storage:

* **Hardware only for storage buffers:** Cemu does not execute the buffer fetch,
  so shaders that read a storage buffer only work on a console.
* A storage buffer is read as 32-bit words only: its size is rounded down to a
  multiple of 4 bytes.
* Writing storage-buffer shaders needs the `wiiu` branch of
  [lousyphreak/CafeGLSL](https://github.com/lousyphreak/CafeGLSL); the official
  release does not accept them
  (`build-scripts/wiiu/build-cafeglsl-wiiu.sh` builds it).
* Resources follow SDL_gpu's binding order in each stage: samplers, then storage
  textures, then storage buffers. A shader with a sampler binding outside that
  range fails to be created; storage buffer bindings cannot be checked, since
  the `.gsh` does not list them.
* A storage slot that the shader declares and that has nothing bound reads
  zeros, and the first such draw logs an error.

Hints:

* `SDL_GPU_GX2_RT_MEMORY` = `mem1` | `mem2`: where render targets go. It only
  applies to targets with one mip level and no depth slices; all others are in
  MEM2. Unset or any other value: the driver tries MEM1 (the 32 MiB of fast
  embedded memory) and falls back to MEM2 if there is none left. `mem2` never
  uses MEM1. `mem1` requires it: creating the texture fails if MEM1 is full.
  The hint is read each time a texture is created, and the last value set is
  kept if it is later unset.
* `SDL_GPU_GX2_FLIP_VIEWPORT` (default `1`): `0` turns off the viewport mirror,
  which leaves NDC with +Y down, as older versions of this driver did. It is
  read each time a command buffer is acquired; set it before the first one.
* `SDL_GPU_GX2_UBO_RING_KB`: size in KiB of each of the 3 regions of the
  uniform ring (64 to 32768, default 8192, that is 24 MiB of MEM2 in total).
  Lower it if the application does not push many uniforms per frame.
* `SDL_GPU_GX2_UBO_INVALIDATE` = `perpush` | `region` | `region_dcz`: how uniform
  memory is invalidated. The default is `region_dcz`, the fastest on hardware;
  `perpush` invalidates on every push and is needed on Cemu.

The driver's internal blit and mipmap shaders are pregenerated in
`src/gpu/gx2/blit*_gsh.h`. To regenerate them after changing
the sources in `src/gpu/gx2/shaders`, install `glslangValidator`, `spirv-cross` and
CafeGLSL, then run

```
GLSLCOMPILER=/path/to/glslcompiler SPIRVCROSS=/path/to/spirv-cross src/gpu/gx2/build_shaders.sh
```

The tool versions used are written at the top of each generated header.

`test/wiiu/gpu_suite` is a test suite for this driver. It builds as
`sdl3-wiiu-gpu.rpx` with the other Wii U tools (`SDL_WIIU_TOOLS`), runs about 100
scenes with self-checks (clear, indexed and instanced draws, uniforms, textures
and formats, depth and stencil, blending, copies, fences, mipmaps, array, 3D and
cube textures, orientation, read-only storage, compute, and the errors for the
unsupported features), and shows the
results on the TV and the GamePad. Any button moves to the next page. Some checks
are visual and are listed as skipped. Configure with
`-DSDL_WIIU_GPU_TEST_CEMU=ON` to run it on Cemu, which needs the uniforms to be
invalidated on every push. On Cemu the tests that read a storage buffer are
reported as skipped (hardware only), and the compute tests fail or are skipped
there. The shaders are pregenerated; see `test/wiiu/gpu_suite/build_shaders.sh`
and `build_compute_shaders.sh` to regenerate them.

## Input: touch and text

The GamePad's touch panel is an SDL touch device. SDL's own touch
to mouse conversion makes mouse events from it. The finger goes to the window
that is shown on the GamePad (the keyboard-focused one if it is), at the pixel
where it is drawn; a window that is not shown on the GamePad gets no touch.

`SDL_StartTextInput()` (and `SDL_StartTextInputWithProperties()`) shows the
system software keyboard on the GamePad when there is no USB keyboard (SDL's
`SDL_HINT_ENABLE_SCREEN_KEYBOARD`, default `auto`; set it to `1` to always show
it, `0` to never).
The confirmed text arrives as one `SDL_EVENT_TEXT_INPUT`; cancelling sends
nothing. The keyboard is drawn over the application's frames, so the
application must keep presenting while it is up. Options, as text input
properties: the standard `SDL_PROP_TEXTINPUT_TYPE_NUMBER` (number types give the
number pad, the `*_PASSWORD_HIDDEN` types hide the text),
`SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN` (word suggestions) and
`SDL_PROP_TEXTINPUT_MULTILINE_BOOLEAN`, and, as literal strings:

* `SDL.textinput.wiiu.initial_text`, `SDL.textinput.wiiu.hint_text`,
  `SDL.textinput.wiiu.ok_label` (strings, UTF-8)
* `SDL.textinput.wiiu.max_length` (number)

The language comes from the system settings. The Wii Remote pointer is not
supported. `docs/wiiu/hello/touch.c` builds as `sdl3-wiiu-touch.rpx`.

## Input: USB keyboard and mouse

A USB keyboard is an SDL keyboard (`SDL_HasKeyboard()`, `SDL_EVENT_KEYBOARD_ADDED`
and `_REMOVED` on hot-plug) and a USB mouse an SDL mouse. Several keyboards or
mice are merged into one device each; SDL sees one keyboard (ID 1, "USB Keyboard")
and one mouse (ID 1, "USB Mouse"). Both are hot-pluggable, and both belong to the
video subsystem (`SDL_INIT_VIDEO`).

* **Keyboard.** The OS reports USB HID usages, which are SDL's scancodes, so every
  key a HID keyboard has works as a scancode. Keycodes (`SDL_Keycode`) follow SDL's
  default US layout. Text (`SDL_EVENT_TEXT_INPUT`, while text input is active) is
  the character the OS makes for the key in the keyboard layout set in the system
  settings, so it is correct for other layouts too. A held key repeats as
  `SDL_EVENT_KEY_DOWN` with `repeat` set, and repeats its text. Ctrl, Left Alt and
  GUI combinations make no text; Right Alt does (AltGr).
* **Mouse.** Left, middle and right button, motion and the wheel. The OS has no
  mouse API, so the driver is a client of the HID library (boot protocol), and
  mice that only speak a vendor protocol are not seen. Motion is relative; SDL keeps
  the position and keeps it inside the window, starting in the middle. **No cursor is
  drawn** (SDL has no software cursor): an application that wants one draws it
  itself from `SDL_GetMouseState()`.
* **HOME.** While the application is in the background the queued events are
  dropped and held keys and buttons are released, so nothing sticks.

`docs/wiiu/hello/usbinput.c` builds as `sdl3-wiiu-usb.rpx`.
