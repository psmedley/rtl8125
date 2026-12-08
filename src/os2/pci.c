/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * pci.c - PCI discovery (including BAR2 MMIO for RTL8125), flat 32-bit MMIO,
 * ACPI.PSD MSI + legacy INTx IRQ, Resource Manager registration, timer tick,
 * and serialized 16-bit DevHlp context hook.
 */
#include "drv.h"

#define PCI_ADDR_PORT   0x0CF8
#define PCI_DATA_PORT   0x0CFC

#define PCI_CMD_IO      0x0001
#define PCI_CMD_MEM     0x0002
#define PCI_CMD_MASTER  0x0004
#define PCI_CMD_INTXDIS 0x0400

USHORT g_pci_bdf = 0xFFFF;
USHORT g_pci_ven, g_pci_dev, g_pci_subven, g_pci_subdev;
UCHAR  g_pci_rev, g_pci_irq, g_pci_pin, g_pci_bar_idx;
UCHAR  g_irq_force;
UCHAR  g_msi, g_msi_irq, g_nomsi, g_norm;
USHORT g_psd_attach_rc = 0xFFFF, g_msi_stage;
USHORT g_msi_sirq = 0xEEEE, g_irq_calls, g_msi_ar = 0xEEEE;
long   g_msi_rc = -99;
ULONG  g_psd_tbl;
ULONG  g_bar0;
ULONG  g_bar_len = 0x00010000UL;

static volatile UCHAR *g_bar0_va;
USHORT g_nbarsel, g_irq_hooked, g_tmr_hooked;
ULONG  g_irq_count, g_irq_spurious;
ULONG  g_tmr_ticks, g_tmr_found, g_poll_chain;

/* ---- PCI configuration mechanism #1 ------------------------------------------------- */
static ULONG cfg_addr(USHORT bdf, UCHAR reg)
{
   return 0x80000000UL | ((ULONG)bdf << 8) | ((ULONG)(reg & 0xFC));
}

static ULONG cfg_rd(USHORT bdf, UCHAR reg)
{
   USHORT fl;
   ULONG  v;

   fl = rt_irq_save();
   dd_outpd(PCI_ADDR_PORT, cfg_addr(bdf, reg));
   v = dd_inpd(PCI_DATA_PORT);
   rt_irq_restore(fl);
   return v;
}

static void cfg_wr(USHORT bdf, UCHAR reg, ULONG v)
{
   USHORT fl;

   fl = rt_irq_save();
   dd_outpd(PCI_ADDR_PORT, cfg_addr(bdf, reg));
   dd_outpd(PCI_DATA_PORT, v);
   rt_irq_restore(fl);
}

ULONG  pci_cfg_rd32(UCHAR reg)          { return cfg_rd(g_pci_bdf, reg); }
void   pci_cfg_wr32(UCHAR reg, ULONG v) { cfg_wr(g_pci_bdf, reg, v); }

USHORT pci_cfg_rd16(UCHAR reg)
{
   ULONG v = cfg_rd(g_pci_bdf, reg);
   return (USHORT)((reg & 2) ? (v >> 16) : (v & 0xFFFFUL));
}

void pci_cfg_wr16(UCHAR reg, USHORT val)
{
   ULONG v = cfg_rd(g_pci_bdf, reg);
   if (reg & 2) v = (v & 0x0000FFFFUL) | ((ULONG)val << 16);
   else         v = (v & 0xFFFF0000UL) | (ULONG)val;
   cfg_wr(g_pci_bdf, reg, v);
}

UCHAR pci_cfg_rd8(UCHAR reg)
{
   ULONG v = cfg_rd(g_pci_bdf, reg);
   return (UCHAR)((v >> ((reg & 3) * 8)) & 0xFFUL);
}

void pci_cfg_wr8(UCHAR reg, UCHAR val)
{
   ULONG shift = (ULONG)(reg & 3) * 8UL;
   ULONG v = cfg_rd(g_pci_bdf, reg);
   v = (v & ~(0xFFUL << shift)) | ((ULONG)val << shift);
   cfg_wr(g_pci_bdf, reg, v);
}

