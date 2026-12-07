# SPDX-License-Identifier: GPL-2.0-only
# Open Watcom wmake makefile for RTL8125.OS2 (native OS/2 or Linux cross-build).
# Usage:  wmake -f rtl8125.mak

CFLAGS = -bt=os2v2 -5r -omlinear -s -wx -ze -zl -zq -zdp -zff -zgf -mf -zp1 -j -nt=CODE32 -i=os2 -i=rtl
AFLAGS = -5p -bt=os2 -zq -i=os2

HDRS = os2/kee.h os2/os2dd.h os2/ndis.h os2/drv.h rtl/rtl8125_regs.h rtl/rtl8125.h

OBJS = obj/startup16.obj obj/ndis16.obj obj/rt32.obj obj/mem.obj obj/pci.obj &
       obj/strat.obj obj/ndis.obj obj/dbg.obj obj/rtl8125_phy.obj &
       obj/rtl8125_hw.obj obj/rtl8125_data.obj obj/end16.obj

all: RTL8125.OS2

obj: .SYMBOLIC
	@if not exist obj mkdir obj

RTL8125.OS2: obj $(OBJS) rtl8125.lnk
	wlink @rtl8125.lnk

obj/startup16.obj: os2/startup16.asm os2/segments.inc
	wasm $(AFLAGS) -fo=$@ $<

obj/ndis16.obj: os2/ndis16.asm os2/segments.inc
	wasm $(AFLAGS) -fo=$@ $<

obj/rt32.obj: os2/rt32.asm os2/segments.inc
	wasm $(AFLAGS) -fo=$@ $<

obj/end16.obj: os2/end16.asm os2/segments.inc
	wasm $(AFLAGS) -fo=$@ $<

obj/mem.obj: os2/mem.c $(HDRS)
	wcc386 $(CFLAGS) -fo=$@ $<

obj/pci.obj: os2/pci.c $(HDRS)
	wcc386 $(CFLAGS) -fo=$@ $<

obj/strat.obj: os2/strat.c $(HDRS)
	wcc386 $(CFLAGS) -fo=$@ $<

obj/ndis.obj: os2/ndis.c $(HDRS)
	wcc386 $(CFLAGS) -fo=$@ $<

obj/dbg.obj: os2/dbg.c $(HDRS)
	wcc386 $(CFLAGS) -fo=$@ $<

obj/rtl8125_phy.obj: rtl/rtl8125_phy.c $(HDRS)
	wcc386 $(CFLAGS) -fo=$@ $<

obj/rtl8125_hw.obj: rtl/rtl8125_hw.c $(HDRS)
	wcc386 $(CFLAGS) -fo=$@ $<

obj/rtl8125_data.obj: rtl/rtl8125_data.c $(HDRS)
	wcc386 $(CFLAGS) -fo=$@ $<

clean: .SYMBOLIC
	@rm -f obj/*.obj RTL8125.OS2 RTL8125.map
