/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * rtl8125_phy.c - Internal 2.5GBASE-T GPHY OCP access, per-stepping PHY tuning,
 * auto-negotiation (10/100/1000/2500 Mbps), EEE control, and link status decoding.
 *
 * Sequences derived from mainline Linux drivers/net/ethernet/realtek/r8169_phy_config.c
 * and drivers/net/phy/realtek/realtek_main.c.
 */
#include "drv.h"

/* ---- GPHY OCP indirect register access (MMIO 0xB8) ---------------------------------- */
int rtl8125_phy_ocp_read(USHORT reg)
{
   USHORT i;

   if (reg & 1U)
      return -1;
   mmio_wr32(RTL_GPHY_OCP, ((ULONG)reg) << 15);
   for (i = 0; i < 40; i++) {
      ULONG v = mmio_rd32(RTL_GPHY_OCP);
      if (v & OCPAR_FLAG)
         return (int)(v & 0xFFFFUL);
      dd_udelay(25);
   }
   return -1;
}

void rtl8125_phy_ocp_write(USHORT reg, USHORT val)
{
   USHORT i;

   if (reg & 1U)
      return;
   mmio_wr32(RTL_GPHY_OCP, OCPAR_FLAG | (((ULONG)reg) << 15) | (ULONG)val);
   for (i = 0; i < 40; i++) {
      if (!(mmio_rd32(RTL_GPHY_OCP) & OCPAR_FLAG))
         return;
      dd_udelay(25);
   }
}

void rtl8125_phy_ocp_modify(USHORT reg, USHORT mask, USHORT set)
{
   int v = rtl8125_phy_ocp_read(reg);
   if (v < 0)
      return;
   rtl8125_phy_ocp_write(reg, (USHORT)((((USHORT)v) & ~mask) | set));
}

/* Convenience helpers matching r8169_phy_config.c paged & parameter access */
static void phy_write_paged(USHORT page, USHORT reg, USHORT val)
{
   rtl8125_phy_ocp_write(PHY_OCP_PAGED(page, reg), val);
}

static void phy_modify_paged(USHORT page, USHORT reg, USHORT mask, USHORT set)
{
   rtl8125_phy_ocp_modify(PHY_OCP_PAGED(page, reg), mask, set);
}

static void r8168g_phy_param(USHORT parm, USHORT mask, USHORT set)
{
   phy_write_paged(0x0A43U, 0x13U, parm);
   phy_modify_paged(0x0A43U, 0x14U, mask, set);
}

static void rtl8125_phy_param(USHORT parm, USHORT mask, USHORT set)
{
   rtl8125_phy_ocp_write(0xB87CU, parm);
   rtl8125_phy_ocp_modify(0xB87EU, mask, set);
}

static void phy_disable_aldps(void)
{
   phy_modify_paged(0x0A43U, 0x10U, 0x0004U, 0x0000U);
}

static void phy_enable_gphy_10m(void)
{
   phy_modify_paged(0x0A44U, 0x11U, 0x0000U, 0x0800U);
}

static void phy_legacy_force_mode(void)
{
   phy_modify_paged(0x0A5BU, 0x12U, 0x8000U, 0x0000U);
}

static void phy_config_eee_base(void)
{
   phy_modify_paged(0x0A43U, 0x11U, 0x0000U, 0x0010U);
   phy_modify_paged(0x0A6DU, 0x14U, 0x0010U, 0x0000U);
   phy_modify_paged(0x0A42U, 0x14U, 0x0080U, 0x0000U);
   phy_modify_paged(0x0A4AU, 0x11U, 0x0200U, 0x0000U);
}

