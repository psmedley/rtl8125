/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * rtl8125_hw.c - Realtek RTL8125 2.5GbE PCIe hardware probe, stepping identification,
 * MAC OCP/ERI/EPHY/CSI access, MAC address & multicast CRC32 filtering, and
 * hardware init/start/stop/reset sequences.
 *
 * Derived from mainline Linux drivers/net/ethernet/realtek/r8169_main.c.
 */
#include "drv.h"
#include "ndis.h"

RTL8125_STATE g_rtl;
static USHORT g_ocp_lock;

/* ---- PCI match table ---------------------------------------------------------------- */
int rtl8125_pci_match(USHORT ven, USHORT dev, USHORT subven, USHORT subdev)
{
   (void)subven; (void)subdev;
   if (ven != PCI_VEN_REALTEK)
      return 0;
   if (dev == PCI_DEV_RTL8125 || dev == PCI_DEV_KILLER_E3000 || dev == PCI_DEV_RTL8125_OEM)
      return 1;
   return 0;
}

const char *rtl8125_chip_name(void)
{
   return g_rtl.chip_name ? g_rtl.chip_name : "Realtek RTL8125";
}

void rtl8125_init_state(void)
{
   rt_setmem(&g_rtl, 0, (USHORT)sizeof(g_rtl));
   g_rtl.chip_name = "Realtek RTL8125";
   g_rtl.irq_mask  = RTL8125_IRQ_MASK;
}

/* ---- Register helpers --------------------------------------------------------------- */
static void rtl_unlock_cfg(void) { mmio_wr8(RTL_CFG9346, CFG9346_UNLOCK); }
static void rtl_lock_cfg(void)   { mmio_wr8(RTL_CFG9346, CFG9346_LOCK);   }
static void rtl_pci_commit(void) { (void)mmio_rd8(RTL_CFG9346);           }

USHORT rtl8125_mac_ocp_read(USHORT reg)
{
   USHORT fl, val;

   if (reg & 1U)
      return 0;
   fl = rt_irq_save();
   rt_lock_acquire(&g_ocp_lock, (USHORT)(rt_cpu_id() + 1));
   mmio_wr32(RTL_OCPDR, ((ULONG)reg) << 15);
   val = (USHORT)(mmio_rd32(RTL_OCPDR) & 0xFFFFUL);
   rt_lock_release(&g_ocp_lock);
   rt_irq_restore(fl);
   return val;
}

void rtl8125_mac_ocp_write(USHORT reg, USHORT val)
{
   USHORT fl;

   if (reg & 1U)
      return;
   fl = rt_irq_save();
   rt_lock_acquire(&g_ocp_lock, (USHORT)(rt_cpu_id() + 1));
   mmio_wr32(RTL_OCPDR, OCPAR_FLAG | (((ULONG)reg) << 15) | (ULONG)val);
   rt_lock_release(&g_ocp_lock);
   rt_irq_restore(fl);
}

void rtl8125_mac_ocp_modify(USHORT reg, USHORT mask, USHORT set)
{
   USHORT fl, val;

   if (reg & 1U)
      return;
   fl = rt_irq_save();
   rt_lock_acquire(&g_ocp_lock, (USHORT)(rt_cpu_id() + 1));
   mmio_wr32(RTL_OCPDR, ((ULONG)reg) << 15);
   val = (USHORT)(mmio_rd32(RTL_OCPDR) & 0xFFFFUL);
   val = (USHORT)((val & ~mask) | set);
   mmio_wr32(RTL_OCPDR, OCPAR_FLAG | (((ULONG)reg) << 15) | (ULONG)val);
   rt_lock_release(&g_ocp_lock);
   rt_irq_restore(fl);
}

/* ---- CSI indirect PCIe extended config access --------------------------------------- */
static ULONG rtl_csi_read(USHORT addr)
{
   ULONG fn = (ULONG)(g_pci_bdf & 7U);
   USHORT i;

   mmio_wr32(RTL_CSIAR, ((ULONG)addr & CSIAR_ADDR_MASK) | (fn << 16) | CSIAR_BYTE_ENABLE);
   for (i = 0; i < 100; i++) {
      if (mmio_rd32(RTL_CSIAR) & CSIAR_FLAG)
         return mmio_rd32(RTL_CSIDR);
      dd_udelay(10);
   }
   return 0xFFFFFFFFUL;
}

