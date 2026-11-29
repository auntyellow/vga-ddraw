rc ddraw_wrapper.rc
cl /DNDEBUG /DDIRECT_VGA /DRA95_NO_SYSTEMMEMORY /DNFS3_NO_VIDEOMEMORY /O2 /W3 /MD /LD /Feddraw.dll ddraw_wrapper.c ..\dvga\dvga9x.c ddraw_wrapper.res dxguid.lib ddraw.def
del ddraw_wrapper.obj
del dvga9x.obj
del ddraw_wrapper.res
del ddraw.exp
del ddraw.lib