/* Locate the first PCI Memory BAR (on RTL8125, BAR0 is I/O and BAR2 is 64 KB MMIO). */
static void pci_find_mmio_bar(USHORT bdf)
{
   UCHAR i;

   g_bar0 = 0;
   g_bar_len = 0x10000UL;
   g_pci_bar_idx = 0xFF;

   for (i = 0; i < 6; i++) {
      UCHAR reg = (UCHAR)(0x10 + i * 4);
      ULONG bar = cfg_rd(bdf, reg);
      ULONG base, sz_mask, len;
      USHORT cmd, fl;

      if (bar == 0 || bar == 0xFFFFFFFFUL)
         continue;
      if (bar & 1UL)                            /* I/O BAR (typically BAR0 on RTL8125): skip */
         continue;

      /* Memory BAR found */
      g_pci_bar_idx = i;
      base = bar & 0xFFFFFFF0UL;
      if ((bar & 0x06UL) == 0x04UL) {           /* 64-bit memory BAR */
         ULONG hi = (i < 5) ? cfg_rd(bdf, (UCHAR)(reg + 4)) : 0UL;
         if (hi != 0UL) {
            dd_err("MMIO BAR is above 4 GB, not reachable", hi);
            g_bar0 = 0;
            return;
         }
      }
      if (!base) {
         if ((bar & 0x06UL) == 0x04UL)
            i++;
         continue;
      }

      /* Probe BAR size safely under CLI with MEM/IO decode briefly paused */
      fl = rt_irq_save();
      cmd = pci_cfg_rd16(0x04);
      pci_cfg_wr16(0x04, (USHORT)(cmd & ~(PCI_CMD_MEM | PCI_CMD_IO)));
      cfg_wr(bdf, reg, 0xFFFFFFFFUL);
      sz_mask = cfg_rd(bdf, reg) & 0xFFFFFFF0UL;
      cfg_wr(bdf, reg, bar);
      pci_cfg_wr16(0x04, cmd);
      rt_irq_restore(fl);

      len = sz_mask ? (~sz_mask + 1UL) : 0x10000UL;
      if (len < 0x1000UL)
         len = 0x1000UL;
      if (len > 0x20000UL)
         len = 0x20000UL;

      g_bar0    = base;
      g_bar_len = len;
      return;
   }
}

int pci_find(void)
{
   USHORT bus, dev, fn, bdf;
   U32    id, r, sub;

   for (bus = 0; bus < 256; bus++)
      for (dev = 0; dev < 32; dev++)
         for (fn = 0; fn < 8; fn++) {
            bdf = (USHORT)((bus << 8) | (dev << 3) | fn);
            id.l = cfg_rd(bdf, 0x00);
            if (id.w[0] == 0xFFFF) {
               if (fn == 0) break;
               continue;
            }
            sub.l = cfg_rd(bdf, 0x2C);
            if (rtl8125_pci_match(id.w[0], id.w[1], sub.w[0], sub.w[1])) {
               g_pci_bdf    = bdf;
               g_pci_ven    = id.w[0];
               g_pci_dev    = id.w[1];
               r.l          = cfg_rd(bdf, 0x08);
               g_pci_rev    = r.b[0];
               g_pci_subven = sub.w[0];
               g_pci_subdev = sub.w[1];
               r.l          = cfg_rd(bdf, 0x3C);
               g_pci_irq    = r.b[0];
               g_pci_pin    = r.b[1];
               pci_find_mmio_bar(bdf);
               return 0;
            }
            if (fn == 0) {
               r.l = cfg_rd(bdf, 0x0C);
               if (!(r.b[2] & 0x80)) break;
            }
         }
   return -1;
}

int pci_enable(void)
{
   USHORT cmd, st;
   UCHAR  cap;
   USHORT guard = 0;

   cmd = pci_cfg_rd16(0x04);
   cmd |= PCI_CMD_MEM | PCI_CMD_MASTER;
   cmd &= ~PCI_CMD_INTXDIS;
   pci_cfg_wr16(0x04, cmd);

   st = pci_cfg_rd16(0x06);
   if (!(st & 0x0010))
      return 0;
   cap = (UCHAR)(pci_cfg_rd16(0x34) & 0xFC);
   while (cap && guard++ < 48) {
      U32 c;

      c.l = pci_cfg_rd32(cap);
      if (c.b[0] == 0x10) {                     /* PCI Express capability */
         USHORT devctl = pci_cfg_rd16((UCHAR)(cap + 0x08));
         USHORT lnkctl = pci_cfg_rd16((UCHAR)(cap + 0x10));

         /* Set Max Read Request Size = 4096 bytes (value 5 << 12) as in Linux r8169 */
         devctl = (USHORT)((devctl & ~0x7000U) | 0x5000U);
         pci_cfg_wr16((UCHAR)(cap + 0x08), devctl);

         /* Disable ASPM L0s/L1 to avoid PCIe L1 hangs on OS/2 */
         pci_cfg_wr16((UCHAR)(cap + 0x10), (USHORT)(lnkctl & ~0x0003U));
         break;
      }
      cap = (UCHAR)(c.b[1] & 0xFC);
   }
   return 0;
}

