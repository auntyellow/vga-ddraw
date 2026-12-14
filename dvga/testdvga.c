#include <stdio.h>
#include <windows.h>

#define PITCH(x) ((x + 3) & ~3)
#define BMP_WIDTH 64
#define BMP_HEIGHT 64
#define BMP_PITCH PITCH(BMP_WIDTH*3)
#define SCREEN_WIDTH 640
#define SCREEN_HEIGHT 480
#define TEST_BPP 8
#define XPITCH (TEST_BPP/8)
#define IMG_PITCH PITCH(BMP_WIDTH*XPITCH)
#define SCREEN_PITCH PITCH(SCREEN_WIDTH*XPITCH)
#define _256_TO_6(x) (((x) + 25)/51)

extern LPVOID GetDVGAAddress(void);
extern void WritePalette(LPPALETTEENTRY, LONG);

void DbgPrint(const char *format, ...) {
  va_list args;
  char buffer[512];
  int i;
  va_start(args, format);
  i = _vsnprintf(buffer, sizeof(buffer), format, args);
  buffer[i < 0 ? sizeof(buffer) - 1 : i] = '\0';
  // OutputDebugStringA(buffer);
  MessageBoxA(NULL, buffer, "DVGA Test", MB_ICONEXCLAMATION);
  va_end(args);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  if (msg == WM_DESTROY || (msg == WM_KEYDOWN && wParam == VK_ESCAPE)) {
    PostQuitMessage(0);
  }
  return DefWindowProc(hwnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nShowCmd) {
  WNDCLASS wc;
  HWND hwnd;
  FILE *fp;
  BITMAPFILEHEADER bmfh;
  BITMAPINFOHEADER bmih;
  int x, y, dx, dy, i;
  BYTE bmBits[BMP_HEIGHT*BMP_PITCH];
  BYTE data[BMP_HEIGHT][IMG_PITCH];
  DWORD bytesRead;
  LPBYTE src, dst, lpDVGA, lp;
  DEVMODE devMode;
  MSG msg;
  LONG result;
  HANDLE hDVGA;
#if TEST_BPP == 8
  HANDLE hDPal;
  HDC hdc;
  HPALETTE hPal;
  LPLOGPALETTE pLogPal;
  PALETTEENTRY *pe;
  int r, g, b;
  OSVERSIONINFO osVerInfo;
#endif

  // Read BMP
  fp = fopen("wizard.bmp", "rb");
  if (fp == NULL) {
    DbgPrint("Error %d (%s): Could not open wizard.bmp\n", errno, strerror(errno));
    return 1;
  }
  if (fread(&bmfh, sizeof(bmfh), 1, fp) != 1 || fread(&bmih, sizeof(bmih), 1, fp) != 1) {
    DbgPrint("Error: Could not read file or info header of wizard.bmp\n");
    fclose(fp);
    return 1;
  }
  if (bmfh.bfType != 0x4D42 || bmih.biWidth != BMP_WIDTH || bmih.biHeight != BMP_HEIGHT || bmih.biBitCount != 24) {
    DbgPrint("Error: wizard.bmp should be \"BM\" %d x %d x 24, actual 0x%04X %d x %d x %d\n", BMP_WIDTH, BMP_HEIGHT, bmfh.bfType, bmih.biWidth, bmih.biHeight, bmih.biBitCount);
    fclose(fp);
    return 1;
  }
  fseek(fp, bmfh.bfOffBits, SEEK_SET);
  if (fread(bmBits, sizeof(bmBits), 1, fp) != 1) {
    DbgPrint("Error: Could not read data of wizard.bmp\n");
    fclose(fp);
    return 1;
  }
  fclose(fp);

  for (y = 0; y < BMP_HEIGHT; y ++) {
    src = bmBits + (BMP_HEIGHT - 1 - y)*BMP_PITCH;
    dst = data[y];
    for (x = 0; x < BMP_WIDTH; x ++) {
#if TEST_BPP == 8
      dst[0] = _256_TO_6(src[2])*36 + _256_TO_6(src[1])*6 + _256_TO_6(src[0]);
      dst ++;
#elif TEST_BPP == 16
      // ReactOS Generic VESA Adapter: 5:5:5
      // ((LPWORD) dst)[0] = ((src[2]>>3)<<10) | ((src[1]>>3)<<5) | (src[0]>>3);
      ((LPWORD) dst)[0] = ((src[2]>>3)<<11) | ((src[1]>>2)<<5) | (src[0]>>3);
      dst += 2;
#elif TEST_BPP == 24 || TEST_BPP == 32
      dst[0] = src[0];
      dst[1] = src[1];
      dst[2] = src[2];
  #if TEST_BPP == 32
      dst[3] = 0xFF;
      dst += 4;
  #else
      dst += 3;
  #endif
#else
  #error "set TEST_BPP to 8|16|24|32 for framebuffer packing"
#endif
      src += 3;
    }
  }

  // Change Display Mode
  ZeroMemory(&devMode, sizeof(devMode));
  devMode.dmSize = sizeof(devMode);
  if (!EnumDisplaySettings(NULL, ENUM_CURRENT_SETTINGS, &devMode)) {
    DbgPrint("Error %lu: Could not get display mode.\n", GetLastError());
    // ignore under Windows NT 3.51
  };
  devMode.dmPelsWidth = SCREEN_WIDTH;
  devMode.dmPelsHeight = SCREEN_HEIGHT;
  devMode.dmBitsPerPel = TEST_BPP;
  devMode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
  result = ChangeDisplaySettings(&devMode, CDS_FULLSCREEN);
  if (result != DISP_CHANGE_SUCCESSFUL) {
    DbgPrint("Error %ld: Could not change display mode.\n", result);
    return 1;
  }
  // Windows NT 3.51 returns success but doesn't work. Should change manually and restart

  // Create Window
  ZeroMemory(&wc, sizeof(wc));
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = WndProc;
  wc.hInstance = hInst;
  wc.hCursor = LoadCursor(NULL, IDC_ARROW);
  wc.lpszClassName = "DVGADemoWnd";
  if (RegisterClass(&wc) == 0) {
    DbgPrint("Error %lu: Could not register class \"DVGADemoWnd\".\n", GetLastError());
    return 1;
  }
  hwnd = CreateWindow("DVGADemoWnd", "DVGA Demo", WS_POPUP | WS_VISIBLE, 0, 0, 0 /* SCREEN_WIDTH */, 0 /* SCREEN_HEIGHT */, NULL, NULL, hInst, NULL);
  if (!hwnd) {
    DbgPrint("Error %lu: Could not create window.\n", GetLastError());
    return 1;
  }
  ShowWindow(hwnd, SW_SHOW);

  hDVGA = CreateFile("\\\\.\\DirectVGA", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
  if (hDVGA == INVALID_HANDLE_VALUE) {
    lpDVGA = GetDVGAAddress();
    if (lpDVGA == NULL) {
      DbgPrint("Error: Could not open device DirectVGA (WinNT) or get DVGA address (Win9x).\n");
      DestroyWindow(hwnd);
      return 1;
    }
  } else {
    if (!ReadFile(hDVGA, &lpDVGA, sizeof(LPBYTE), &bytesRead, NULL)) {
      DbgPrint("Error %lu: Could not map framebuffer.\n", GetLastError());
      CloseHandle(hDVGA);
      DestroyWindow(hwnd);
      return 1;
    }
  }

#if TEST_BPP == 8
  pLogPal = (LPLOGPALETTE) HeapAlloc(GetProcessHeap(), 0, sizeof(LOGPALETTE) + 215*sizeof(PALETTEENTRY));
  pLogPal->palVersion = 0x300;
  pLogPal->palNumEntries = 216;
  pe = pLogPal->palPalEntry;
  for (r = 0; r < 6; r ++) {
    for (g = 0; g < 6; g ++) {
      for (b = 0; b < 6; b ++) {
        pe->peRed = r*51;
        pe->peGreen = g*51;
        pe->peBlue = b*51;
        pe->peFlags = 0;
        pe ++;
      }
    }
  }

  hDPal = CreateFile("\\\\.\\DirectPalette", GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
  if (hDPal == INVALID_HANDLE_VALUE) {
    // DbgPrint("Warning %lu: Could not open device \\\\.\\DirectPalette.\n", GetLastError());
    WritePalette(pLogPal->palPalEntry, pLogPal->palNumEntries);
  } else {
    DWORD bytesWritten;
    if (WriteFile(hDPal, pLogPal->palPalEntry, pLogPal->palNumEntries*4, &bytesWritten, NULL)) {
      // DbgPrint("Wrote %lu bytes into VGA palette\n", written);
    } else {
      DbgPrint("Error %lu: Write palette failed\n", GetLastError());
    }
    CloseHandle(hDPal);
  }
  osVerInfo.dwOSVersionInfoSize = sizeof(OSVERSIONINFO);
  GetVersionEx(&osVerInfo);
  if (osVerInfo.dwMajorVersion >= 5) {
    hPal = CreatePalette(pLogPal);
    if (hPal == NULL) {
      DbgPrint("Error %lu: CreatePalette failed.\n", GetLastError());
    } else {
      hdc = GetDC(NULL);
      SetSystemPaletteUse(hdc, SYSPAL_NOSTATIC256);
      SelectPalette(hdc, hPal, FALSE);
      RealizePalette(hdc);
      ReleaseDC(NULL, hdc);
      DeleteObject(hPal);
    }
  }
  HeapFree(GetProcessHeap(), 0, pLogPal);
#endif

  x = 0;
  y = 0;
  dx = 1;
  dy = 1;
  while (TRUE) {
    if (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
      if (msg.message == WM_QUIT) {
        break;
      }
      TranslateMessage(&msg);
      DispatchMessage(&msg);
    }
    // Update Position
    x += dx;
    y += dy;
    if (x < 0 || x + BMP_WIDTH > SCREEN_WIDTH) {
      dx = -dx;
      x += dx*2;
    }
    if (y < 0 || y + BMP_HEIGHT > SCREEN_HEIGHT) {
      dy = -dy;
      y += dy*2;
    }
    // DbgPrint("Position: (%d, %d)\n", x, y);
    // Render
    lp = lpDVGA + y*SCREEN_PITCH + x*XPITCH;
    for (i = 0; i < BMP_HEIGHT; i ++) {
      memcpy(lp, data[i], BMP_WIDTH*XPITCH);
      lp += SCREEN_PITCH;
    }
    Sleep(10);
  }
  if (hDVGA != INVALID_HANDLE_VALUE) {
    CloseHandle(hDVGA);
  }
  DestroyWindow(hwnd);
  UnregisterClass("DVGADemoWnd", hInst);
  return 0;
}