/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * strat.c - 32-bit strategy routine, Ring-0 INIT, KernVMLock segment locking, and clock
 * for the mixed 16/32-bit OS/2 Realtek RTL8125 2.5GbE PCIe Ethernet driver (RTL8125.OS2).
 *
 * Boot flow (mixed 16/32-bit LX PHYSDEVICE, based on psmedley/iwlwifi):
 *   1. R8125HL$ CMD_INIT (Ring 3, startup16.asm) saves DevHelpInit.
 *   2. RTL8125$ CMD_INIT (Ring 3, startup16.asm) opens R8125HL$ -> Ring 0 -> rt_init32().
 *      rt_init32() locks CODE32/DGROUP with KernVMLock, parses switches, runs mem_init()
 *      and pci_find().
 *   3. Back in Ring 3, startup16.asm registers with \DEV\PROTMAN$, reads \IBMCOM\PROTOCOL.INI
 *      in 256-byte chunks fed via R8125HL$ IOCtl -> ndis_pi_feed(), then closes R8125HL$ ->
 *      rt_init32_done() registers with RESMGR$ and builds the /V boot banner in msg_buf.
 *   4. Back in Ring 3, startup16.asm prints msg_buf via DosWrite(1, ...) and finishes INIT.
 *   5. CMD_INITCOMPLETE (Ring 0, task time) maps MMIO BAR, identifies chip XID, and reads
 *      the hardware MAC address into gSCT before NETBIND.EXE binds TCP/IP.
 */
#include "drv.h"
#include "ndis.h"

/* Compile-time check matching init16_base in os2/startup16.asm (1322 bytes) */
typedef char chk_init16_sz[(sizeof(INIT16_SHARED) == 1322) ? 1 : -1];

INIT16_SHARED *g_init16;
USHORT         g_data16_sel;
ULONG          g_cs32_start, g_cs32_len;
ULONG          g_ds32_start, g_ds32_len;

static USHORT    g_rd_pending;
static USHORT    g_opt_v, g_opt_q, g_opt_w, g_opt_bad, g_opt_b, g_opt_stop;
static KEEVMLock g_lock_code32, g_lock_data32;

void dd_step(USHORT n)
{
   USHORT i;

   tcom('['); tcom('S'); tcom((char)('0' + n / 10)); tcom((char)('0' + n % 10)); tcom(']');
   if (!g_opt_b)
      return;
   if (n >= 10) {
      dd_speaker(1);
      for (i = 0; i < 6; i++)
         dd_iodelay(60000);
      dd_speaker(0);
      dd_iodelay(60000);
      n = (USHORT)(n - 10);
   }
   for (i = 0; i < n; i++) {
      dd_speaker(1);
      dd_iodelay(50000);
      dd_speaker(0);
      dd_iodelay(50000);
   }
   for (i = 0; i < 6; i++)
      dd_iodelay(60000);
}

#define STOP_HERE(n)  (g_opt_stop == (n))

static void say(const char *s)
{
   const char *p;

   if (g_opt_q || !s)
      return;
   for (p = s; *p; p++) {
      tcom(*p);
      if (g_init16 && g_init16->msg_len < INIT16_MBUF_SZ - 3)
         g_init16->msg_buf[g_init16->msg_len++] = *p;
   }
   tcom(13); tcom(10);
   if (g_init16 && g_init16->msg_len < INIT16_MBUF_SZ - 2) {
      g_init16->msg_buf[g_init16->msg_len++] = '\r';
      g_init16->msg_buf[g_init16->msg_len++] = '\n';
   }
}

/* ---- Lock 32-bit CODE32 and DGROUP permanently into physical RAM -------------------- */
static int lock_segments32(void)
{
   ULONG b, e, sz;

   b = ((ULONG)_OffBeginDS32) & ~0xFFFUL;
   e = ((ULONG)_OffFinalDS32 + 0xFFFUL) & ~0xFFFUL;
   sz = (e > b) ? (e - b) : 4096UL;
   g_ds32_start = b;
   g_ds32_len   = sz;
   if (KernVMLock(KEE_VML_LONGLOCK, (void *)b, sz, &g_lock_data32, (KEEVMPageList *)-1, NULL))
      return -1;

   b = ((ULONG)_OffBeginCS32) & ~0xFFFUL;
   e = ((ULONG)_OffFinalCS32 + 0xFFFUL) & ~0xFFFUL;
   sz = (e > b) ? (e - b) : 4096UL;
   g_cs32_start = b;
   g_cs32_len   = sz;
   if (KernVMLock(KEE_VML_LONGLOCK, (void *)b, sz, &g_lock_code32, (KEEVMPageList *)-1, NULL))
      return -2;

   return 0;
}