static void rtl_csi_write(USHORT addr, ULONG val)
{
   ULONG fn = (ULONG)(g_pci_bdf & 7U);
   USHORT i;

   mmio_wr32(RTL_CSIDR, val);
   mmio_wr32(RTL_CSIAR, CSIAR_WRITE_CMD | ((ULONG)addr & CSIAR_ADDR_MASK) |
                        CSIAR_BYTE_ENABLE | (fn << 16));
   for (i = 0; i < 100; i++) {
      if (!(mmio_rd32(RTL_CSIAR) & CSIAR_FLAG))
         return;
      dd_udelay(10);
   }
}

static void rtl_set_def_aspm_entry_latency(void)
{
   /* L0 7us, L1 16us -> 0x27 in byte 0x70F (top byte of CSI dword 0x70C) */
   ULONG v = rtl_csi_read(0x070CU);
   if (v != 0xFFFFFFFFUL)
      rtl_csi_write(0x070CU, (v & 0x00FFFFFFUL) | (0x27UL << 24));
}

/* ---- ERI indirect access (for RTL8125BP DASH/OOB) ----------------------------------- */
static ULONG rtl_eri_read_type(USHORT addr, ULONG type)
{
   USHORT i;

   mmio_wr32(RTL_ERIAR, ERIAR_READ_CMD | type | ERIAR_MASK_1111 | (ULONG)addr);
   for (i = 0; i < 100; i++) {
      if (mmio_rd32(RTL_ERIAR) & ERIAR_FLAG)
         return mmio_rd32(RTL_ERIDR);
      dd_udelay(100);
   }
   return 0xFFFFFFFFUL;
}

static void rtl_eri_write_type(USHORT addr, ULONG mask, ULONG val, ULONG type)
{
   USHORT i;

   mmio_wr32(RTL_ERIDR, val);
   mmio_wr32(RTL_ERIAR, ERIAR_WRITE_CMD | type | mask | (ULONG)addr);
   for (i = 0; i < 100; i++) {
      if (!(mmio_rd32(RTL_ERIAR) & ERIAR_FLAG))
         return;
      dd_udelay(100);
   }
}

static void rtl8125bp_driver_start(void)
{
   rtl_eri_write_type(0x0014U, 0x00001000UL, OOB_CMD_DRIVER_START, ERIAR_OOB);
   rtl_eri_write_type(0x0018U, 0x00001000UL, 0x00UL, ERIAR_OOB);
   rtl_eri_write_type(0x0010U, 0x00001000UL, 0x01UL, ERIAR_OOB);
}

static void rtl8125bp_driver_stop(void)
{
   rtl_eri_write_type(0x0014U, 0x00001000UL, OOB_CMD_DRIVER_STOP, ERIAR_OOB);
   rtl_eri_write_type(0x0018U, 0x00001000UL, 0x00UL, ERIAR_OOB);
   rtl_eri_write_type(0x0010U, 0x00001000UL, 0x01UL, ERIAR_OOB);
}

/* ---- PCIe EPHY access (MMIO 0x80) --------------------------------------------------- */
static USHORT rtl_ephy_read(USHORT reg)
{
   USHORT i;

   mmio_wr32(RTL_EPHYAR, ((ULONG)reg & EPHYAR_REG_MASK_8125) << EPHYAR_REG_SHIFT);
   for (i = 0; i < 100; i++) {
      ULONG v = mmio_rd32(RTL_EPHYAR);
      if (v & EPHYAR_FLAG)
         return (USHORT)(v & EPHYAR_DATA_MASK);
      dd_udelay(10);
   }
   return 0xFFFFU;
}

static void rtl_ephy_write(USHORT reg, USHORT val)
{
   USHORT i;

   mmio_wr32(RTL_EPHYAR, EPHYAR_WRITE_CMD | ((ULONG)val & EPHYAR_DATA_MASK) |
                         (((ULONG)reg & EPHYAR_REG_MASK_8125) << EPHYAR_REG_SHIFT));
   for (i = 0; i < 100; i++) {
      if (!(mmio_rd32(RTL_EPHYAR) & EPHYAR_FLAG))
         break;
      dd_udelay(10);
   }
   dd_udelay(10);
}

