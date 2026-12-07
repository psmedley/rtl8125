@echo off
rem SPDX-License-Identifier: GPL-2.0-only
rem Native OS/2 / ArcaOS build script for RTL8125.OS2 (Open Watcom 2.0).
setlocal
set INCLUDE=
if not exist obj mkdir obj

set AFLAGS=-5p -bt=os2 -zq -i=os2
set CFLAGS=-bt=os2v2 -5r -omlinear -s -wx -ze -zl -zq -zdp -zff -zgf -mf -zp1 -j -nt=CODE32 -i=os2 -i=rtl

wasm %AFLAGS% -fo=obj\startup16.obj os2\startup16.asm
if errorlevel 1 goto fail
wasm %AFLAGS% -fo=obj\ndis16.obj os2\ndis16.asm
if errorlevel 1 goto fail
wasm %AFLAGS% -fo=obj\rt32.obj os2\rt32.asm
if errorlevel 1 goto fail
wasm %AFLAGS% -fo=obj\end16.obj os2\end16.asm
if errorlevel 1 goto fail

wcc386 %CFLAGS% -fo=obj\mem.obj os2\mem.c
if errorlevel 1 goto fail
wcc386 %CFLAGS% -fo=obj\pci.obj os2\pci.c
if errorlevel 1 goto fail
wcc386 %CFLAGS% -fo=obj\strat.obj os2\strat.c
if errorlevel 1 goto fail
wcc386 %CFLAGS% -fo=obj\ndis.obj os2\ndis.c
if errorlevel 1 goto fail
wcc386 %CFLAGS% -fo=obj\dbg.obj os2\dbg.c
if errorlevel 1 goto fail
wcc386 %CFLAGS% -fo=obj\rtl8125_phy.obj rtl\rtl8125_phy.c
if errorlevel 1 goto fail
wcc386 %CFLAGS% -fo=obj\rtl8125_hw.obj rtl\rtl8125_hw.c
if errorlevel 1 goto fail
wcc386 %CFLAGS% -fo=obj\rtl8125_data.obj rtl\rtl8125_data.c
if errorlevel 1 goto fail

wlink @rtl8125.lnk
if errorlevel 1 goto fail
echo Built RTL8125.OS2 successfully.
goto done

:fail
echo Build failed!
exit /b 1

:done
endlocal
