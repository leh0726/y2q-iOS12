# iOS 12.4.1 (16G102) on SM-G986N — handoff notes (Mac)

> **2026-12-13: GPU acceleration works (Adreno 650, Mesa/freedreno, 60 Hz, no tearing — user confirmed).**
> The iOS 16 port's route: CoreAnimation draws through OpenGL ES (EAGLContext) and `libredwood-gl.dylib` (G986N-iOS
> `userland/src/eagl.c`) hands its calls to Mesa (`libOSMesa.8.dylib`, freedreno over the kernel's RedwoodGPU).
> - Built on the Mac for iOS 12.0: `y2q-iOS12/gpu/build.sh G986N-iOS WORKDIR` (work copy `gpu12/`). Mesa 25.0.7 +
>   G986N-iOS tools/mesa patches (CRLF! strip \r first); needs GNU bison 3.8 (built into gpu12/host; macOS bison
>   2.3 fails ir3_parser.y); meson in a venv. All imports exist in 16G102 (`gpu/check-imports.py`).
> - iOS 12 OpenGLES table: every stub's entry = iOS 16 offset + 0x20, context at +0x20, and
>   -[EAGLContext getMacroContextPrivate] returns table+0x20 — so CoreAnimation sees iOS 16's layout and eagl.c's
>   table is used unchanged (`gpu/glslots12.py` → `gpu/eagl_slots12.txt`).
> - iOS 12 CA writes half constants as `1.h`; Mesa refused 4 fragment shaders. eagl.c's my_glShaderSource now
>   blanks an `h` suffix after a number.
> - bb12.c: with boot-arg `gl=1` dlopens /redwood/lib/libredwood-gl.dylib (Metal stays nil: accel=0).
> - Tearing: bb12 memcpy's CA's surface at SwapEnd, before the GPU is done (the kernel's RedwoodWaitsForGPU wait
>   covers only the surface it gets) → `glwait=1` (glFinish per frame; frames 2-9 ms). Stutter: panel got 30 fps
>   with `fb_autorefresh=0` → `fb_autorefresh=1` (60 fps; panel off and brightness still work — user checked).
> - Boot-args added: `gpu=1 gl=1 glwait=1 fb_autorefresh=1`. Ramdisk `g986n-run/userland/root12-gl.apfs` (media6
>   + libOSMesa + libredwood-gl + new bb12; manifest `y2q-iOS12/root12/root12-gl.manifest`). Boot partition:
>   `out/y2q-autoboot12-gpu.img` sha256 662a1bab… (written 2026-12-13). USB test: `gpu12/run-gl.sh`
>   (FB_AR=, EXTRA=). glshaders=1 logs every shader.
> - Wi-Fi (next): kernel brings BCM4375 up, firmware 18.41.117, scan hears APs; nothing joins (no fw/network)
>   and wifid/Settings do not see the radio.

> **2026-12-09 (later): whole storage, kept /var, Korean, power off.** The phone has NO Android partitions left
> for data: GPT entry 37 (userdata) zeroed, darwin (entry 38, sda38) = LBA 3015168..62458874 (59443707 blocks,
> ~228 GiB); table in `g986n-run/gpt-big-20261209/gpt-{head,tail}.new`, before it `before-*.bin`. Odin restores
> Android (whole firmware incl. PIT).
> - darwin's bounds are hard-coded in kernel and loader, patched: kernel `ios12/kernel/...noaging.mmio.big`
>   (movz/movk at 0x4ed6dc/0x4ed6e4: blocks 59443707, first 3015168) and `g986n-run/xnuloader/loader-big.efi`
>   (u64 at file 0xb550/0xb558 = 3015168, 62458874). `mk-autoboot12.py` takes `LOADER=file` for loader.efi.
> - /var kept between boots: HFS+ (journaled, case-sensitive, "Data", 219 GB) on `/dev/ufs_darwin_data`
>   (darwin from block 2042368), boot-args `ufs_write=1 var_hfs=ufs_darwin_data`. Made with newfs_hfs on a
>   sparse file (`gpt-big-20261209/data-hfs.raw`), only its 4 written extents copied (`tools/install-big12.sh`,
>   `ONLY=data` to redo them). `tools/hfs-head.py` reads the volume header (`tools/twrp-check-sys12.sh` reads it
>   from TWRP; WRITE_SYS=1 also rewrites the system image). Checked: writes reach the flash, clean unmount bit set
>   at shutdown, language setting survives reboots. Do not set var_store=1.
> - Korean: system12 had been stripped to en/Base/English/en_GB (select-system.py, for RAM). ko/ko_KR .lproj
>   (2432 entries, 7.2 MB) copied back from rootfs.dmg into system12-tree + manifest (old manifest:
>   `system12-flash.manifest.en-only`); system12-flash.apfs now 548176 blocks, sha256 c4b56e39…. Other
>   languages: same way. Korean keyboard not checked.
> - Power off: launchd's reboot(RB_HALT) hung in reboot_kernel's `vfs_unmountall(system)` (the read-only
>   system/md volumes; the data volume is unmounted in the earlier non-system pass). Found with a trace kernel
>   that sends halt_log_enter/printf to `loader_log_line` (kernel printf reaches the live `xl log` only when the
>   kernel returns!). Kernel `...mmio.big.poweroff` (11 bytes vs .big): nop the system vfs_unmountall call
>   (0xfffffff00785cbb8), skip the swap-file-thread wait (cbz at ...ca2c -> b), nop if_down_all (...cc80).
>   Then halt_all_cpus -> loader_return_power -> loader powers off ("the kernel asked for the phone to be turned
>   off: off"). Tested over USB and from the flash boot (user: phone turns fully off). Settings shows
>   235 GB capacity (the data volume, 235115884544 bytes).
> - Boot partition = `g986n-run/out/y2q-autoboot12-off.img` (sha256 2ea6da3f…): .poweroff kernel, loader-big,
>   root12-media6, flashboot12, cmdline as before + `ufs_write=1 var_hfs=ufs_darwin_data`.
> - Keyboard drawn as a home-button iPhone's: the loader's product node had no `home-button-type` (UIKit's
>   _hasHomeButton / MG HomeButtonType read it). `xnuloader/loader-big-hb.efi`: the product table's
>   `hearingaid-low-energy-audio` entry renamed (string at file 0xcd78) to `home-button-type`, value u32 2
>   (blob at file 0xb8b0 + 0x80). Table of product properties: 61 rows of {char *name, u32 off, u32 len} at
>   file 0xba30, values at 0xb8b0 (artwork-device-subtype is there already = 2436).
> - Power key start right after a real power off turned the phone off again: UEFI's PmicDxeLa.efi repeats
>   XBL's long-press check (same bug as WoA, woa/pmicpatch/README.md). `PMIC_FIX=1 mk-autoboot12.py` NOPs its
>   two shutdown calls inside the FD's LZMA section (recompressed smaller, padded to the old size).
> - Boot partition now `g986n-run/out/y2q-autoboot12-hb-pmic.img` (sha256 6705d5b3…) = the -off image +
>   loader-big-hb + PMIC_FIX. Results on the phone: see below / not yet confirmed at writing.
> - USB test runs: `xl ramdisk` is refused while the loader still finishes a run ("a run is in progress"):
>   retry until it says uploaded, or the kernel boots without its md0 and panics (exec /sbin/launchd errno 2).

> **2026-12-09: iOS 12 boots by itself, from the flash.** GPT restored to the pre-merge table (darwin back:
> entry 38, LBA 28904192..62458874, GUID ED95D4DA-..., exactly what kernel + loader hard-code; only GPT blocks
> 1, 3 and the backup's 62458876, 62458879 written, from `g986n-run/gpt-merge-20261122-095011/gpt-{head,tail}.bin`;
> the table read before it is in `g986n-run/gpt-now-20261209-144337/`). Android's userdata is cut back to 98 GiB and
> its f2fs is broken (it was 226 GiB): the user will reflash everything with Odin to go back to Android.
> - darwin blocks 0..547159 = `g986n-run/userland/system12-flash.apfs` (sha256 1a0cf25e…, read back): system12
>   unpacked (`ios12/system12-tree`, `ios12/system12-flash.manifest`) with /private/preboot added and
>   /sbin/launchd = launchd.ios (Apple's), repacked with mkapfs -z, volume "System".
> - RAM part: md0 = `userland/flashboot12.apfs` (4 MB, volume "Boot": stage0 from system12 as /sbin/launchd,
>   dirs redwood dev flash Cryptexes/{OS,App}; `ios12/flashboot12` + manifest), md1 = root12-media6.
>   root12's init with `root_apfs=ufs_darwin` mounts darwin on /flash, binds, switch_root (old root to
>   /private/preboot). Its FAIL lines (synthetic /redwood, launchd jobs, staged apps, OS/App cryptex) are iOS 16
>   leftovers and harmless.
> - Boot partition = `g986n-run/out/y2q-autoboot12.img` (sha256 e6e8cd50…), made by
>   `g986n-run/tools/mk-autoboot12.py KERNEL RAMDISK RESIDENT CMDLINE` from out/y2q-usb-loader.img (same shim, FD,
>   DTB, loader.efi; payload without "usb"). Starts iOS after 2 s; a volume key in those 2 s = USB commands.
>   USB runs then: `xl ramdisk userland/flashboot12.apfs` + XL_RAMDISK=root12-media6 + `ufs=2 ufs_native=1
>   root_apfs=ufs_darwin` (or the old RAM way with system12.apfs). Back to the USB-only loader: write
>   out/y2q-usb-loader.img from TWRP (`xl restore-boot`).
> - Fast storage: `ufs_native=1` (kernel's own UFS transfer list, 31 reads in flight, read-only whitelist).
>   Bench (`ufs_bench=1` / `ufs_native_bench=1`, return to the loader; need a root, e.g. flashboot12 resident):
>   loader 4 KB 33 MB/s, 1 MB 852 MB/s; native 4 KB 343 MB/s (84k reads/s), 32 KB+ 1117-1122 MB/s, 0 errors.
> - (superseded above: /var is now kept on the flash; darwin and the boot image changed.)
>
> **2026-12-08 (superseded by 12-09 above): back on the iOS 12 USB workflow.** Stock firmware had been reflashed; its boot partition is
> saved in `backup/boot-20261208/boot-stock-current.img` (sha256 29fde3a1…, verified) — use THAT to go back to
> Android (`xl restore-boot`). The boot partition now holds `g986n-run/out/y2q-usb-loader.img` (sha256
> 5e3cd358…): out/y2q-boot.img's shim + UEFI FD + DTB + ramdisk with the payload rebuilt from the current
> xnuloader/loader.efi + usb=1 (prebuilt/uefi is missing on the Mac, so mkxnuimg.py cannot build it).
> It waits for USB commands at every boot, no volume key needed. NEVER write out/y2q-autoboot.img again:
> its cmdline has `root_apfs=ufs_darwin ufs_write=1`, and darwin's old blocks are Android's userdata now.
> No darwin partition exists; the iOS 12 runs need none (root = system12.apfs in RAM).
>
> **2026-11-22: the phone is back on Android.** Boot partition rewritten from
> `backup/G986NKSS8IYC2/boot.img` (sha256 050622e5…, read back), and the GPT restored: darwin (entry 37,
> 128 GiB) removed, userdata (entry 36) back to LBA 3015168..62458874 as before the port
> (`g986n-run/tools/userdata-merge.py`; the table before the change is in
> `g986n-run/gpt-merge-20261122-095011/gpt-{head,tail}.bin`). The iOS volume that was in darwin is gone.
> Android's boot did NOT grow the f2fs (contrary to userdata-carve.py's note); it was grown from TWRP
> with Android's own binary: mount /dev/block/mapper/system ro, then
> `LD_LIBRARY_PATH=<sys>/system/lib64 <sys>/system/bin/resize.f2fs /dev/block/sda37` (/data unmounted):
> 98.76 → 226.76 GiB, valid blocks unchanged. fsck's quota-file warning was there before and after.
> To run iOS again: recreate darwin (ref/G986N-iOS/tools/userdata-carve.py), install the volume, and
> `xl install-autoboot` from TWRP — or use the USB runs below, which need only the loader on the boot partition.

The Windows/WSL sources of the iOS 12 work were lost (PC formatted, never pushed; GitHub
leh0726/G986N-iOS stops at 2026-10-25). What survives and works: the built kernel
`g986n-run/xnu-src/.../mach.development.bcm2837` (19 Nov, has the iOS 12 compat boot-args),
`g986n-run/userland/root12.apfs` and `system12.apfs`.

## Mac setup (done 2026-11-21)
- MacPorts: `android-platform-tools coreutils flock` (Homebrew no longer supports Intel Macs).
- `g986n-run/xl`: `#!/usr/bin/env bash` (needs MacPorts bash; macOS bash 3.2 cannot parse it),
  gtimeout fallback, `wc -c` instead of `stat -c`, and `XL_KERNEL=FILE` to run another kernel.
  The Windows original is `xl.win-bak`.

## How to run (phone in the loader's USB mode: reboot, volume up within 2 s)
```
cd g986n-run
XL_DEVICE=y2q ./xl ramdisk userland/system12.apfs        # once per phone boot (2.1 GB, ~100 s)
XL_DEVICE=y2q XL_KERNEL=../ios12/kernel/mach.development.bcm2837.noaging \
  XL_RAMDISK=userland/root12-media2.apfs XL_SECS=99999 \
  XL_CMDLINE="cpus=8 bootcpu=7 touchscreen=1 max77705=1 wifi=1 allow_legacy_mach_msg=1 old_spawn_args=1 task_exc_guard_default=0 old_sandbox=1 accel=0 surface12=1 mp_guard_fatal=0 ipc_control_port_options=0 syscfg_stub=1" \
  ./xl run
```
Everything here lives in RAM only; nothing is written to the phone's flash.

## What was found and changed (2026-11-21)
1. Logo blinking = SpringBoard abort loop: `-[MPAVEndpointRoutingDataSource setRoutingContextUID:]`
   got nil because **mediaserverd had no LaunchDaemon plist** in root12.apfs. Fix: Apple's own
   `com.apple.mediaserverd.plist` from the 16G102 IPSW (with StandardOut/Err to /dev/console,
   as mkjobs.py does) → `root12-media.apfs`.
2. mediaserverd then crashed on start: `+[BWCoreImageFilterRenderer prewarm]` (Celestial) →
   `+[CIContext contextWithOptions:]` → EAGL is nil (HDR.videoprocessor "couldn't create the
   eagl context") → null+0x200 in CoreImage. Fix: `ios12/inject/nowarm.c`
   (`libredwood-nowarm.dylib`, built SDK-less with Mac clang + tiny .tbd stubs) makes prewarm a
   no-op, loaded through `/etc/inject.conf` → `root12-media2.apfs`.
3. Kernel panics in kern_memorystatus.c (DEVELOPMENT asserts, lines 2128 / 1911 / 2138): iOS 12
   userland uses jetsam priority 10/20 differently from iOS 16's aging bands. `assertions=0` does
   not work in this kernel. Fix: kernel copy with `system_procs_aging_band` and
   `applications_aging_band` initial values set to 0 (macOS's setting; file offsets 0xbc8674 /
   0xbc8678) → `ios12/kernel/mach.development.bcm2837.noaging`.
   Result: **the Setup "Hello" screen appears.**

4. Mass restarts of backboardd/assertiond/notifyd = jetsam ("killing_idle_process ... vm-pageshortage"):
   every daemon sat in band 0 because `com.apple.jetsamproperties.D22.plist` was missing (mkjobs.py
   DENYs "jetsamproperties"). Added Apple's D22/D221 files to /LaunchDaemons with only JetsamPriority,
   ExecuteAllowed, EnablePressuredExit, EnableTransactions kept — the full file (System Override
   KernelHighWaterMark etc.) makes launchd.ios assert (ENOTSUP, launchd + 123240) and the kernel panic.
   Boot-args `kern.jetsam_critical_threshold=1 kern.jetsam_delta=1` added too.
5. Activation/Setup: `ios12/inject/sb12.c` (`libredwood-sb12.dylib` in SpringBoard) = inject_sb.c's
   activation answer (-[SBLockdownManager _setupActivationState] → _state@+8 = 2) and
   -[SBSetupManager _setSetupRequiredReason:] → 0, same offsets in 16G102. Also prints pc/lr/frames on
   SIGTRAP. → `root12-media3.apfs`. Result: **lock screen shows** (2026-11-21).

Current run command (2026-12-09): as above with
`XL_KERNEL=../ios12/kernel/mach.development.bcm2837.noaging.mmio XL_RAMDISK=userland/root12-media6.apfs` and
`kern.jetsam_critical_threshold=1 kern.jetsam_delta=1 fb_autorefresh=0` appended to XL_CMDLINE
(see 16 for why each). media5 + the plain noaging kernel is the last state without the panel work.

6. SpringBoard trap in +[SBFStaticWallpaperView imageByScalingImage:withScaleFactor:needsLuminanceTreatment:]
   (CFRelease(NULL) when the bitmap context cannot be made): sb12.c returns the image unscaled.
7. **IOSurface leak fixed**: CoreAnimation reuses a frame's surface only when
   IOMobileFramebufferSurfaceIsReplaceable() says yes; 16G102 asks the kernel with framebuffer
   selector 49, which the driver does not implement, so it was always "no". `inject/bb12.c`
   (libredwood-bb12.dylib in backboardd) patches the exported wrappers SwapSetLayer / SwapEnd /
   SurfaceIsReplaceable in memory (vm_protect with VM_PROT_COPY works on this kernel) and answers
   "replaceable unless on screen". backboardd/SpringBoard then stay up (one pid each).
8. **Touch**: `inject/touch12.c` (same dylib) = inject.c's virtual digitizer for iOS 12:
   IOHIDVirtualServiceClientCreate(client, props, 5 callbacks w/o version, target, refcon), samples
   from /dev/redwood-touch. Do not remove/re-make the service (16G102 never sets
   DeviceOpenedByEventSystem; removing it kills backboardd). CF calls must not run in the dylib's
   initializer (malloc recursion crash) — they run in the input thread after 3 s.
   → `root12-media4.apfs` (inject.conf: nowarm→mediaserverd, sb12→SpringBoard, bb12→backboardd).
9. backboardd crash (bad access at 0 on thread "com.apple.coreanimation.asynchronous"): a CA timer job
   (QuartzCore 0x1852f5634 unslid) uses MTLCreateSystemDefaultDevice() = nil. bb12.c turns its
   `ldr x0,[x0]` at +0x14 into `b +0x14` (checked against the expected words first).
10. Screen froze at every touch: SpringBoard's haptic feedback asks mediaserverd's haptic server
    synchronously, which never answers ("[hcln] Sync call to server timed out", 2 s each). sb12.c:
    -[UIDevice _feedbackSupportLevel] → 0.
11. **Flicker fixed** (2026-11-21): the driver copies a swap to the panel later, from its own thread, while
    CoreAnimation was already drawing the next frame into the same surface (half-drawn frames, black
    bands). bb12.c now never gives the driver CoreAnimation's surfaces: at SwapEnd the frame is memcpy'd
    into a ring of 3 surfaces of ours (per layer) and those go to the driver; CA's own surfaces are
    replaceable as soon as their swap is copied. backboardd's plist also has CA_DISABLE_DIRTY_REGIONS=1,
    CA_DISABLE_ASYNC=1, CA_DISABLE_ASYNCHRONOUS=1 (added while hunting this; may no longer be needed).
    Every boot shows the Apple logo with a progress bar (data migration, /private/var is empty) first.

12. Black frame at every application launch/return (seen with rec_secs recording: launch zoom, then
    black 0.05-0.3 s): iPhone X snapshots are ATX (ASTC), which the software renderer cannot draw. sb12.c
    = inject_sb.c's +[XBApplicationSnapshotManifestImpl _outputFormatForSnapshot:] → JPEG/PNG (not yet
    confirmed on the phone).

Debugging the screen: `rec_start=S rec_secs=N` in XL_CMDLINE records every frame the driver shows
(1/3 resolution); after `xl stop`, `XL_REC_KEEP=1 ./xl recording` leaves logs/recording.raw (RWREC003;
tools/recording.py copied from the ref repo; ffmpeg is not installed, so analyse the raw file in Python).

13. **Black screen when scrolling stops — fixed (2026-12-08)**: a swap timeline from bb12.c (mach ticks)
    against a kernel recording showed the black frames came with NO swap of backboardd's, ~45 ms after
    the swaps paused. CoreAnimation calls IOMobileFramebufferSetIdleBuffer (CA's surface, repeatedly);
    the port's kernel shows that buffer when the swaps stop, and it is black. bb12.c patches the export
    to do nothing (logged): 32 black frames in 30 s before, 0 after.
    Same build drops CA_DISABLE_DIRTY_REGIONS / CA_DISABLE_ASYNC(HRONOUS) from backboardd's plist (they
    made the software renderer redraw everything on one thread: lag); with the copy-to-our-surfaces ring
    they are not needed. bb12.c also hooks SwapCancel (never called in the tests).
    → `root12-media5.apfs` (current).
14. "Black from the start, nothing works" after 13 = auto-lock: backboardd set the backlight factor to 0,
    CA cleared layer 0 and stopped swapping, and nothing could wake it. touch12.c now also makes a
    "Redwood buttons" virtual service (consumer page 0x0c/0x01): the kernel's buttons driver (on by default
    with touchscreen=1) posts side/volume keys on /dev/redwood-touch (types 4/5) → keyboard events; and,
    as inject.c does, a touch while "TouchDetectionMode" is 0xfe (display off) becomes a side-button press.
    `xl stop` while the display is off has twice rebooted the phone (system image must be uploaded again).
    16G102's backboardd never sends TouchDetectionMode, so tap-to-wake uses `redwood_display_off` (bb12.c:
    set when CA sets layer 0 to no surface, cleared when a surface comes back). Confirmed: tap wakes,
    side/volume buttons work.
