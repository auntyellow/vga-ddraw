i686-w64-mingw32-windres ddraw_wrapper.rc -o version.o
i686-w64-mingw32-gcc -DNDEBUG -DDIRECTDRAW_VERSION=0x0500 -DDIRECT_VGA -DRA95_NO_SYSTEMMEMORY -DNFS3_NO_VIDEOMEMORY -O3 -Wall -Wl,--enable-stdcall-fixup -s ddraw_wrapper.c ../dvga/dvga9x.c version.o -shared -o ddraw.dll -ldxguid ddraw.def
rm version.o