/* ---- Per-stepping PHY initialization (from Linux r8169_phy_config.c) ---------------- */
static void phy_cfg_8125a(void)
{
   static const USHORT tbl[] = {
      0x0043U, 0x00A7U, 0x00D6U, 0x00ECU, 0x00F6U,
      0x00FBU, 0x00FDU, 0x00FFU, 0x00BBU, 0x0058U,
      0x0029U, 0x0013U, 0x0009U, 0x0004U, 0x0002U
   };
   USHORT i;

   phy_modify_paged(0x0AD4U, 0x17U, 0x0000U, 0x0010U);
   phy_modify_paged(0x0AD1U, 0x13U, 0x03FFU, 0x03FFU);
   phy_modify_paged(0x0AD3U, 0x11U, 0x003FU, 0x0006U);
   phy_modify_paged(0x0AC0U, 0x14U, 0x1100U, 0x0000U);
   phy_modify_paged(0x0ACCU, 0x10U, 0x0003U, 0x0002U);
   phy_modify_paged(0x0AD4U, 0x10U, 0x00E7U, 0x0044U);
   phy_modify_paged(0x0AC1U, 0x12U, 0x0080U, 0x0000U);
   phy_modify_paged(0x0AC8U, 0x10U, 0x0300U, 0x0000U);
   phy_modify_paged(0x0AC5U, 0x17U, 0x0007U, 0x0002U);
   phy_write_paged(0x0AD4U, 0x16U, 0x00A8U);
   phy_write_paged(0x0AC5U, 0x16U, 0x01FFU);
   phy_modify_paged(0x0AC8U, 0x15U, 0x00F0U, 0x0030U);

   rtl8125_phy_param(0x80A2U, 0xFFFFU, 0x0153U);
   rtl8125_phy_param(0x809CU, 0xFFFFU, 0x0153U);

   phy_write_paged(0x0A43U, 0x13U, 0x81B3U);
   for (i = 0; i < (USHORT)(sizeof(tbl) / sizeof(tbl[0])); i++)
      phy_write_paged(0x0A43U, 0x14U, tbl[i]);
   for (i = 0; i < 25; i++)
      phy_write_paged(0x0A43U, 0x14U, 0x0000U);

   r8168g_phy_param(0x8257U, 0xFFFFU, 0x020FU);
   r8168g_phy_param(0x80EAU, 0xFFFFU, 0x7843U);

   phy_modify_paged(0x0D06U, 0x14U, 0x0000U, 0x2000U);
   r8168g_phy_param(0x81A2U, 0x0000U, 0x0100U);

   phy_modify_paged(0x0B54U, 0x16U, 0xFF00U, 0xDB00U);
   phy_modify_paged(0x0A45U, 0x12U, 0x0001U, 0x0000U);
   phy_modify_paged(0x0A5DU, 0x12U, 0x0000U, 0x0020U);
   phy_modify_paged(0x0AD4U, 0x17U, 0x0010U, 0x0000U);
   phy_modify_paged(0x0A86U, 0x15U, 0x0001U, 0x0000U);

   phy_enable_gphy_10m();
   phy_disable_aldps();
   phy_config_eee_base();
}

static void phy_cfg_8125b(void)
{
   USHORT parm;

   phy_enable_gphy_10m();

   phy_modify_paged(0x0AC4U, 0x13U, 0x00F0U, 0x0090U);
   phy_modify_paged(0x0AD3U, 0x10U, 0x0003U, 0x0001U);

   rtl8125_phy_param(0x80F5U, 0xFFFFU, 0x760EU);
   rtl8125_phy_param(0x8107U, 0xFFFFU, 0x360EU);
   rtl8125_phy_param(0x8551U, 0xFF00U, 0x0800U);

   phy_modify_paged(0x0BF0U, 0x10U, 0xE000U, 0xA000U);
   phy_modify_paged(0x0BF4U, 0x13U, 0x0F00U, 0x0300U);

   for (parm = 0x8044U; parm <= 0x807AU; parm = (USHORT)(parm + 6U))
      r8168g_phy_param(parm, 0xFFFFU, 0x2417U);

   phy_modify_paged(0x0A4CU, 0x15U, 0x0000U, 0x0040U);
   phy_modify_paged(0x0BF8U, 0x12U, 0xE000U, 0xA000U);

   phy_legacy_force_mode();
   phy_disable_aldps();
   phy_config_eee_base();
}