typedef struct {
   USHORT offset;
   USHORT mask;
   USHORT bits;
} EPHY_INFO;

static void rtl_ephy_init(const EPHY_INFO *e, USHORT count)
{
   USHORT i;

   for (i = 0; i < count; i++) {
      USHORT w = (USHORT)((rtl_ephy_read(e[i].offset) & ~e[i].mask) | e[i].bits);
      rtl_ephy_write(e[i].offset, w);
   }
}

/* ---- IRQ mask/ack & FIFO / Reset helpers -------------------------------------------- */
static void rtl_irq_mask_and_ack(void)
{
   mmio_wr32(RTL_INTRMASK_8125, 0UL);
   mmio_wr32(RTL_INTRSTATUS_8125, 0xFFFFFFFFUL);
   rtl_pci_commit();
}

static void rtl_wait_ll_share_fifo_ready(void)
{
   USHORT i;
   for (i = 0; i < 42; i++) {
      if (mmio_rd8(RTL_MCU) & MCU_LINK_LIST_RDY)
         return;
      dd_udelay(100);
   }
}

static void rtl_wait_txrx_fifo_empty(void)
{
   USHORT i;

   if (g_rtl.ver != RTL_VER_8125A)
      mmio_wr8(RTL_CHIPCMD, (UCHAR)(mmio_rd8(RTL_CHIPCMD) | CMD_STOPREQ));

   for (i = 0; i < 42; i++) {
      if ((mmio_rd8(RTL_MCU) & MCU_RXTX_EMPTY) == MCU_RXTX_EMPTY)
         break;
      dd_udelay(100);
   }

   if (g_rtl.ver != RTL_VER_8125A) {
      for (i = 0; i < 42; i++) {
         if ((mmio_rd16(RTL_INTRMITIGATE) & 0x0103U) == 0x0103U)
            break;
         dd_udelay(100);
      }
   }
}

static void rtl_enable_rxdvgate(void)
{
   mmio_wr32(RTL_MISC, mmio_rd32(RTL_MISC) | MISC_RXDV_GATED_EN);
   dd_msleep(2);
   rtl_wait_txrx_fifo_empty();
}

static void rtl_disable_rxdvgate(void)
{
   mmio_wr32(RTL_MISC, mmio_rd32(RTL_MISC) & ~MISC_RXDV_GATED_EN);
}

static void rtl_hw_reset(void)
{
   USHORT i;

   mmio_wr8(RTL_CHIPCMD, CMD_RESET);
   for (i = 0; i < 100; i++) {
      if (!(mmio_rd8(RTL_CHIPCMD) & CMD_RESET))
         return;
      dd_udelay(100);
   }
}

static void rtl_hw_init_8125(void)
{
   rtl_enable_rxdvgate();
   mmio_wr8(RTL_CHIPCMD, (UCHAR)(mmio_rd8(RTL_CHIPCMD) & ~(CMD_TX_ENB | CMD_RX_ENB)));
   dd_msleep(1);
   mmio_wr8(RTL_MCU, (UCHAR)(mmio_rd8(RTL_MCU) & ~MCU_NOW_IS_OOB));

   rtl8125_mac_ocp_modify(0xE8DEU, 0x4000U, 0x0000U);
   rtl_wait_ll_share_fifo_ready();

   rtl8125_mac_ocp_write(0xC0AAU, 0x07D0U);
   rtl8125_mac_ocp_write(0xC0A6U, 0x0150U);
   rtl8125_mac_ocp_write(0xC01EU, 0x5555U);
   rtl_wait_ll_share_fifo_ready();
}

static void rtl_init_rxcfg(void)
{
   ULONG v = RX_FETCH_DFLT_8125 | RX_DMA_BURST_UNLIM;
   if (g_rtl.ver != RTL_VER_8125A)
      v |= RX_PAUSE_SLOT_ON;
   mmio_wr32(RTL_RXCONFIG, v);
}