/* ---- Flat 32-bit MMIO --------------------------------------------------------------- */
int bar_map(void)
{
   if (g_bar0_va)
      return 0;
   if (!g_bar0)
      return -1;
   g_bar0_va = (volatile UCHAR *)phys_ioremap(g_bar0, g_bar_len ? g_bar_len : 0x10000UL);
   if (!g_bar0_va)
      return -2;
   g_nbarsel = 1;
   return 0;
}

UCHAR mmio_rd8(ULONG off)
{
   if (!g_bar0_va || off >= g_bar_len)
      return 0xFF;
   return *(volatile UCHAR *)(g_bar0_va + off);
}

USHORT mmio_rd16(ULONG off)
{
   if (!g_bar0_va || off + 2 > g_bar_len)
      return 0xFFFF;
   return *(volatile USHORT *)(g_bar0_va + off);
}

ULONG mmio_rd32(ULONG off)
{
   if (!g_bar0_va || off + 4 > g_bar_len)
      return 0xFFFFFFFFUL;
   return *(volatile ULONG *)(g_bar0_va + off);
}

void mmio_wr8(ULONG off, UCHAR v)
{
   if (!g_bar0_va || off >= g_bar_len)
      return;
   *(volatile UCHAR *)(g_bar0_va + off) = v;
}

void mmio_wr16(ULONG off, USHORT v)
{
   if (!g_bar0_va || off + 2 > g_bar_len)
      return;
   *(volatile USHORT *)(g_bar0_va + off) = v;
}

void mmio_wr32(ULONG off, ULONG v)
{
   if (!g_bar0_va || off + 4 > g_bar_len)
      return;
   *(volatile ULONG *)(g_bar0_va + off) = v;
}

/* ---- Serialized 16-bit DevHlp context hook ------------------------------------------ */
static ULONG  g_hook;
static USHORT g_hook_ok;
ULONG         g_hook_runs, g_hook_armfail;
USHORT        g_in_hook;

int hook_init(void)
{
   USHORT rc;

   if (g_hook_ok)
      return 0;
   KernSerialize16BitDD();
   rc = dd_dh_alloc_ctxhook(dd_ctxhook_offset(), &g_hook);
   KernUnserialize16BitDD();
   if (rc != 0)
      return -1;
   g_hook_ok = 1;
   return 0;
}

void hook_arm(void)
{
   if (g_hook_ok && dd_dh_arm_ctxhook(0UL, g_hook) != 0)
      g_hook_armfail++;
}

/* Called from startup16.asm:ctxhook_entry_16 -> rt32.asm:CTXHOOK32_. */
void __cdecl dd_hook_c(void)
{
   ULONG w0;
   static USHORT g_chain, g_empty;

   g_hook_runs++;
   g_in_hook = 1;
   w0 = rtl8125_work();
   rtl8125_hook();
   g_in_hook = 0;
   ndis_hook_deliver();

   /* If hardware IRQs never arrived on this machine, keep polling smoothly during bursts */
   if (!g_irq_count && g_rtl.up) {
      if (rtl8125_work() != w0) {
         g_chain = 1;
         g_empty = 0;
      } else if (g_chain) {
         g_empty++;
         g_chain++;
      }
      if (g_chain && g_empty < 64 && g_chain < 2000) {
         g_poll_chain++;
         hook_arm();
      } else {
         g_chain = g_empty = 0;
      }
   }
}

/* Interrupt time (called from startup16.asm:irq_entry_16 -> rt32.asm:IRQ32_). */
USHORT __cdecl dd_irq_c(void)
{
   if (!g_bar0_va || !rtl8125_irq()) {
      g_irq_spurious++;
      if (g_msi) {
         dd_dh_eoi(g_pci_irq);
         return 1;
      }
      return 0;
   }
   g_irq_count++;
   dd_dh_eoi(g_pci_irq);
   hook_arm();
   return 1;
}

