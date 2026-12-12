# ddraw-wrapper

**ddraw-wrapper** is a lightweight DirectDraw interceptor that forwards DirectDraw calls to the real `ddraw.dll` from the Windows system directory. It is useful for debugging DirectDraw usage, tracing API calls, and modifying or replacing DirectDraw behavior in legacy Windows games.

## Usage

- Download `vga-ddraw.7z/img/iso` from [latest release](https://github.com/auntyellow/vga-ddraw/releases/latest).
- Extract `vga-ddraw.7z` or mount `vga-ddraw.img/iso`.

### WinNT

- Run `install.bat` to install DirectVGA (`dvga.sys`).
- Under Windows NT 4.0, move `install.bat` and `sc.exe` into `nt351` folder and run it.
- Copy `wrapper\ddraw.dll` into the same folder as the target application.
- Run the application. The wrapper will load the real system `ddraw.dll` and forward calls automatically.
- The wrapper wraps DirectDraw 2/3 as DirectDraw 5 (extract `wrapper-nt4.7z`), which makes DirectDraw 5 games such as [Need for Speed 3](http://www.chess-wizard.com/minigames/minigame_nfs3demo_nt4.htm) playable under Windows NT 4.0.

### Win9x

- **ddraw-wrapper** includes the built-in DirectVGA for Win9x (won't be loaded if WinNT is detected), so no additional driver installation is required.
- Most games rely on DirectSound (Win9x's `dsound.dll` relies on `VidMem*` functions in `ddraw.dll`), so we need to rename ddraw-wrapper's `ddraw.dll` to `ddwrp.dll` and modify the Import Directory of the game executable file using [CFF Explorer](https://ntcore.com/explorer-suite/).
- If the game still loads system's `ddraw.dll`, we need to rename system's `ddraw.dll` to `ddra0.dll` and modify the Import Directory of `dsound.dll`, then compile the wrapper to load `ddra0.dll`.
- Under Windows 95, copy `msvcrt.dll` from [Windows NT 4.0](https://winworldpc.com/product/windows-nt-40/40) into `system` folder.

## How to Build

- Install MSVC 6.0 (Visual Studio 6.0) or mingw32 (`sudo apt install gcc-mingw-w64-i686`)
- Run `makefile.bat` or `makefile.sh`
- DirectVGA, VRAM-bypass are enabled by default.
- To enable logging (DebugView under Windows NT or `ddraw_wrapper.log` under Windows 9x), remove the `NDEBUG` macro in `makefile.bat` or `makefile.sh`.

## Technical Background: How Native `ddraw.dll` Works

2D games typically interact with DirectDraw using one of three methods:

1. **Lock/Unlock**: Lock the primary surface, render to it directly, and then Unlock.
2. **Off-Screen**: Render to an off-screen surface, then Blt (BltFast) to the primary surface.
3. **Back-Buffer**: Render to a back-buffer surface, then Flip to the primary surface.

Under Windows 95/98/ME, [VMDisp9x](https://github.com/JHRobotics/vmdisp9x) and [VBEMP 9x](https://bearwindows.zcm.com.au/vbe9x.htm) support method 1. Under Windows NT (2000, XP), [VBEMP NT](https://bearwindows.zcm.com.au/vbemp.htm) and the native XP VGA driver **do not** support method 1. Consequently, games relying solely on method 1 fail to run on Windows NT environments, whereas method 2 and 3 games work fine.

| Display Driver | VRAM on Primary | Lock/Unlock Primary | Blt (BltFast) to Primary | Flip to Primary |
|-|-|-|-|-|
| VMDisp9x | ✅ | ✅ | ✅ | ✅ |
| VBEMP 9x | ❌ | ✅ | ✅ | ✅ | 
| VBEMP NT | ❌ | ❌ | ✅ | ✅ |
| Windows XP \* | ❌ | ❌ | ✅ | ✅ |

\* Note: VBEMP is not required under Windows XP and later.

### Game Case Studies

- **[StarCraft](https://www.chess-wizard.com/minigames/minigame_scdemo.htm)** tries to Lock the primary surface first (Method 1). If it fails, it falls back to rendering to a back-buffer and using Blt to the primary surface (Method 2). Thus, it has built-in compatibility.
- **[RA95](https://www.chess-wizard.com/minigames/minigame_ra95demo.htm)** is trickier. It fails to launch if the primary surface lacks video memory page (see [Source Code](https://github.com/electronicarts/CnC_Red_Alert/blob/main/CODE/STARTUP.CPP#L485) for details). While the wrapper can spoof this check to let the game start, RA95 will become unresponsive (freeze) if it subsequently fails to lock the primary surface.
- **[NFS3](http://www.chess-wizard.com/minigames/minigame_nfs3demo_nt4.htm)**'s software 3D rendering is similar to RA95. Instead of checking `DDSCAPS_SYSTEMMEMORY` from `Surface->GetCaps`, it creates primary surface with `DDSCAPS_VIDEOMEMORY`.

| Game | Lock/Unlock Primary | Check VRAM on Primary | Fallback to Blt |
|-|-|-|-|
| **StarCraft** | ✅ | ❌ | ✅ |
| **RA95** | ✅ | ✅<sup> [1]</sup> | ❌ |
| **NFS3** | ✅ | ✅<sup> [2]</sup> | ❌ |

Notes:

1. by checking `DDSCAPS_SYSTEMMEMORY` from `Surface->GetCaps`.
2. by setting `DDSCAPS_VIDEOMEMORY` during `CreateSurface`.

### How ddraw-wrapper Solves this

The wrapper helps bypass the VRAM check<sup> [8,9]</sup> and wraps the Lock/Unlock calls on the primary surface, converting them into DirectVGA memory access or BltFast or Flip operations on the fly<sup> [10]</sup>.

| Game | VMDisp9x | VBEMP 9x | VBEMP 9x + wrapper | VBEMP NT or WinXP | VBEMP NT or WinXP + wrapper |
|-|-|-|-|-|-|
| **RA95** | ✅<sup> [1]</sup> | ❌<sup> [2]</sup> | ✅<sup> [4,8]</sup> | ❌<sup> [2]</sup> | ✅<sup> [8,10]</sup> |
| **StarCraft** | ✅ | ✅ | ✅<sup> [5,6]</sup> | ✅<sup> [7]</sup> | ✅<sup> [6]</sup> |
| **NFS3** | ✅ | ❌<sup> [3]</sup> | ✅<sup> [5,9]</sup> | ❌<sup> [3]</sup> | ✅<sup> [9,10,11]</sup> |

Notes:

1. Unstable for FunkyFr3sh's build in v86 emulator.
2. Causes a fatal alert.
3. Quits silently.
4. Placing `ddraw.dll` into the `ra95.exe` directory usually fails because Windows 9x's `dsound.dll` relies on the `VidMem*` functions exported by `ddraw.dll`. As a workaround, rename `ddraw.dll` to `ddwrp.dll` and modify the Import Directory of `ra95.exe` using CFF Explorer.
5. The game still loads system's `ddraw.dll`, therefore the above workaround is not applicable here. As another workaround, rename system's `ddraw.dll` to `ddra0.dll` and modify the Import Directory of `dsound.dll`, then compile the wrapper to load `ddra0.dll` and place `ddraw.dll` into `system` folder.
6. The wrapper is not strictly necessary here, but works fine.
7. Falls back to Blt.
8. Requires the `RA95_NO_SYSTEMMEMORY` macro.
9. Requires the `NFS3_NO_VIDEOMEMORY` macro.
10. Requires the `DIRECT_VGA` macro (smoother than `UNLOCK_BLTFAST` or `UNLOCK_FLIP`).
11. The wrapper wraps DirectDraw 2/3 as DirectDraw 5, so NFS3 can be played under Windows NT 4.0.