/* ---- clock (KEE Global Info Segment) ------------------------------------------------ */
ULONG dd_ms(void)
{
   volatile ULONG *sis = (volatile ULONG *)_KernSISData;
   return sis[1];                               /* SIS_MsCount at byte offset +4 */
}

#define EVT_SLEEP 0x52383201UL

void dd_msleep(USHORT ms)
{
   KernBlock(EVT_SLEEP, (ULONG)ms, KEE_BLOCK_NOSIGNALS, NULL, NULL);
}

/* ---- switches ----------------------------------------------------------------------- */
static void parse_args(const char *p)
{
   char c;

   if (!p)
      return;
   while (*p) {
      if (*p == '/') {
         c = (char)(p[1] & 0xDF);
         if (c == 'V')      g_opt_v = 1;
         else if (c == 'Q') g_opt_q = 1;
         else if (c == 'W') g_opt_w = 1;
         else if (c == 'B') g_opt_b = 1;
         else if (c == 'S' && p[2] >= '1' && p[2] <= '9') g_opt_stop = (USHORT)(p[2] - '0');
         else if (c == 'A' && (p[2] & 0xDF) == 'A') ;
         else               g_opt_bad = 1;
      }
      p++;
   }
}

/* ---- Ring-0 INIT phase 1 (called from startup16.asm -> rt32.asm:INIT32_) ------------ */
void __cdecl rt_init32(FARPTR16 rp_fp16, USHORT data16_sel, USHORT off_init16, USHORT off_ndis16)
{
   RP_INIT *rp;
   const char *args = NULL;

   tcom('I'); tcom('0');
   g_data16_sel = data16_sel;
   g_init16 = (INIT16_SHARED *)rt_virt16_to_lin(MAKE_FP16(data16_sel, off_init16));
   ndis_setup_16(data16_sel, off_ndis16);

   if (lock_segments32()) {
      say(DRV_NAME ": could not be loaded: KernVMLock failed on 32-bit segments.");
      if (g_init16)
         g_init16->init_rc = STDON | STERR | ERROR_I24_GEN_FAILURE;
      return;
   }

   rp = (RP_INIT *)rt_virt16_to_lin(rp_fp16);
   if (rp && FP16_VALID(rp->Args))
      args = (const char *)rt_virt16_to_lin(rp->Args);
   parse_args(args);
   if (rp)
      rp->Data1 = 0;

   dd_step(1);
   if (STOP_HERE(1)) { g_init16->init_stop = 1; return; }

   if (mem_init()) {
      say(DRV_NAME ": could not be loaded: no memory for DMA buffers or selectors.");
      g_init16->init_rc = STDON | STERR | ERROR_I24_GEN_FAILURE;
      return;
   }
   tcom('I'); tcom('1');
   dd_step(2);
   if (STOP_HERE(2)) { g_init16->init_stop = 2; return; }

   if (pci_find()) {
      say(DRV_NAME ": could not be loaded: no supported Realtek RTL8125 PCIe adapter found.");
      g_init16->init_rc = STDON | STERR | ERROR_I24_GEN_FAILURE;
      return;
   }
   if (!g_bar0) {
      say(DRV_NAME ": could not be loaded: adapter MMIO BAR is missing or above 4 GB.");
      g_init16->init_rc = STDON | STERR | ERROR_I24_GEN_FAILURE;
      return;
   }
   msi_init();
   ndis_set_irq(g_pci_irq);
   rtl8125_init_state();
   dbg_init();
   dd_step(3);
   if (STOP_HERE(3)) { g_init16->init_stop = 3; return; }

   /* MMIO BAR is mapped at CMD_INITCOMPLETE (task time), not during early INIT */
   tcom('I'); tcom('2');
   dd_step(4);
   if (STOP_HERE(4)) { g_init16->init_stop = 4; return; }
}