/* ---- Chip version identification ---------------------------------------------------- */
static void rtl_identify_chip(void)
{
   ULONG txcfg, xid;

   txcfg = mmio_rd32(RTL_TXCONFIG);
   xid = (txcfg >> 20) & 0xFCFUL;
   g_rtl.xid = xid;

   if ((xid & 0x7CFUL) == 0x609UL) {
      g_rtl.ver = RTL_VER_8125A;  g_rtl.chip_name = "RTL8125A";
   } else if ((xid & 0x7CFUL) == 0x641UL) {
      g_rtl.ver = RTL_VER_8125B;  g_rtl.chip_name = "RTL8125B";
   } else if ((xid & 0x7CFUL) == 0x688UL || (xid & 0x7CFUL) == 0x689UL) {
      g_rtl.ver = RTL_VER_8125D;  g_rtl.chip_name = "RTL8125D";
   } else if ((xid & 0x7CFUL) == 0x68AUL) {
      g_rtl.ver = RTL_VER_8125D;  g_rtl.chip_name = "RTL8125K";
   } else if ((xid & 0x7CFUL) == 0x68BUL) {
      g_rtl.ver = RTL_VER_8125D;  g_rtl.chip_name = "RTL9151A";
   } else if ((xid & 0x7CFUL) == 0x708UL) {
      g_rtl.ver = RTL_VER_8125CP; g_rtl.chip_name = "RTL8125CP";
   } else if ((xid & 0x7CFUL) == 0x681UL) {
      g_rtl.ver = RTL_VER_8125BP; g_rtl.chip_name = "RTL8125BP";
   } else if ((xid & 0x7CFUL) == 0x7C8UL) {
      ULONG xid2 = mmio_rd32(RTL_TXCONFIG_V2);
      g_rtl.ver = RTL_VER_8125D;
      g_rtl.chip_name = ((xid2 & 0x7FFFFFFFUL) == 0UL) ? "RTL9151AS" : "RTL8125 (ext)";
   } else {
      g_rtl.ver = RTL_VER_8125D;
      g_rtl.chip_name = "RTL8125";
   }
}

/* ---- MAC address reading & programming ---------------------------------------------- */
static int is_valid_mac(const UCHAR *m)
{
   USHORT i, z = 0, ff = 0;

   if (m[0] & 1)                                /* multicast bit must be 0 */
      return 0;
   for (i = 0; i < 6; i++) {
      if (m[i] == 0x00) z++;
      if (m[i] == 0xFF) ff++;
   }
   return (z < 6 && ff < 6);
}

static void rtl_read_mac_reg(UCHAR *mac, ULONG reg)
{
   USHORT i;
   for (i = 0; i < 6; i++)
      mac[i] = mmio_rd8(reg + i);
}

void rtl8125_set_station_addr(const UCHAR *mac)
{
   ULONG lo, hi;

   if (!g_rtl.probed)
      return;
   lo = ((ULONG)mac[0]) | ((ULONG)mac[1] << 8) |
        ((ULONG)mac[2] << 16) | ((ULONG)mac[3] << 24);
   hi = ((ULONG)mac[4]) | ((ULONG)mac[5] << 8);

   rtl_unlock_cfg();
   mmio_wr32(RTL_MAC4, hi);
   rtl_pci_commit();
   mmio_wr32(RTL_MAC0, lo);
   rtl_pci_commit();
   rtl_lock_cfg();
}

static void rtl_load_mac_address(void)
{
   UCHAR mac[6];

   if (g_cfg_mac_set && is_valid_mac(g_cfg_mac)) {
      rt_movmem(mac, g_cfg_mac, 6);
   } else {
      rtl_read_mac_reg(mac, RTL_MAC0_BKP);
      if (!is_valid_mac(mac))
         rtl_read_mac_reg(mac, RTL_MAC0);
      if (!is_valid_mac(mac)) {
         mac[0] = 0x02; mac[1] = 0xE0; mac[2] = 0x4C;
         mac[3] = 0x81; mac[4] = 0x25; mac[5] = 0x01;
      }
   }
   ndis_set_mac(mac);
   rtl8125_set_station_addr(mac);
}

/* ---- Ethernet CRC32 for RTL8125 multicast hash (matches Linux ether_crc()) ---------- */
static ULONG bitrev32(ULONG x)
{
   ULONG r = 0;
   USHORT i;

   for (i = 0; i < 32; i++) {
      r = (r << 1) | (x & 1UL);
      x >>= 1;
   }
   return r;
}

static ULONG swab32(ULONG x)
{
   return ((x & 0x000000FFUL) << 24) |
          ((x & 0x0000FF00UL) <<  8) |
          ((x & 0x00FF0000UL) >>  8) |
          ((x & 0xFF000000UL) >> 24);
}

