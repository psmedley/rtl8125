# SPDX-License-Identifier: GPL-2.0-only
# Mixed 16/32-bit LX PHYSDEVICE build of RTL8125.OS2 with Open Watcom 2.0 (wcc386, wasm, wlink).
# Cross build on Linux (binl64 on PATH, WATCOM set):  make
# Native build on OS/2 / ArcaOS:  build.cmd  or  wmake -f rtl8125.mak

CFLAGS = -bt=os2v2 -5r -omlinear -s -wx -ze -zl -zq -zdp -zff -zgf -mf -zp1 -j -nt=CODE32 -i=os2 -i=rtl
AFLAGS = -5p -bt=os2 -zq -i=os2

ASM    = startup16 ndis16 rt32 end16
OS2C   = mem pci strat ndis dbg
RTLC   = rtl8125_phy rtl8125_hw rtl8125_data
HDRS   = os2/kee.h os2/os2dd.h os2/ndis.h os2/drv.h rtl/rtl8125_regs.h rtl/rtl8125.h

OBJS   = $(addprefix obj/,$(addsuffix .obj,$(ASM) $(OS2C) $(RTLC)))

RTL8125.OS2: obj $(OBJS) rtl8125.lnk
	wlink @rtl8125.lnk

obj:
	mkdir -p obj

obj/%.obj: os2/%.asm os2/segments.inc
	wasm $(AFLAGS) -fo=$@ $<

obj/%.obj: os2/%.c $(HDRS)
	wcc386 $(CFLAGS) -fo=$@ $<

obj/%.obj: rtl/%.c $(HDRS)
	wcc386 $(CFLAGS) -fo=$@ $<

clean:
	rm -rf obj RTL8125.OS2 RTL8125.map

.PHONY: clean
