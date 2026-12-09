/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * dbg.c - Status readout (\DEV\RTL8125$ READ), lightweight debug command channel
 * (\DEV\RTL8125$ WRITE), and optional COM1 serial trace helpers.
 *
 * Reading \DEV\RTL8125$ (e.g. "type \dev\rtl8125$") refreshes link status and outputs a
 * concise diagnostic summary (PCI ID/BAR/IRQ/MSI, RTL8125 stepping/XID, MAC address,
 * link speed/duplex, NDIS and DMA ring counters).
 */
#include "drv.h"
#include "ndis.h"

ULONG g_last_err;
const char *g_last_err_txt;

static char   g_out[1024];
static USHORT g_out_len;
static char   g_cmd[72];

void dbg_init(void)
{
   g_out_len = 0;
}

void tstr(const char *s)
{
   while (s && *s)
      tcom(*s++);
}

void th8(UCHAR b)
{
   static const char hx[] = "0123456789ABCDEF";
   tcom(hx[(b >> 4) & 0x0F]);
   tcom(hx[b & 0x0F]);
}

void th16(USHORT w)
{
   th8((UCHAR)(w >> 8));
   th8((UCHAR)(w & 0xFF));
}

void th32(ULONG v)
{
   th16((USHORT)(v >> 16));
   th16((USHORT)(v & 0xFFFF));
}

void tnl(void)
{
   tcom('\r');
   tcom('\n');
}

void dd_err(const char *what, ULONG v)
{
   g_last_err     = v;
   g_last_err_txt = what;
   tstr("ERR: ");
   tstr(what);
   tstr("=");
   th32(v);
   tnl();
}

static void putc_out(char c)
{
   if (g_out_len < sizeof(g_out) - 1)
      g_out[g_out_len++] = c;
}

static void puts_out(const char *s)
{
   while (s && *s)
      putc_out(*s++);
}

static void puthex_out(ULONG v, USHORT digits)
{
   static const char hx[] = "0123456789ABCDEF";
   USHORT i;

   for (i = digits; i > 0; i--)
      putc_out(hx[(v >> ((i - 1) * 4)) & 0x0FUL]);
}

static void putdec_out(ULONG v)
{
   char buf[12];
   USHORT n = 0;

   if (v == 0) {
      putc_out('0');
      return;
   }
   while (v && n < sizeof(buf)) {
      buf[n++] = (char)('0' + (v % 10UL));
      v /= 10UL;
   }
   while (n > 0)
      putc_out(buf[--n]);
}

static void putmac_out(const UCHAR *m)
{
   USHORT i;

   for (i = 0; i < 6; i++) {
      if (i) putc_out(':');
      puthex_out(m[i], 2);
   }
}

USHORT rtl8125_dbg_read(ULONG phys, USHORT max_len)
{
   ULONG rx_pkt, rx_bytes, tx_pkt, tx_bytes, rx_nobuf, tx_err, rx_crc;
   USHORT n;
   void *dst;

   if (max_len == 0)
      return 0;

   if (g_rtl.probed)
      rtl8125_poll_link();

   ndis_get_stats(&rx_pkt, &rx_bytes, &tx_pkt, &tx_bytes, &rx_nobuf, &tx_err, &rx_crc);

   g_out_len = 0;
   puts_out("RTL8125 OS/2 Driver " DRV_VERSION " (" DRV_BUILD ")\r\n");

   puts_out("PCI: ");
   puthex_out(g_pci_ven, 4); putc_out(':'); puthex_out(g_pci_dev, 4);
   puts_out(" rev="); puthex_out(g_pci_rev, 2);
   puts_out(" bdf="); puthex_out(g_pci_bdf, 4);
   puts_out(" BAR"); putdec_out(g_pci_bar_idx);
   puts_out("=0x"); puthex_out(g_bar0, 8);
   puts_out(" ("); putdec_out(g_bar_len >> 10); puts_out("KB)\r\n");

   puts_out("HW : ");
   puts_out(rtl8125_chip_name());
   puts_out(" XID=0x"); puthex_out(g_rtl.xid, 3);
   puts_out(" up="); putdec_out(g_rtl.up ? 1 : 0);
   puts_out(" MAC="); putmac_out(g_mymac);
   puts_out("\r\n");

   puts_out("LNK: ");
   if (g_rtl.link_up) {
      puts_out("UP ");
      putdec_out(g_rtl.link_speed_mbps);
      puts_out(" Mbps ");
      puts_out(g_rtl.full_duplex ? "Full-Duplex" : "Half-Duplex");
   } else {
      puts_out("DOWN");
   }
   puts_out(" (PHYstatus=0x"); puthex_out(g_rtl.last_phystatus, 2);
   puts_out(" PHYSR=0x"); puthex_out(g_rtl.last_physr, 4);
   puts_out(" filter=0x"); puthex_out(ndis_get_filter(), 4);
   puts_out(")\r\n");

   puts_out("IRQ: ");
   putdec_out(g_pci_irq);
   puts_out(g_msi ? " (MSI)" : " (INTx)");
   puts_out(" count="); putdec_out(g_irq_count);
   puts_out(" spur="); putdec_out(g_irq_spurious);
   puts_out(" hook="); putdec_out(g_hook_runs);
   puts_out(" tmr_poll="); putdec_out(g_tmr_found);
   puts_out(" coal="); putdec_out(g_cfg_coalesce); puts_out("us");
   puts_out("\r\n");

   puts_out("RX : pkts="); putdec_out(rx_pkt);
   puts_out(" bytes="); putdec_out(rx_bytes);
   puts_out(" crc="); putdec_out(rx_crc);
   puts_out(" nobuf="); putdec_out(rx_nobuf);
   puts_out(" hw_err="); putdec_out(g_rtl.rx_hw_err);
   puts_out("\r\n");

   puts_out("TX : pkts="); putdec_out(tx_pkt);
   puts_out(" bytes="); putdec_out(tx_bytes);
   puts_out(" err="); putdec_out(tx_err);
   puts_out(" cur="); putdec_out(g_rtl.cur_tx);
   puts_out(" dirty="); putdec_out(g_rtl.dirty_tx);
   puts_out("\r\n");

   n = g_out_len;
   if (n > max_len)
      n = max_len;
   dst = phys_ioremap(phys, (ULONG)n);
   if (!dst)
      return 0;
   rt_movmem(dst, g_out, n);
   phys_iounmap(dst);
   return n;
}