static ULONG ether_crc6(const UCHAR *addr)
{
   ULONG crc = 0xFFFFFFFFUL;
   USHORT i, b;

   for (i = 0; i < 6; i++) {
      crc ^= (ULONG)addr[i];
      for (b = 0; b < 8; b++) {
         if (crc & 1UL)
            crc = (crc >> 1) ^ 0xEDB88320UL;
         else
            crc >>= 1;
      }
   }
   return bitrev32(crc);
}

void rtl8125_set_rx_mode(void)
{
   USHORT filt;
   ULONG  rx_mode = 0;
   ULONG  mc_filter[2];
   ULONG  tmp;
   UCHAR  mclist[MAX_MC_ADDRS][6];
   USHORT n_mc, i;

   if (!g_rtl.probed)
      return;

   filt = ndis_get_filter();
   mc_filter[0] = 0UL;
   mc_filter[1] = 0UL;

   if (filt & PACK_FILTER_PROMISCS) {
      rx_mode = RX_ACCEPT_ALLPHYS | RX_ACCEPT_MYPHYS | RX_ACCEPT_MCAST | RX_ACCEPT_BCAST;
      mc_filter[0] = 0xFFFFFFFFUL;
      mc_filter[1] = 0xFFFFFFFFUL;
   } else {
      if (filt & PACK_FILTER_DIRECT_MC)
         rx_mode |= RX_ACCEPT_MYPHYS;
      if (filt & PACK_FILTER_BROADCAST)
         rx_mode |= RX_ACCEPT_BCAST;
      if (filt & PACK_FILTER_DIRECT_MC) {
         n_mc = ndis_get_mclist(mclist, MAX_MC_ADDRS);
         if (n_mc > 0) {
            rx_mode |= RX_ACCEPT_MCAST;
            for (i = 0; i < n_mc; i++) {
               ULONG bit_nr = ether_crc6(mclist[i]) >> 26;
               mc_filter[bit_nr >> 5] |= (1UL << (bit_nr & 31UL));
            }
            /* RTL8125 byte-swaps & word-swaps MAR0/MAR4 just like Linux r8169 (> VER_06) */
            tmp = mc_filter[0];
            mc_filter[0] = swab32(mc_filter[1]);
            mc_filter[1] = swab32(tmp);
         }
      }
   }

   mmio_wr32(RTL_MAR4, mc_filter[1]);
   mmio_wr32(RTL_MAR0, mc_filter[0]);

   tmp = mmio_rd32(RTL_RXCONFIG);
   mmio_wr32(RTL_RXCONFIG, (tmp & ~RX_ACCEPT_OK_MASK) | rx_mode);
}

