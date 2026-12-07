# Building RTL8125.OS2 (Mixed 16/32-Bit OS/2 LX Driver)

Open Watcom C 2.0 (`wcc386`, `wasm`, `wlink`) is all that is required. Neither the IBM OS/2 DDK nor NASM is needed.

## Linux (cross build)

```sh
export WATCOM=/path/to/open-watcom-2
export PATH=$WATCOM/binl64:$WATCOM/binl:$PATH
export INCLUDE=
make -C src
```

The output is `src/RTL8125.OS2` (a mixed 16/32-bit OS/2 LX `PHYSDEVICE` module) and `src/RTL8125.map`.
Run `make -C src clean` to remove `src/obj/`, `src/RTL8125.OS2`, and `src/RTL8125.map`.

## OS/2 / ArcaOS (native build)

With Open Watcom 2.0 `binp` on `PATH`, `WATCOM` set, and `INCLUDE` empty, run either:

* `build.cmd` inside `src\`
* `wmake -f rtl8125.mak` inside `src\`

## LX Layout and Flags

```
wcc386 -bt=os2v2 -5r -omlinear -s -wx -ze -zl -zq -zdp -zff -zgf -mf -zp1 -j -nt=CODE32 -i=os2 -i=rtl
wasm   -5p -bt=os2 -zq -i=os2
```

* **Mixed 16/32-bit LX layout (`src/os2/segments.inc`, `src/rtl8125.lnk`):**
  * Object 1 (`DATA16`, `use16`, `SHARED`, `16:16_ALIAS`): chained PDD headers (`R8125HL$` -> `RTL8125$`), INIT shared block (`init16_base`, 1322 bytes), ACPI.PSD/RESMGR$ IDC scratch blocks, and NDIS 2.0.1 tables (`gCCT`, `gSCT`, `gSST`, `gUDT`, `gMCAL`, `g_rcb[128]`).
  * Object 2 (`CODE16`, `use16`, `16:16_ALIAS`): Ring-3 INIT helper bounce, strategy/IRQ/timer/context-hook/NDIS 16-bit stubs, and 32->16 trampolines for `DevHlp`, `ACPICA$`, `RESMGR$`, and NDIS protocol upcalls.
  * Object 3 (`CGROUP` / `CODE32`, `use32`, `BIG`): all 32-bit driver code, permanently locked at Ring-0 INIT via `KernVMLock`.
  * Object 4 (`DGROUP` / `DATA32` + `_BSS`, `use32`, `SHARED`, `BIG`): all 32-bit driver data/BSS, permanently locked via `KernVMLock`.
* **Linker options (`src/rtl8125.lnk`):** `system os2v2 physdevice` with `option int,tog` so `NO_INT_FIXUPS` is cleared in the LX header, and `option nodefaultlibs` (no C runtime linked). All `DOSCALLS` and `KEE` ordinals are imported directly.
* **DMA & pointer safety:**
  * All 16:16 pointers inside OS/2 request packets and NDIS 2.0.1 wire structures are typed explicitly as `FARPTR16` (`ULONG`).
  * 256-entry TX and RX hardware descriptor rings (256-byte physically aligned) and pre-allocated 2048-byte TX/RX DMA packet buffers live in physically contiguous fixed `KernVMAlloc` chunks.
  * NDIS `ReceiveChain` buffers (`RXP_N = 128`) live in 4 low-memory fixed `KernVMAlloc` blocks mapped to GDT selectors `g_ndis_rx_sel[0..3]`.
* **`startup16.obj` must be linked first**, **`end16.obj` last**.