15. Display "off" is only a black frame: the panel stays on and refreshing. The kernel has no DSI command
    path (no 0x28/0x10 display-off/sleep-in, no 0x51 brightness; the iOS 16 README lists "Brightness/
    Display Off" as not working). `fb_dark=1` changed nothing visible. A real off needs DSI command TX
    added to the kernel binary (source lost), hooked from bb12.c's display_off transitions.
16. **Real panel off (2026-12-09, works: confirmed off and back on).**
    - Kernel `ios12/kernel/mach.development.bcm2837.noaging.mmio` (made by `ios12/kernel/mmio-patch.py`
      from the noaging kernel): IOMobileFramebuffer user client selector 120, scalars [op, addr, value]:
      op 2 = ml_io_map(page, len) → kernel VA, op 0 = read32, op 1 = write32 (+ read back). Never unmap
      (ml_io_unmap panics: "permanent VM map entry"); bb12.c caches 16 page mappings.
    - bb12.c sends DSI commands itself through the command DMA of DSI0 (0xae94000; Linux dsi.xml.h offsets
      + 4, copy in `ios12/ref/dsi.xml.h`): packet word in the boot loader's buffer 0x9b07f000 →
      DMA_BASE 0x48, DMA_LEN 0x4c, TRIG_DMA 0x90=1, CMD_DMA_DONE = INTR_CTRL 0x110 bit 0. Packet word =
      [cmd, param, data type, 0x80 last | 0x20 ack/read]: short write 0x80050000|cmd, 1-param
      0x80150000|param<<8|cmd, read 0xa0060000|cmd (answer in RDBK_DATA 0x6c, e.g. 0x219f0018 = type 0x21,
      value 0x9f). Needs boot-arg `fb_autorefresh=0`: with MDP autorefresh on DSI stays busy (status0 7).
    - The panel (AMB622NP01) takes and ACKs display off/sleep in (0x28/0x10) and IGNORES them (power mode
      0x0A still 0x9f), with or without frames flowing. It does take writes: brightness 0x51 reads back
      via 0x52 — but rules only with BCTRL on (0x53 = 0x20; 0x54 reads 0 at boot, 0x51 reads 0 while the
      screen is bright: the boot loader sets brightness the Samsung way).
    - So off = 0x53←0x20 then 0x51←0 (OLED gives no light); on = 0x51←0xff then 0x53←0 (back to the
      boot loader's brightness). `panel_power()` in bb12.c, called on redwood_display_off transitions.
      `panel_verbose=1` logs every DSI step; `panel_test()` is the old test (unused now).
    - Same path can drive the brightness slider (0x51, 8-bit value accepted; long 2-byte write kept only
      the first byte) — not done yet.

## Open
- Idle flicker (solved by 13): on the lock screen (live wallpaper animating, ~13 frames/s) one swap showed all black
  and no swap came for 2.9 s. backboardd's CoreAnimation frames were not black (bb12.c checks), so it is
  a layer setting (background colour / layer hidden / idle buffer) or the kernel. Kernel has an
  iOS-12-only boot-arg `fb_dark` (not in the iOS 16 source) — meaning unknown.
- Brightness: done (bb12.c hooks -[BrightnessSystem setProperty:forKey:] "DisplayBrightness" → 0x51 = 2+253v²,
  sent from a dispatch job, newest value only). Control Centre's slider follows; Settings' slider thumb itself
  lags (Preferences' main thread; its brightness calls come 2-3 per drag) — likely software rendering (accel=0).
  `ios12/inject/sampler.c` (main-thread stall sampler, not built/injected yet) is for finding out.
- The picture fills only the top-left 1125x2436 (iPhone X) of the 1440x3200 panel. CoreAnimation knows
  CA_LCD_WIDTH / CA_LCD_HEIGHT / CA_MAIN_DISPLAY_SCALE; not tried yet.
- **IOSurface leak (solved by 7; kept for the record)**: kernel says `MiniIOSurface: no memory ... (313 surfaces,
  3354 MB in use)`; the framebuffer stats say every frame comes in a NEW surface ("none twice", 136 made,
  0 freed) and they are only freed when backboardd dies. iOS 12 releases a surface with
  IOConnectCallMethod selector 1 (decoded from IOSurface`IOSurfaceClientRelease helper), which the
  iOS 12 mode of the driver does handle — so the likely culprit is CoreAnimation never reusing a
  surface because it looks "in use" (the use count in the shared page / swap completion of
  MiniIOMobileFramebuffer, whose iOS 12 selectors 15/17/22/27/33/49/50/55/57/68 are "not implemented").
  The iOS 12 code of these drivers is in the lost sources; only the binary kernel is left.
- Touch: the kernel driver works (touchscreen=1: "65 events, 4 touches"); whether backboardd takes the
  HID service is not checked yet — needs a UI that stays up first.
- mediaserverd still dies once at start (libxpc `xpc_connection_send_message` with a null
  connection, from DeviceManagement; UserEventAgent dies at the same place) and once by SIGTRAP.

## Tools (ios12/)
- `fetch12.py` — one member of the 16G102 IPSW by HTTP range (`-l` lists). `rootfs.dmg` = the
  iOS 12 root volume, `dsc_arm64` = its dyld shared cache.
- `ios12cat.py ls|cat|tree IMAGE PATH` — apfs.py for the iOS 12 volume (unhashed dir records).
- `unpack_apfs.py IMAGE DIR MANIFEST` + `mkapfs.py -z --plain fw -o OUT redwood=DIR,manifest=M`
  round-trips root12.apfs (checked: same files, modes, links). `root12/` is the unpacked tree.
- `symbolicate.py` / `objcnames.py CACHE SLIDE ADDR...` — name crash addresses (exported/local
  symbols; ObjC methods for `<redacted>` code).

## 2026-12-13: Wi-Fi, Safari, full system image, keyboard, charging, haptics

- **Wi-Fi** (`inject/wifi12.c`, inserted into `wifid`). The kernel's brcmfmac (BCM4375), the RedwoodWLAN service
  and the apple80211 ioctls come from the iOS 16 port. 16G102's wifid differs: it finds its device with
  `IOServiceMatching("IO80211Interface")` and `IOObjectConformsTo(svc, "IO80211Interface")` (both patched to
  accept RedwoodWLAN); its SCAN_REQ (type 10) is 2516 bytes (128 channels at 0x48) against the kernel's 5456,
  and SCAN_RESULT (11) / CURRENT_NETWORK (103) are 152 bytes with the IEs behind a pointer at 0x90 (length at
  0x8a) against the kernel's 1164 with the IEs inline at 0x8c; `ioctl` is patched to translate. ioctl and
  vm_protect share a page in libsystem_kernel: the patcher calls the mach trap (-14) itself.
- **Status bar Wi-Fi icon** (`inject/sb12.c`). -[SBStatusBarStateAggregator _updateDataNetworkItem] shows Wi-Fi when
  the primary subscription's dataConnectionType is 12 and isProvidingDataConnection. Type 12 is set by
  -[SBTelephonyManager _updateWifiState] (Wi-Fi powered, primary, associated), which wifid's link events never
  trigger here; a 5 s main-queue timer calls it. isProvidingDataConnection is CommCenter's, absent: a Wi-Fi type
  counts as providing. (Posting SBWifiManager notifications or calling _updateDataNetworkItem directly from
  the timer threw inside SpringBoard: respring.)
- **Safari** (`inject/webkit12.c`). WebCore::IOSurface::convertToFormat uses IOSurfaceAcceleratorCreate (NULL:
  no scaler) and adds its NULL run-loop source (bad access at 0x60). IOSurface's accelerator calls go through
  a function-pointer table in its __DATA (unslid 0x1bafedce0: +0xf8 Create, +0x118 GetRunLoopSource, +0x28
  Transform); they are replaced with a fake scaler that refuses to transform. Look them up in IOSurface's own
  handle: IOSurfaceAccelerator.framework exports the same names. App code pages cannot be patched (SIGABRT).
  Any library inserted into MobileSafari made _SFSafariContainerPath's dispatch_once block throw; its answer
  is pre-filled (token 0x1bb08e148 = ~0, value 0x1bb08e130 = HOME).
- **Boxes instead of letters** on web pages: system12-flash.manifest lacked ~96k of Apple's files (framework
  resources). `tools/make-full-manifest.py` → `system12/system12-full.manifest` (197,446 entries, 935,083
  blocks, sha256 c3f81427...).
- **iPhone X keyboard**. UIKit draws it when -[UIDevice _hasHomeButton] is NO, i.e. MobileGestalt's
  HomeButtonType (JwLB44/jEB8aFDpXQ16Tuw) is 2, read from `IODeviceTree:/buttons` home-button-type (the earlier
  /product entry is never read). The loader's root node `defaults` (one property, kern.vm_compressor = 2)
  becomes `buttons` / `home-button-type` (patch-loader.py). The kernel asserts on a missing /defaults
  (pmap: `err == kSuccess`, instant reboot): its four "/defaults" lookups now read "/chosen" (patch-kernel.py),
  and vm_compressor=2 is a boot-arg. MobileGestalt's cache on /var
  (systemgroup.com.apple.mobilegestaltcache/.../com.apple.MobileGestalt.plist) keeps old answers:
  wifi12.c removes it when the device tree and MobileGestalt disagree (takes effect at the next boot).
- **Slow switches and sliders**. -[UIDevice _feedbackSupportLevel] is 2 when MobileGestalt gqDnklGQnpv5ilgh5uHckw
  (/product/haptics has `closed-loop`); then every UISwitch/UISlider asks mediaserverd's haptic server, which
  never answers (2 s timeout each). The loader's `closed-loop` became `no-haptics` (MobileGestalt hashes
  property names: base64(md5("MGCopyAnswer" + name))[:22]), plus the cache removal above.
- **Charging** (`inject/bb12.c`). The kernel's max77705 driver only reads. With a cable: CHG_CNFG_00 (0xb7) = 0x15
  (charger + buck, watchdog on), CHG_DETAILS_01 (0xb4) low nibble 0xb = off, watchdog expired. backboardd drives
  the bus itself (GPIO28 SDA / GPIO29 SCL, open drain, through the MMIO selector) and every 30 s writes
  CHG_CNFG_06 (0xbd) WDTCLR = 01 → state 1 (fast charge). At the firmware's 500 mA the phone still used more
  than came in; CHG_CNFG_02 (0xb9) [5:0] = 0x1e (1500 mA) and CHG_CNFG_09 (0xc0) = 0x3c, re-applied whenever a
  cable change resets them. The battery current (fuel gauge 0x36, reg 0x0a, 156.25 uA) is logged.
- **Speaker**: not started. The kernel's audio code (adsp/sound/speaker) is the POCO X5 Pro's; the S20+ needs its
  own DSP firmware load, services and amplifier setup.