/* ---- Hardware Start sequence (from Linux r8169 rtl_hw_start_8125*) ------------------ */
static void rtl_hw_start_8125_common(void)
{
   USHORT i;

   /* Disable L2/L3 ready state */
   mmio_wr8(RTL_CONFIG3, (UCHAR)(mmio_rd8(RTL_CONFIG3) & ~CFG3_RDY_TO_L23));

   mmio_wr16(0x0382UL, 0x221BU);
   mmio_wr32(RTL_RSS_CTRL_8125, 0UL);
   mmio_wr16(RTL_Q_NUM_CTRL_8125, 0U);

   /* Disable UPS */
   rtl8125_mac_ocp_modify(0xD40AU, 0x0010U, 0x0000U);

   mmio_wr8(RTL_CONFIG1, (UCHAR)(mmio_rd8(RTL_CONFIG1) & ~0x10U));

   rtl8125_mac_ocp_write(0xC140U, 0xFFFFU);
   rtl8125_mac_ocp_write(0xC142U, 0xFFFFU);

   rtl8125_mac_ocp_modify(0xD3E2U, 0x0FFFU, 0x03A9U);
   rtl8125_mac_ocp_modify(0xD3E4U, 0x00FFU, 0x0000U);
   rtl8125_mac_ocp_modify(0xE860U, 0x0000U, 0x0080U);

   /* Disable new TX descriptor format -> use classic 16-byte TX descriptors */
   rtl8125_mac_ocp_modify(0xEB58U, 0x0001U, 0x0000U);

   if (g_rtl.ver == RTL_VER_8125B)
      rtl8125_mac_ocp_modify(0xE614U, 0x0700U, 0x0200U);
   else
      rtl8125_mac_ocp_modify(0xE614U, 0x0700U, 0x0300U);

   if (g_rtl.ver == RTL_VER_8125B)
      rtl8125_mac_ocp_modify(0xE63EU, 0x0C30U, 0x0000U);
   else
      rtl8125_mac_ocp_modify(0xE63EU, 0x0C30U, 0x0020U);

   rtl8125_mac_ocp_modify(0xC0B4U, 0x0000U, 0x000CU);
   rtl8125_mac_ocp_modify(0xEB6AU, 0x00FFU, 0x0033U);
   rtl8125_mac_ocp_modify(0xEB50U, 0x03E0U, 0x0040U);
   rtl8125_mac_ocp_modify(0xE056U, 0x00F0U, 0x0000U);
   rtl8125_mac_ocp_modify(0xE040U, 0x1000U, 0x0000U);
   rtl8125_mac_ocp_modify(0xEA1CU, 0x0003U, 0x0001U);
   rtl8125_mac_ocp_modify(0xEA1CU, 0x0004U, 0x0000U);
   rtl8125_mac_ocp_modify(0xE0C0U, 0x4F0FU, 0x4403U);
   rtl8125_mac_ocp_modify(0xE052U, 0x0080U, 0x0068U);
   rtl8125_mac_ocp_modify(0xD430U, 0x0FFFU, 0x047FU);

   rtl8125_mac_ocp_modify(0xEA1CU, 0x0004U, 0x0000U);
   rtl8125_mac_ocp_modify(0xEB54U, 0x0000U, 0x0001U);
   dd_udelay(1);
   rtl8125_mac_ocp_modify(0xEB54U, 0x0001U, 0x0000U);
   mmio_wr16(0x1880UL, (USHORT)(mmio_rd16(0x1880UL) & ~0x0030U));

   rtl8125_mac_ocp_write(0xE098U, 0xC302U);

   for (i = 0; i < 10; i++) {
      if (!(rtl8125_mac_ocp_read(0xE00EU) & 0x2000U))
         break;
      dd_msleep(1);
   }

   rtl_disable_rxdvgate();
}

