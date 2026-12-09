# Launcher v2 (Homebrew Launcher `.3dsx`)

`sd:/3ds/ios3ds.3dsx` is the app you start from the Homebrew Launcher. It is
not ios3ds itself: it prepares the SD card, swaps `boot.firm` and reboots into
the ios3ds payload. The safety model is unchanged ([real-hardware.md](real-hardware.md)
§4): only renames on the SD card, never NAND.

v2 adds a legacy-iOS interface, touch input, an Info page, an updater and
optional multi-boot. The theme is **iOS 6 Slate & Felt**: deep slate
pinstripes, a stitched brown felt dock, glossy slate/green/purple/gold disks
and iOS 6 blue buttons.

## Screens and controls

The same 320x240 canvas is drawn on the top and bottom screens. The top screen
is centred with the 3DS bezel on the sides; the bottom screen is the touch
surface, so touch coordinates map 1:1.

| Input | Action |
|---|---|
| Touch a disk tile | select it; tap the selected tile again to boot |
| Touch `Launch ...` | boot the selected disk |
| Touch `Update` / `Info` | open that page |
| Touch `< Back` | return to the home screen |
| Swipe the Info page | scroll the list |
| **A** | boot (home) / check for updates (Update page) |
| **B** | back; on home it does nothing |
| **START** | leave the launcher |
| **Y** | restore Luma if a previous launch left `ios3ds/luma.firm` |
| **X** | rescan the SD card |
| **SELECT** | open Info |
| **R** | open Update |
| **D-pad left/right** | select a boot target |
| **L** | back to home from Info/Update |

The status bar shows the launcher name, `iOS 4.2.1`, the clock and the
battery. The home screen always boots **iOS 4.2.1 from `sd:/ios3ds/`** unless
you pick one of the optional slots.

## Info page

Shows the launcher version, channel and git commit, the payload version read
from `ios3ds/ios3ds.firm`, whether the main disk and the extra rootfs slots
are present, whether the Wi-Fi and camera `.code` files have been copied, the
Luma swap state, the licence and the project URL.

## Updater

The build channel decides what is checked:

| Build | Compiled with | Update check |
|---|---|---|
| release | `make launcher CHANNEL=release` or the release workflow | newest GitHub **release** tag vs. this build's tag |
| main | `make launcher` (default) or a normal CI push | newest `main` **commit** SHA vs. this build's commit |

The release workflow calls `build.yml` with the version, so release zips get
the release channel automatically; ordinary pushes and pull requests build
the main channel.

Opening the update page runs a check once; **Check Now** runs it again. It has
**Check Now** and, for a release with a `.zip` asset, **Download**. The downloaded zip is written to
`sd:/ios3ds/updates/<asset>.zip`; a `.3dsx` cannot install a release zip by
itself, so install it from a PC as usual. main-channel builds have no release
zip, so only the check is offered.

The 3DS system root store is old. If TLS verification fails, the launcher
retries once with server verification disabled (the request is still over
TLS). A custom endpoint can be set for testing/self-hosting in
`sd:/ios3ds/update-url.txt`:

```text
release=https://example.invalid/latest.json
main=https://example.invalid/commit.json
```

or a single `https://...` line used for both channels. The JSON fields read
are GitHub's: `tag_name`, `name`, `browser_download_url` for releases and
`sha`, `message` for commits.

## Multi-boot: three optional root filesystems

The main install stays exactly where it was:

```text
sd:/ios3ds/boot.cfg          main configuration (4.2.1)
sd:/ios3ds/rootfs.hfs        main iOS disk
```

Three optional extra disks are supported. They appear as **Rootfs 2/3/4** on
the home screen and are dimmed when absent.

### A) Rootfs-only (simplest)

Put a second 4.2.1-compatible root filesystem here:

```text
sd:/ios3ds/rootfs-2.hfs      slot 1
sd:/ios3ds/rootfs-3.hfs      slot 2
sd:/ios3ds/rootfs-4.hfs      slot 3
```

Selecting one changes only the `rootfs=` line in `ios3ds/boot.cfg`. The
kernel, device tree, shim and boot-args stay those of the main install, so the
disk must match the installed ios3ds kernel (for the normal install: 4.2.1).

### B) A complete second build

For a different iOS version (4.1/3.1.3/2.2.1) you need its own kernel, shim
and device tree too. Copy a complete `ios3ds/` build into a slot directory:

```text
sd:/ios3ds/slots/1/boot.cfg
sd:/ios3ds/slots/1/kernel.bin
sd:/ios3ds/slots/1/devtree.bin
sd:/ios3ds/slots/1/shim.bin
sd:/ios3ds/slots/1/gpu.bin
sd:/ios3ds/slots/1/fakeio.bin
sd:/ios3ds/slots/1/rootfs.hfs
sd:/ios3ds/slots/1/name.txt      optional label, first line
```

`slots/2/` and `slots/3/` work the same way. When the slot is selected the
launcher copies its `boot.cfg` over `ios3ds/boot.cfg` and rewrites the
`kernel=`, `devtree=`, `shim=`, `rootfs=` and `load=` paths from
`0:/ios3ds/...` to `0:/ios3ds/slots/N/...`, so a normal build tree can simply
be copied in. The slot's own `ios=`/feature lines (for example a 3.1.3 or
2.2.1 build) then apply.

The main configuration is saved once as `ios3ds/boot.cfg.main`; choosing
**iOS 4.2.1** restores it. The selected slot is written to
`ios3ds/active-slot.txt`. All slots share `ios3ds/ios3ds.firm`, the Wi-Fi
firmware and the camera `.code`; only the boot configuration and the files it
names are switched.

> Multi-boot does not bypass the iOS-version rules. 4.1, 3.1.3 and 2.2.1 are
> still experimental and must be built with their own IPSW; see
> [other-versions.md](other-versions.md).

## Building

```sh
make launcher                       # main channel
make launcher CHANNEL=release       # release channel
```

Needs devkitARM + libctru (`DEVKITPRO` set). `make sd` copies
`build/launcher/ios3ds.3dsx` to `sd:/3ds/ios3ds.3dsx`.

The host test for the slot/`boot.cfg` logic runs in `make test`:

```sh
cc -std=gnu11 -I tools/ios3ds-launcher \
   -o build/test_launcher_slots tests/test_launcher_slots.c \
   tools/ios3ds-launcher/slots.c
build/test_launcher_slots
```