/* ---- Ring-0 INIT phase 2 (called from R8125HL$ CMD_CLOSE after PROTMAN$/PROTOCOL.INI) */
void __cdecl rt_init32_done(void)
{
   USHORT nrc;

   if (!g_init16 || g_init16->init_rc || g_init16->init_stop)
      return;

   nrc = g_init16->ndis_reg_rc;
   ndis_set_registered((USHORT)(nrc == 0));
   ndis_pi_flush();
   if (!g_norm)
      rm_register();
   dd_step(5);
   if (STOP_HERE(5))
      return;

   tcom('I'); tcom('3');
   dd_step(6);
   if (STOP_HERE(6))
      return;

   if (g_opt_bad)
      say(DRV_NAME ": warning - unknown option ignored (valid: /V /Q /W /B /S1../S9 /AA).");
   if (g_opt_v) {
      static char lanmsg[] = DRV_NAME ": TCP/IP interface: lan0.";

      say(DRV_NAME ": Realtek RTL8125 2.5GbE PCIe Ethernet driver for OS/2.");
      say(DRV_NAME ": Version " DRV_VERSION "  Build " DRV_BUILD "  Date " __DATE__ " " __TIME__ ".");
      say(nrc == 0 ? DRV_NAME ": NDIS 2.0.1 MAC registered with Protocol Manager (" DRV_NIF ")."
                   : DRV_NAME ": NDIS MAC not registered (missing [" DRV_NIF "] in PROTOCOL.INI?).");
      lanmsg[sizeof(lanmsg) - 3] = (char)(g_lannum < 10 ? '0' + g_lannum : '?');
      say(lanmsg);
      say(DRV_NAME ": Status/diagnostics device: \\DEV\\RTL8125$.");
   }
   if (g_opt_w)
      say(DRV_NAME ": pausing 30 seconds at INITCOMPLETE (/W).");
   dd_step(7);
}

/* ---- INIT COMPLETE: runs at Ring-0 task time before NETBIND.EXE --------------------- */
static void rt_initdone(RPH *rp)
{
   USHORT i;

   dd_step(8);
   if (g_opt_w && !g_opt_q)
      for (i = 0; i < 30 * 20; i++)
         dd_msleep(50);

   /* Map MMIO BAR, detect RTL8125 chip revision, and load MAC address into gSCT */
   rtl8125_probe_hw();
   dd_step(9);
   rp->Status |= STDON;
}

/* ---- 32-bit post-INIT strategy routine (called from startup16.asm -> STRATEGY32_) ---- */
USHORT __cdecl rt_strategy32(FARPTR16 rp_fp16)
{
   USHORT sel = FP16_SEL(rp_fp16);
   USHORT off = FP16_OFF(rp_fp16);
   union {
      RPH          rph;
      RP_OPENCLOSE oc;
      RP_RW        rw;
      RP_GENIOCTL  io;
   } rp;

   if (!FP16_VALID(rp_fp16))
      return STDON | STERR | ERROR_I24_GEN_FAILURE;

   copy_from_sel16(&rp.rph, sel, off, (USHORT)sizeof(RPH));
   rp.rph.Status = 0;

   switch (rp.rph.Cmd) {
   case CMD_INITCOMPLETE:
      rt_initdone(&rp.rph);
      break;

   case CMD_OPEN:
      g_rd_pending = 1;
      rp.rph.Status |= STDON;
      break;

   case CMD_CLOSE:
      rp.rph.Status |= STDON;
      break;

   case CMD_WRITE:
      copy_from_sel16(&rp.rw, sel, off, (USHORT)sizeof(RP_RW));
      rp.rph.Status = 0;
      rtl8125_dbg_write(rp.rw.Xfer, rp.rw.Count);
      rp.rph.Status |= STDON;
      break;

   case CMD_READ: {
      USHORT cnt = 0;

      copy_from_sel16(&rp.rw, sel, off, (USHORT)sizeof(RP_RW));
      rp.rph.Status = 0;
      if (g_rd_pending) {
         g_rd_pending = 0;
         cnt = rtl8125_dbg_read(rp.rw.Xfer, rp.rw.Count);
      }
      copy_to_sel16(sel, (USHORT)(off + 18), &cnt, (USHORT)sizeof(cnt));
      rp.rph.Status |= STDON;
      break;
   }

   case CMD_GENIOCTL:
      /* Pure Ethernet NDIS driver: no GenMAC IOCtl interface */
      rp.rph.Status |= STDON | STERR | ERROR_I24_BAD_COMMAND;
      break;

   case CMD_SHUTDOWN:
      rtl8125_shutdown();
      rp.rph.Status |= STDON;
      break;

   default:
      rp.rph.Status |= STDON | STERR | ERROR_I24_BAD_COMMAND;
      break;
   }

   return rp.rph.Status;
}