static void rtl_hw_start(void)
{
   static const EPHY_INFO e_info_8125a[] = {
      { 0x04, 0xFFFF, 0xD000 }, { 0x0A, 0xFFFF, 0x8653 },
      { 0x23, 0xFFFF, 0xAB66 }, { 0x20, 0xFFFF, 0x9455 },
      { 0x21, 0xFFFF, 0x99FF }, { 0x29, 0xFFFF, 0xFE04 },
      { 0x44, 0xFFFF, 0xD000 }, { 0x4A, 0xFFFF, 0x8653 },
      { 0x63, 0xFFFF, 0xAB66 }, { 0x60, 0xFFFF, 0x9455 },
      { 0x61, 0xFFFF, 0x99FF }, { 0x69, 0xFFFF, 0xFE04 }
   };
   static const EPHY_INFO e_info_8125b[] = {
      { 0x0B, 0xFFFF, 0xA908 }, { 0x1E, 0xFFFF, 0x20EB },
      { 0x4B, 0xFFFF, 0xA908 }, { 0x5E, 0xFFFF, 0x20EB },
      { 0x22, 0x0030, 0x0020 }, { 0x62, 0x0030, 0x0020 }
   };
   ULONG off;

   rtl_unlock_cfg();

   /* Disable chip ASPM and CLKREQ before EPHY access (OS/2 does not manage PCIe ASPM) */
   rtl8125_mac_ocp_modify(0xE092U, 0x00FFU, 0x0000U);
   mmio_wr8(RTL_CONFIG2, (UCHAR)(mmio_rd8(RTL_CONFIG2) & ~CFG2_CLKREQ_EN));
   mmio_wr8(RTL_CONFIG5, (UCHAR)(mmio_rd8(RTL_CONFIG5) & ~CFG5_ASPM_EN));

   /* Clean CPlusCmd: no hardware VLAN stripping or RX checksum offload needed for NDIS 2.0.1 */
   mmio_wr16(RTL_CPLUSCMD, 0x0000U);

   /* EEE TX idle timer (MTU 1500 + ETH_HLEN 14 + 0x20 = 0x060E) */
   mmio_wr16(RTL_EEE_TXIDLE_8125, 1500U + 14U + 0x20U);

   /* Disable interrupt vector mapping, hardware timer interrupts, and interrupt coalescing */
   mmio_wr8(RTL_INT_CFG0_8125, 0x00U);
   mmio_wr32(RTL_TIMERINT0, 0UL);
   mmio_wr32(RTL_TIMERINT1, 0UL);
   mmio_wr32(RTL_TIMERINT2, 0UL);
   mmio_wr32(RTL_TIMERINT3, 0UL);
   if (g_rtl.ver == RTL_VER_8125B) {
      for (off = 0x0A00UL; off < 0x0A80UL; off += 4UL)
         mmio_wr32(off, 0UL);
      mmio_wr16(RTL_INT_CFG1_8125, 0x0000U);
   } else {
      for (off = 0x0A00UL; off < 0x0B00UL; off += 4UL)
         mmio_wr32(off, 0UL);
   }

   /* Enable extended tally counters */
   rtl8125_mac_ocp_modify(0xEA84U, 0x0000U, 0x0003U);

   /* Per-stepping PCIe EPHY tuning */
   rtl_set_def_aspm_entry_latency();
   if (g_rtl.ver == RTL_VER_8125A)
      rtl_ephy_init(e_info_8125a, (USHORT)(sizeof(e_info_8125a) / sizeof(e_info_8125a[0])));
   else if (g_rtl.ver == RTL_VER_8125B)
      rtl_ephy_init(e_info_8125b, (USHORT)(sizeof(e_info_8125b) / sizeof(e_info_8125b[0])));

   rtl_hw_start_8125_common();

   /* Enable exit-L1 triggers */
   rtl8125_mac_ocp_modify(0xC0ACU, 0x0000U, 0x1F80U);

   /* RX max packet size and TX/RX descriptor ring physical addresses (32-bit physical) */
   mmio_wr16(RTL_RXMAXSIZE, RTL_RX_DMA_BUF_SIZE);
   mmio_wr32(RTL_TXDESC_ADDR_HI, 0UL);
   mmio_wr32(RTL_TXDESC_ADDR_LO, g_rtl.tx_ring_dma.phys);
   mmio_wr32(RTL_RXDESC_ADDR_HI, 0UL);
   mmio_wr32(RTL_RXDESC_ADDR_LO, g_rtl.rx_ring_dma.phys);
   mmio_wr32(RTL_RSS_CTRL_8125, 0UL);

   rtl_lock_cfg();
   rtl_pci_commit();

   /* Enable MAC TX and RX engines */
   mmio_wr8(RTL_CHIPCMD, CMD_TX_ENB | CMD_RX_ENB);
   rtl_init_rxcfg();
   mmio_wr32(RTL_TXCONFIG, (TX_DMA_BURST_UNLIM << TX_DMA_SHIFT) |
                           (TX_IFG_SHORTEST << TX_IFG_SHIFT));
   rtl8125_set_rx_mode();

   /* Clear any stale interrupts and enable active mask (start in immediate IRQ mode) */
   g_rtl.sim_im     = 0;
   g_rtl.irq_mask   = RTL8125_IRQ_MASK;
   g_rtl.coal_ticks = (ULONG)g_cfg_coalesce * 125UL;
   mmio_wr32(RTL_INTRSTATUS_8125, 0xFFFFFFFFUL);
   mmio_wr32(RTL_INTRMASK_8125, g_rtl.irq_mask);
   rtl_pci_commit();
}

/* ---- Public lifecycle entry points -------------------------------------------------- */
int rtl8125_probe_hw(void)
{
   if (g_rtl.probed)
      return 0;

   pci_enable();
   if (bar_map() != 0)
      return -1;

   if (mmio_rd32(RTL_TXCONFIG) == 0xFFFFFFFFUL)
      return -2;

   rtl_identify_chip();
   if (g_rtl.ver == RTL_VER_8125BP)
      g_rtl.dash_enabled = (UCHAR)((rtl_eri_read_type(0x0128U, ERIAR_OOB) & 1UL) != 0UL);

   rtl_init_rxcfg();
   rtl_irq_mask_and_ack();
   rtl_hw_init_8125();
   rtl_hw_reset();

   /* Keep PLL active in D3hot */
   mmio_wr8(RTL_PMCH, (UCHAR)(mmio_rd8(RTL_PMCH) | PMCH_D3HOT_NO_PLL));

   g_rtl.probed = 1;
   rtl_load_mac_address();

   if (g_rtl.ver == RTL_VER_8125BP && g_rtl.dash_enabled)
      rtl8125bp_driver_start();

   return 0;
}