static void phy_cfg_8125d(void)
{
   phy_enable_gphy_10m();
   phy_legacy_force_mode();
   phy_disable_aldps();
   phy_config_eee_base();
}

static void phy_cfg_8125cp(void)
{
   phy_enable_gphy_10m();

   phy_modify_paged(0x0AD0U, 0x17U, 0x007FU, 0x000BU);
   phy_modify_paged(0x0AD7U, 0x14U, 0x0000U, 0x0010U);
   rtl8125_phy_param(0x807FU, 0xFF00U, 0x5300U);
   r8168g_phy_param(0x81B8U, 0xFFFFU, 0x00B4U);
   r8168g_phy_param(0x81BAU, 0xFFFFU, 0x00E4U);
   r8168g_phy_param(0x81C5U, 0xFFFFU, 0x0104U);
   r8168g_phy_param(0x81D0U, 0xFFFFU, 0x054DU);
   phy_modify_paged(0x0A43U, 0x10U, 0x0000U, 0x0003U);
   phy_modify_paged(0x0A44U, 0x11U, 0x0000U, 0x0080U);

   phy_legacy_force_mode();
   phy_disable_aldps();
   phy_config_eee_base();
}

static void phy_cfg_8125bp(void)
{
   phy_enable_gphy_10m();

   r8168g_phy_param(0x8010U, 0x0800U, 0x0000U);
   rtl8125_phy_param(0x8088U, 0xFF00U, 0x9000U);
   rtl8125_phy_param(0x808FU, 0xFF00U, 0x9000U);
   r8168g_phy_param(0x8174U, 0x2000U, 0x1800U);

   phy_legacy_force_mode();
   phy_disable_aldps();
   phy_config_eee_base();
}

static void phy_soft_reset(void)
{
   USHORT i;

   rtl8125_phy_ocp_modify(PHY_OCP_MII(MII_BMCR), BMCR_PDOWN, BMCR_RESET);
   for (i = 0; i < 60; i++) {
      int v = rtl8125_phy_ocp_read(PHY_OCP_MII(MII_BMCR));
      if (v >= 0 && !(v & BMCR_RESET))
         return;
      dd_msleep(10);
   }
}

static void phy_config_aneg(void)
{
   USHORT adv = ADV_CSMA | ADV_PAUSE_CAP | ADV_PAUSE_ASYM;
   USHORT ctrl1000 = 0;
   USHORT adv2500 = 0;
   USHORT max_spd = g_cfg_speed;

   if (max_spd == 0 || max_spd >= 2500) {
      adv      |= ADV_ALL_10_100;
      ctrl1000 |= ADV_1000FULL;
      adv2500  |= AN_10GBT_ADV_2500;
   } else if (max_spd >= 1000) {
      adv      |= ADV_ALL_10_100;
      ctrl1000 |= ADV_1000FULL;
   } else if (max_spd >= 100) {
      adv      |= ADV_ALL_10_100;
   } else {
      adv      |= ADV_10HALF | ADV_10FULL;
   }

   /* Configure EEE advertisement per PROTOCOL.INI EEE= setting */
   if (g_cfg_eee) {
      rtl8125_phy_ocp_write(RTL_OCP_AN_EEE_ADV, AN_EEE_ADV_100TX | AN_EEE_ADV_1000T);
      rtl8125_phy_ocp_write(RTL_OCP_AN_EEE_ADV2, adv2500 ? AN_EEE_ADV2_2500T : 0x0000U);
   } else {
      rtl8125_phy_ocp_write(RTL_OCP_AN_EEE_ADV, 0x0000U);
      rtl8125_phy_ocp_write(RTL_OCP_AN_EEE_ADV2, 0x0000U);
   }

   rtl8125_phy_ocp_modify(PHY_OCP_MII(MII_ADVERTISE),
                          ADV_ALL_10_100 | ADV_PAUSE_CAP | ADV_PAUSE_ASYM, adv);
   rtl8125_phy_ocp_modify(PHY_OCP_MII(MII_CTRL1000),
                          ADV_1000HALF | ADV_1000FULL, ctrl1000);
   rtl8125_phy_ocp_modify(RTL_OCP_AN_10GBT_CTRL,
                          AN_10GBT_ADV_2500 | AN_10GBT_ADV_5000 | AN_10GBT_ADV_10000,
                          adv2500);

   /* Power up PHY and enable + restart auto-negotiation */
   rtl8125_phy_ocp_modify(PHY_OCP_MII(MII_BMCR), BMCR_PDOWN, BMCR_ANENABLE | BMCR_ANRESTART);
}