static USHORT decval(const char **pp)
{
   USHORT v = 0;
   const char *p = *pp;

   while (*p == ' ') p++;
   while (*p >= '0' && *p <= '9') {
      v = (USHORT)(v * 10 + (*p - '0'));
      p++;
   }
   *pp = p;
   return v;
}

static USHORT hexval(const char **pp)
{
   USHORT v = 0;
   const char *p = *pp;

   while (*p == ' ') p++;
   for (;;) {
      char c = *p;
      if (c >= '0' && c <= '9')      v = (USHORT)((v << 4) | (c - '0'));
      else if (c >= 'a' && c <= 'f') v = (USHORT)((v << 4) | (c - 'a' + 10));
      else if (c >= 'A' && c <= 'F') v = (USHORT)((v << 4) | (c - 'A' + 10));
      else break;
      p++;
   }
   *pp = p;
   return v;
}

void rtl8125_dbg_write(ULONG phys, USHORT n)
{
   const char *p;
   USHORT a, i;
   void *src;

   if (n == 0)
      return;
   if (n > sizeof(g_cmd) - 1)
      n = sizeof(g_cmd) - 1;
   src = phys_ioremap(phys, (ULONG)n);
   if (!src)
      return;
   rt_movmem(g_cmd, src, n);
   phys_iounmap(src);
   g_cmd[n] = 0;
   for (i = 0; i < n; i++) {
      if (g_cmd[i] == '\r' || g_cmd[i] == '\n' || g_cmd[i] == 0x1A) {
         g_cmd[i] = 0;
         break;
      }
   }

   p = g_cmd;
   while (*p == ' ') p++;
   if (p[0] == 'l' && p[1] == 'i' && p[2] == 'n' && p[3] == 'k') {
      rtl8125_poll_link();
   } else if (p[0] == 'r' && p[1] == 'e' && p[2] == 's' && p[3] == 'e' && p[4] == 't') {
      rtl8125_reset_mac();
   } else if (p[0] == 'c' && p[1] == 'o' && p[2] == 'a' && p[3] == 'l') {
      p += 4;
      rtl8125_set_coalesce(decval(&p));
   } else if (p[0] == 'r' && (p[1] == 'm' || p[1] == 'o' || p[1] == 'p')) {
      char kind = p[1];
      ULONG val = 0;
      p += 2;
      a = hexval(&p);
      if (g_rtl.probed) {
         if (kind == 'm')      val = mmio_rd32(a);
         else if (kind == 'o') val = rtl8125_mac_ocp_read(a);
         else                  val = (ULONG)rtl8125_phy_ocp_read(a);
         tcom_always('R'); tcom_always(kind);
         {
            static const char hx[] = "0123456789ABCDEF";
            for (i = 4; i > 0; i--) tcom_always(hx[(a >> ((i - 1) * 4)) & 0x0FU]);
            tcom_always('=');
            for (i = 8; i > 0; i--) tcom_always(hx[(val >> ((i - 1) * 4)) & 0x0FUL]);
            tcom_always('\r'); tcom_always('\n');
         }
      }
   }
}