/* Timer tick (DevHlp_SetTimer, ~32 ms), interrupt time.
 * Serves two duties:
 *   1. Once per second (~32 ticks), flags a deferred link status check in the context hook.
 *   2. If no real hardware IRQ has ever arrived, checks IntrStatus_8125 as an IRQ fallback. */
void __cdecl dd_timer_c(void)
{
   g_tmr_ticks++;
   if (!g_bar0_va || !g_rtl.up)
      return;
   if ((g_tmr_ticks & 31U) == 0) {
      rtl8125_timer_tick();
      hook_arm();
   }
   if (!g_irq_count && rtl8125_irq()) {
      g_tmr_found++;
      hook_arm();
   }
}

/* ---- ACPI.PSD MSI & Resource Manager (RESMGR$) IDC helpers -------------------------- */
static UCHAR *rb_lin;
static ULONG  rb_far;

static int idc_setup(void)
{
   if (rb_lin)
      return 0;
   rb_far = dd_rm16_far();
   rb_lin = (UCHAR *)rt_virt16_to_lin(rb_far);
   return rb_lin ? 0 : -1;
}

static int drv_find(const char *name8, USHORT *att)
{
   UCHAR *base, *h;
   ULONG  nx;
   USHORT n, i;

   base = (UCHAR *)KernSelToFlat(0x700000UL);
   if (!base)
      return -1;
   h = base + *(USHORT *)(base + *(USHORT *)(base + 0x0A));
   for (n = 0; n < 64 && h; n++) {
      for (i = 0; i < 8 && h[0x0A + i] == (UCHAR)name8[i]; i++) ;
      if (i == 8) {
         att[0] = *(USHORT *)(h + 6);
         att[1] = *(USHORT *)(h + 0x12);
         att[2] = *(USHORT *)(h + 8);
         att[3] = *(USHORT *)(h + 0x12);
         att[4] = 0;
         att[5] = *(USHORT *)(h + 0x14);
         return 0;
      }
      nx = *(ULONG *)h;
      if (nx == 0xFFFFFFFFUL)
         break;
      h = (UCHAR *)KernSelToFlat(nx);
   }
   return -2;
}

/* Resource Manager DATA16 scratch layout (256 bytes at rm_blk) */
#define RB_HDRV   0x00
#define RB_HADP   0x04
#define RB_AHRES  0x08
#define RB_DRV    0x20
#define RB_ADS    0x40
#define RB_ADJ    0x58
#define RB_RES    0x68
#define RB_HRES   0x80
#define RB_NAME   0x90
#define RB_DESC   0xA0
#define RB_VEND   0xC0
#define RB_ADESC  0xD0
USHORT g_rm_stage;
long   g_rm_rc = -1, g_rm_irq_rc = -1;

static void rb_str(UCHAR off, const char *s)
{
   UCHAR *d = rb_lin + off;
   USHORT lim = (USHORT)(255 - off);
   while (lim-- && *s)
      *d++ = (UCHAR)*s++;
   *d = 0;
}

static ULONG rb_rd(UCHAR off) { return *(ULONG *)(rb_lin + off); }
static void  rb_wr16(USHORT off, USHORT v) { *(USHORT *)(rb_lin + off) = v; }
static void  rb_wr32(USHORT off, ULONG v) { *(ULONG *)(rb_lin + off) = v; }

static long rm_call2(ULONG fn, ULONG a, ULONG b)
{
   ULONG buf[2];
   long  rc;
   buf[0] = a; buf[1] = b;
   KernSerialize16BitDD();
   rc = (long)dd_rm_call(fn, buf, 8);
   KernUnserialize16BitDD();
   return rc;
}

static long rm_call2x(ULONG fn, ULONG a, ULONG b, ULONG c)
{
   ULONG buf[3];
   long  rc;
   buf[0] = a; buf[1] = b; buf[2] = c;
   KernSerialize16BitDD();
   rc = (long)dd_rm_call(fn, buf, 12);
   KernUnserialize16BitDD();
   return rc;
}