int rtl8125_open_adapter(void)
{
   if (g_rtl.up)
      return 0;

   if (rtl8125_probe_hw() != 0)
      return -1;

   if (hook_init() != 0)
      return -2;

   if (rtl8125_rings_alloc() != 0)
      return -3;

   rtl8125_rings_reset();
   rtl_hw_init_8125();
   rtl_hw_reset();
   rtl8125_set_station_addr(g_mymac);
   rtl8125_phy_init();

   /* Hook IRQ (MSI via ACPI.PSD or legacy INTx) and periodic timer */
   irq_hook();

   g_rtl.pending_isr = 0;
   g_rtl.up = 1;
   rtl_hw_start();
   rtl8125_phy_check_link();
   return 0;
}

void rtl8125_close_adapter(void)
{
   if (!g_rtl.up)
      return;

   g_rtl.up     = 0;
   g_rtl.sim_im = 0;
   g_rtl.irq_mask = RTL8125_IRQ_MASK;
   mmio_wr32(RTL_TIMERINT0, 0UL);
   rtl_irq_mask_and_ack();
   mmio_wr32(RTL_RXCONFIG, mmio_rd32(RTL_RXCONFIG) & ~RX_ACCEPT_ALL_MASK);
   rtl_enable_rxdvgate();
   dd_msleep(2);
   rtl_hw_reset();
   irq_unhook();
   g_rtl.link_up = 0;
}

void rtl8125_reset_mac(void)
{
   UCHAR was_up = g_rtl.up;

   if (!g_rtl.probed)
      return;

   if (was_up) {
      g_rtl.up       = 0;
      g_rtl.sim_im   = 0;
      g_rtl.irq_mask = RTL8125_IRQ_MASK;
      mmio_wr32(RTL_TIMERINT0, 0UL);
      rtl_irq_mask_and_ack();
      mmio_wr32(RTL_RXCONFIG, mmio_rd32(RTL_RXCONFIG) & ~RX_ACCEPT_ALL_MASK);
      rtl_enable_rxdvgate();
      dd_msleep(2);
      rtl_hw_reset();
      rtl8125_rings_reset();
      rtl8125_set_station_addr(g_mymac);
      rtl8125_phy_init();
      g_rtl.pending_isr = 0;
      g_rtl.up = 1;
      rtl_hw_start();
      rtl8125_phy_check_link();
   }
}

void rtl8125_shutdown(void)
{
   rtl8125_close_adapter();
   if (g_rtl.probed && g_rtl.ver == RTL_VER_8125BP && g_rtl.dash_enabled)
      rtl8125bp_driver_stop();
}

void rtl8125_set_coalesce(USHORT usecs)
{
   USHORT fl;

   if (usecs > 0 && usecs < 10)
      usecs = 10;
   if (usecs > 500)
      usecs = 500;

   fl = rt_irq_save();
   g_cfg_coalesce   = usecs;
   g_rtl.coal_ticks = (ULONG)usecs * 125UL;
   if (g_rtl.up) {
      if (usecs == 0) {
         g_rtl.sim_im   = 0;
         g_rtl.irq_mask = RTL8125_IRQ_MASK;
         mmio_wr32(RTL_TIMERINT0, 0UL);
         mmio_wr32(RTL_INTRSTATUS_8125, INTR_PCSTIMEOUT);
         mmio_wr32(RTL_INTRMASK_8125, g_rtl.irq_mask);
      } else if (g_rtl.sim_im) {
         mmio_wr32(RTL_TIMERINT0, g_rtl.coal_ticks);
      }
   }
   rt_irq_restore(fl);
   if (g_rtl.up && usecs == 0)
      hook_arm();
}

void rtl8125_poll_link(void)
{
   if (!g_rtl.probed)
      return;
   rtl8125_phy_check_link();
}
