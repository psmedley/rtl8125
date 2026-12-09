/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * drv.h - OS/2 services shared by every module of the mixed 16/32-bit RTL8125 driver.
 */
#ifndef DRV_H
#define DRV_H

#include "os2dd.h"

#define DRV_NAME        "RTL8125"
#define DRV_VERSION     "0.1.1"
#define DRV_BUILD       "mixed16/32"
#define DRV_NIF         "RTL8125_NIF"
#define DRV_NIF_LC      "rtl8125_nif"
#define DRV_NIF_FILE    "RTL8125.NIF"

#ifndef TRACE
#define TRACE 0
#endif

/* ---- little helpers -------------------------------------------------------------------- */
typedef union { ULONG l; USHORT w[2]; UCHAR b[4]; } U32;
#define LO16(x)         ((USHORT)(x))
#define HI16(x)         ((USHORT)(((ULONG)(x)) >> 16))

/* ---- trace (dbg.c) --------------------------------------------------------------------- */
#if TRACE
#define tcom(c) tcom_always(c)
#else
#define tcom(c) ((void)(c))
#endif
void   tstr(const char *s);
void   th8(UCHAR b);
void   th16(USHORT w);
void   th32(ULONG v);
void   tnl(void);
void   dd_err(const char *what, ULONG v);
extern ULONG g_last_err;
extern const char *g_last_err_txt;

void   dd_step(USHORT n);
void   dbg_init(void);
USHORT rtl8125_dbg_read(ULONG phys, USHORT max_len);
void   rtl8125_dbg_write(ULONG phys, USHORT n);

/* ---- time (strat.c) -------------------------------------------------------------------- */
ULONG  dd_ms(void);
void   dd_msleep(USHORT ms);
#define dd_udelay(us) dd_iodelay(us)

/* ---- PCI and MMIO (pci.c) -------------------------------------------------------------- */
extern USHORT g_pci_bdf;
extern USHORT g_pci_ven, g_pci_dev, g_pci_subven, g_pci_subdev;
extern UCHAR  g_pci_rev, g_pci_irq, g_pci_pin, g_pci_bar_idx;
extern ULONG  g_bar0;
extern ULONG  g_bar_len;
int    pci_find(void);
ULONG  pci_cfg_rd32(UCHAR reg);
void   pci_cfg_wr32(UCHAR reg, ULONG v);
USHORT pci_cfg_rd16(UCHAR reg);
void   pci_cfg_wr16(UCHAR reg, USHORT v);
UCHAR  pci_cfg_rd8(UCHAR reg);
void   pci_cfg_wr8(UCHAR reg, UCHAR v);
int    pci_enable(void);
int    bar_map(void);
UCHAR  mmio_rd8(ULONG off);
USHORT mmio_rd16(ULONG off);
ULONG  mmio_rd32(ULONG off);
void   mmio_wr8(ULONG off, UCHAR v);
void   mmio_wr16(ULONG off, USHORT v);
void   mmio_wr32(ULONG off, ULONG v);
int    irq_hook(void);
void   irq_unhook(void);
void   hook_arm(void);
int    hook_init(void);
extern USHORT g_irq_hooked, g_nbarsel, g_tmr_hooked, g_in_hook;
extern ULONG  g_irq_count, g_irq_spurious, g_hook_runs;
extern ULONG  g_tmr_ticks, g_tmr_found, g_poll_chain, g_hook_armfail;
extern UCHAR  g_irq_force;
extern UCHAR  g_msi, g_msi_irq, g_nomsi, g_norm;
extern USHORT g_psd_attach_rc, g_msi_stage, g_msi_sirq, g_irq_calls, g_msi_ar;
extern long   g_msi_rc;
extern ULONG  g_psd_tbl;
extern USHORT g_rm_stage;
extern long   g_rm_rc, g_rm_irq_rc;
void   msi_init(void);
void   rm_register(void);
void   rm_irq_register(UCHAR level, UCHAR shared);

/* ---- Flat 32-bit DMA & Physical Memory (mem.c) ----------------------------------------- */
typedef struct {
   UCHAR *va;                                   /* flat 32-bit virtual address              */
   ULONG  phys;                                 /* 32-bit physical (= device DMA) address   */
} DMA;

int    mem_init(void);
int    dma_get(USHORT size, DMA *d);
int    dma_get_al(USHORT size, USHORT align, DMA *d);
USHORT dma_free_bytes(void);
USHORT dma_nchunks(void);
USHORT dma_chunk_free(USHORT c);
void  *phys_ioremap(ULONG phys, ULONG size);
void   phys_iounmap(void *va);

/* GDT selectors reserved at INIT for 16-bit NDIS interoperability */
extern USHORT g_ndis_rx_sel[4];                 /* 4 x 64 KB NDIS ReceiveChain buffers      */
extern USHORT g_scr_tx_sel;                     /* 1 interrupt-safe scratch sel (ptrType=0) */

/* ---- NDIS 2.0.1 pure Ethernet MAC (ndis.c) --------------------------------------------- */
extern USHORT g_lannum;
extern UCHAR  g_mymac[6];
extern UCHAR  g_cfg_mac_set;
extern UCHAR  g_cfg_mac[6];
extern USHORT g_cfg_speed;                      /* 0 = auto, or 10 / 100 / 1000 / 2500      */
extern UCHAR  g_cfg_eee;                        /* 0 = off (default), 1 = on                */
extern USHORT g_cfg_coalesce;                   /* 0 = off, or 10..500 us (default 80 us)   */

void   ndis_setup_16(USHORT data16_sel, USHORT off_ndis16);
void   ndis_set_irq(UCHAR irq);
void   ndis_set_registered(USHORT ok);
int    ndis_set_mac(const UCHAR *m);
void   ndis_set_link_speed(ULONG bps);
USHORT ndis_get_filter(void);
USHORT ndis_get_mclist(UCHAR out[][6], USHORT max_cnt);
void   ndis_get_stats(ULONG *rx_pkt, ULONG *rx_bytes, ULONG *tx_pkt, ULONG *tx_bytes,
                      ULONG *rx_nobuf, ULONG *tx_err, ULONG *rx_crc);
void   ndis_add_rx_crc_err(void);
UCHAR *ndis_rx_get(USHORT *handle);
void   ndis_rx_put(USHORT h, USHORT len);
void   ndis_rx_free(USHORT h);
void   ndis_hook_deliver(void);

/* ---- interrupt / context hook / timer glue (pci.c) ------------------------------------- */
USHORT __cdecl dd_irq_c(void);
void   __cdecl dd_hook_c(void);
void   __cdecl dd_timer_c(void);

#include "rtl8125.h"

#endif