void rm_register(void)
{
   ULONG buf[5];
   long  rc;

   g_rm_stage = 1;
   if (idc_setup() || drv_find("RESMGR$ ", (USHORT *)(rb_lin + 256)))
      return;
   g_rm_stage = 2;
   rb_str(RB_NAME, "RTL8125.OS2");
   rb_str(RB_DESC, "Realtek RTL8125 2.5GbE NDIS");
   rb_str(RB_VEND, "psmedley");
   rb_str(RB_ADESC, "Realtek RTL8125 2.5GbE");
   rb_wr32(RB_DRV + 0, rb_far + RB_NAME);
   rb_wr32(RB_DRV + 4, rb_far + RB_DESC);
   rb_wr32(RB_DRV + 8, rb_far + RB_VEND);
   rb_lin[RB_DRV + 12] = 0;
   rb_lin[RB_DRV + 13] = 1;
   rb_wr16(RB_DRV + 14, 2026);
   rb_lin[RB_DRV + 16] = 12;
   rb_lin[RB_DRV + 17] = 7;
   rb_wr16(RB_DRV + 18, 0);                           /* DRF_STATIC                */
   rb_wr16(RB_DRV + 20, 4);                           /* DRT_NETWORK               */
   rb_wr16(RB_DRV + 22, 0);
   rb_wr32(RB_DRV + 24, 0);
   rc = rm_call2(2, rb_far + RB_DRV, rb_far + RB_HDRV);
   g_rm_rc = rc;
   if (rc)
      return;
   g_rm_stage = 3;
   rb_wr32(RB_ADJ + 0, 0);
   rb_wr16(RB_ADJ + 4, 10);
   rb_wr16(RB_ADJ + 6, 2);                            /* ADJ_ADAPTER_NUMBER        */
   rb_wr16(RB_ADJ + 8, 0);
   rb_wr32(RB_ADS + 0, rb_far + RB_ADESC);
   rb_wr16(RB_ADS + 4, 0);
   rb_wr16(RB_ADS + 6, 2);                            /* AS_BASE_NETWORK           */
   rb_wr16(RB_ADS + 8, 1);                            /* AS_SUB_ETHERNET           */
   rb_wr16(RB_ADS + 10, 0);
   rb_wr16(RB_ADS + 12, 4);                           /* AS_HOSTBUS_PCI            */
   rb_wr16(RB_ADS + 14, 0x30);                        /* 32-bit                    */
   rb_wr32(RB_ADS + 16, rb_far + RB_ADJ);
   rb_wr32(RB_ADS + 20, 0);
   rb_wr32(RB_AHRES, 0);
   buf[0] = rb_rd(RB_HDRV);
   buf[1] = rb_far + RB_HADP;
   buf[2] = rb_far + RB_ADS;
   buf[3] = 0;
   buf[4] = rb_far + RB_AHRES;
   KernSerialize16BitDD();
   rc = (long)dd_rm_call(4, buf, 20);
   KernUnserialize16BitDD();
   g_rm_rc = rc;
   if (rc)
      return;
   g_rm_stage = 4;
}

void rm_irq_register(UCHAR level, UCHAR shared)
{
   USHORT i;
   long   rc;

   if (g_rm_stage < 4)
      return;
   for (i = 0; i < 20; i += 4)
      rb_wr32(RB_RES + i, 0);
   rb_wr32(RB_RES + 0, 2);                            /* RS_TYPE_IRQ               */
   rb_wr16(RB_RES + 4, level);
   rb_wr16(RB_RES + 6, g_msi ? 0 : g_pci_pin);
   rb_wr16(RB_RES + 8, shared ? 4 : 1);               /* RS_IRQ_SHARED / EXCLUSIVE */
   rb_wr32(RB_HRES, 0);
   rc = rm_call2x(8, rb_rd(RB_HDRV), rb_far + RB_HRES, rb_far + RB_RES);
   g_rm_irq_rc = rc;
   if (rc)
      return;
   {
      UCHAR a[16];
      ULONG v;
      USHORT k;

      for (k = 0; k < 16; k++)
         a[k] = 0;
      v = rb_rd(RB_HDRV); for (k = 0; k < 4; k++) a[k]      = (UCHAR)(v >> (8 * k));
      v = rb_rd(RB_HADP); for (k = 0; k < 4; k++) a[4 + k]  = (UCHAR)(v >> (8 * k));
      v = rb_rd(RB_HRES); for (k = 0; k < 4; k++) a[10 + k] = (UCHAR)(v >> (8 * k));
      KernSerialize16BitDD();
      rc = (long)dd_rm_call(0x1B, a, 14);
      KernUnserialize16BitDD();
      g_rm_irq_rc = rc;
   }
}