void rtl8125_phy_init(void)
{
   /* Wake PHY from power-down before applying tuning parameters */
   rtl8125_phy_ocp_modify(PHY_OCP_MII(MII_BMCR), BMCR_PDOWN, 0);
   dd_msleep(2);

   switch (g_rtl.ver) {
   case RTL_VER_8125A:  phy_cfg_8125a();  break;
   case RTL_VER_8125B:  phy_cfg_8125b();  break;
   case RTL_VER_8125CP: phy_cfg_8125cp(); break;
   case RTL_VER_8125BP: phy_cfg_8125bp(); break;
   default:             phy_cfg_8125d();  break;
   }

   phy_soft_reset();
   phy_config_aneg();
}

/* Decode current carrier, speed (10/100/1000/2500 Mbps), and duplex */
void rtl8125_phy_check_link(void)
{
   UCHAR  ps;
   int    physr;
   USHORT spd = 0;
   UCHAR  fdx = 0;

   ps = mmio_rd8(RTL_PHYSTATUS);
   g_rtl.last_phystatus = ps;

   if (!(ps & PHYSTAT_LINK)) {
      g_rtl.link_up         = 0;
      g_rtl.link_speed_mbps = 0;
      g_rtl.full_duplex     = 0;
      return;
   }

   g_rtl.link_up = 1;
   physr = rtl8125_phy_ocp_read(PHY_OCP_MII(MII_RTL_PHYSR));
   if (physr >= 0) {
      g_rtl.last_physr = (USHORT)physr;
      fdx = (UCHAR)((physr & RTL_PHYSR_DUPLEX) ? 1 : 0);
      switch ((USHORT)physr & RTL_PHYSR_SPEED_MASK) {
      case RTL_PHYSR_SPEED_10:    spd = 10;    break;
      case RTL_PHYSR_SPEED_100:   spd = 100;   break;
      case RTL_PHYSR_SPEED_1000:  spd = 1000;  break;
      case RTL_PHYSR_SPEED_2500:  spd = 2500;  break;
      case RTL_PHYSR_SPEED_5000:  spd = 5000;  break;
      case RTL_PHYSR_SPEED_10000: spd = 10000; break;
      default:                    spd = 0;     break;
      }
   }

   /* Fallback to MAC PHYstatus bits if GPHY OCP read was unavailable */
   if (spd == 0) {
      fdx = (UCHAR)((ps & PHYSTAT_FULLDUP) ? 1 : 0);
      if (ps & PHYSTAT_1000F)    spd = 1000;
      else if (ps & PHYSTAT_100) spd = 100;
      else if (ps & PHYSTAT_10)  spd = 10;
      else                       spd = 2500;
   }

   g_rtl.link_speed_mbps = spd;
   g_rtl.full_duplex     = fdx;
   if (spd <= 2500)
      ndis_set_link_speed((ULONG)spd * 1000000UL);
   else
      ndis_set_link_speed(2500000000UL);
}