ULONG g_psd_esp, g_psd_ret, g_msi_cnt, g_psd_req[2];
USHORT g_msi_addr[4];
UCHAR g_msi_v;
extern int psd_call3(ULONG fn, void *a, void *b, void *c);
#pragma aux psd_call3 = "pushad" "mov g_psd_esp,esp" "push ecx" "push ebx" "push edx" "call eax" "mov esp,g_psd_esp" "mov g_psd_ret,eax" "popad" "mov eax,g_psd_ret" parm [eax] [edx] [ebx] [ecx] value [eax] modify [eax ebx ecx edx esi edi];
extern int psd_call1(ULONG fn, void *a);
#pragma aux psd_call1 = "pushad" "mov g_psd_esp,esp" "push edx" "call eax" "mov esp,g_psd_esp" "mov g_psd_ret,eax" "popad" "mov eax,g_psd_ret" parm [eax] [edx] value [eax] modify [eax ebx ecx edx esi edi];
static UCHAR g_psd_ver[0x24];

void msi_init(void)
{
   g_psd_attach_rc = (USHORT)(idc_setup() || drv_find("ACPICA$ ", (USHORT *)(rb_lin + 268)));
}

static int msi_alloc(UCHAR *irq)
{
   ULONG tbl;
   int   rc;

   g_msi_cnt = 1; g_msi_v = 0;
   g_msi_stage = 1;
   if (g_psd_attach_rc)
      return -1;
   if (!g_psd_tbl) {
      KernSerialize16BitDD();
      tbl = dd_psd_call();
      KernUnserialize16BitDD();
      g_msi_stage = 2;
      if (!tbl || *(ULONG *)tbl != 0x8CUL)
         return -2;
      g_psd_req[0] = 0x8DUL;
      g_psd_req[1] = (ULONG)(void *)g_psd_ver;
      psd_call1(*(ULONG *)(tbl + 0x84), g_psd_req);
      g_psd_tbl = tbl;
   }
   g_msi_stage = 3;
   g_msi_addr[0] = 0;
   g_msi_addr[1] = (USHORT)(g_pci_bdf >> 8);
   g_msi_addr[2] = (USHORT)((g_pci_bdf >> 3) & 0x1F);
   g_msi_addr[3] = (USHORT)(g_pci_bdf & 7);
   rc = psd_call3(*(ULONG *)(g_psd_tbl + 4), g_msi_addr, &g_msi_cnt, &g_msi_v);
   g_msi_rc = rc;
   if (rc || !g_msi_v)
      return -3;
   *irq = g_msi_v;
   g_msi_stage = 4;
   return 0;
}

int irq_hook(void)
{
   USHORT rc;
   UCHAR  mv = 0;

   if (g_irq_force)
      g_pci_irq = g_irq_force;

   g_irq_calls++;
   if (g_irq_hooked)
      return 0;
   if (!g_nomsi && !g_irq_force) {
      int ar = 0;
      if (!g_msi)
         ar = msi_alloc(&mv);
      else
         mv = g_msi_irq;
      g_msi_ar = (USHORT)ar;
      g_msi_irq = mv;
      if (ar == 0) {
         g_msi_stage = 7;
         KernSerialize16BitDD();
         rc = dd_dh_setirq(dd_irq_offset(), mv, 0);
         KernUnserialize16BitDD();
         g_msi_sirq = rc;
         if (rc == 0) {
            g_msi = 1;
            g_pci_irq = mv;
            g_irq_hooked = 1;
            ndis_set_irq(mv);
            rm_irq_register(mv, 0);
            goto hooked;
         }
         g_msi_stage = 5;
      }
   }
   if (g_pci_irq == 0 || g_pci_irq == 0xFF)
      return -1;
   KernSerialize16BitDD();
   rc = dd_dh_setirq(dd_irq_offset(), g_pci_irq, 1);
   KernUnserialize16BitDD();
   if (rc)
      return -2;
   g_irq_hooked = 1;
   ndis_set_irq(g_pci_irq);
   rm_irq_register(g_pci_irq, 1);
hooked:
   KernSerialize16BitDD();
   rc = dd_dh_settimer(dd_timer_offset());
   KernUnserialize16BitDD();
   g_tmr_hooked = (USHORT)(rc == 0);
   return 0;
}

void irq_unhook(void)
{
   if (g_irq_hooked) {
      KernSerialize16BitDD();
      if (g_tmr_hooked) {
         dd_dh_resettimer(dd_timer_offset());
         g_tmr_hooked = 0;
      }
      dd_dh_unsetirq(g_pci_irq);
      KernUnserialize16BitDD();
      g_irq_hooked = 0;
   }
}
