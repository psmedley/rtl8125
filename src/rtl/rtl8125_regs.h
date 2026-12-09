/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * rtl8125_regs.h - Hardware register, OCP, EPHY, PHY, and DMA descriptor definitions
 * for the Realtek RTL8125 2.5GbE PCIe Ethernet controller family.
 *
 * Register offsets and bit definitions follow mainline Linux drivers/net/ethernet/realtek/r8169_main.c
 * and drivers/net/phy/realtek/realtek_main.c.
 */
#ifndef RTL8125_REGS_H
#define RTL8125_REGS_H

/* ---- PCI Vendor / Device IDs -------------------------------------------------------- */
#define PCI_VEN_REALTEK         0x10EC
#define PCI_DEV_RTL8125         0x8125
#define PCI_DEV_KILLER_E3000    0x3000
#define PCI_DEV_RTL8125_OEM     0x0E10

/* ---- MMIO Register Offsets (BAR2 on RTL8125, 64 KB region) -------------------------- */
#define RTL_MAC0                0x0000  /* 6-byte Ethernet MAC address                   */
#define RTL_MAC4                0x0004
#define RTL_MAR0                0x0008  /* 8-byte multicast hash filter                  */
#define RTL_MAR4                0x000C
#define RTL_COUNTER_ADDR_LO     0x0010
#define RTL_COUNTER_ADDR_HI     0x0014
#define RTL_LEDSEL0             0x0018
#define RTL_TXDESC_ADDR_LO      0x0020  /* TX descriptor ring physical addr low          */
#define RTL_TXDESC_ADDR_HI      0x0024  /* TX descriptor ring physical addr high         */
#define RTL_INT_CFG0_8125       0x0034  /* 8125 interrupt configuration 0                */
#define RTL_CHIPCMD             0x0037  /* 8-bit command register                        */
#define RTL_INTRMASK_8125       0x0038  /* 32-bit interrupt mask (8125)                  */
#define RTL_INTRSTATUS_8125     0x003C  /* 32-bit interrupt status (8125)                */
#define RTL_TXCONFIG            0x0040  /* 32-bit TX configuration & chip XID            */
#define RTL_RXCONFIG            0x0044  /* 32-bit RX configuration                       */
#define RTL_TIMERCNT            0x0048  /* 32-bit hardware timer counter (write resets)  */
#define RTL_CFG9346             0x0050  /* 8-bit config register write lock              */
#define RTL_CONFIG0             0x0051
#define RTL_CONFIG1             0x0052
#define RTL_CONFIG2             0x0053
#define RTL_CONFIG3             0x0054
#define RTL_CONFIG4             0x0055
#define RTL_CONFIG5             0x0056
#define RTL_TIMERINT0           0x0058  /* 32-bit hardware timer interrupt 0 threshold   */
#define RTL_TIMERINT1           0x005C  /* 32-bit hardware timer interrupt 1 threshold   */
#define RTL_CSIDR               0x0064  /* CSI data register (PCIe cfg indirect)         */
#define RTL_CSIAR               0x0068  /* CSI address register                          */
#define RTL_PHYSTATUS           0x006C  /* 8-bit link/PHY status                         */
#define RTL_PMCH                0x006F  /* Power management control                      */
#define RTL_ERIDR               0x0070  /* ERI data register                             */
#define RTL_ERIAR               0x0074  /* ERI address register                          */
#define RTL_INT_CFG1_8125       0x007A  /* 16-bit interrupt config 1 (8125B)             */
#define RTL_EPHYAR              0x0080  /* 32-bit PCIe EPHY access register              */
#define RTL_TIMERINT2           0x008C  /* 32-bit hardware timer interrupt 2 threshold   */
#define RTL_TXPOLL_8125         0x0090  /* 16-bit TX doorbell register (8125)            */
#define RTL_OCPDR               0x00B0  /* 32-bit MAC OCP access register                */
#define RTL_GPHY_OCP            0x00B8  /* 32-bit GPHY OCP access register               */
#define RTL_MCU                 0x00D3  /* 8-bit MCU / OOB / FIFO status                 */
#define RTL_RXMAXSIZE           0x00DA  /* 16-bit max RX packet size                     */
#define RTL_EFUSEAR             0x00DC  /* 32-bit eFuse access register                  */
#define RTL_CPLUSCMD            0x00E0  /* 16-bit C+ command register                    */
#define RTL_INTRMITIGATE        0x00E2  /* 16-bit FIFO empty status on 8125B+            */
#define RTL_RXDESC_ADDR_LO      0x00E4  /* RX descriptor ring physical addr low          */
#define RTL_RXDESC_ADDR_HI      0x00E8  /* RX descriptor ring physical addr high         */
#define RTL_MISC                0x00F0  /* 32-bit miscellaneous control (RXDV_GATED_EN)  */
#define RTL_TIMERINT3           0x00F4  /* 32-bit hardware timer interrupt 3 threshold   */
#define RTL_MAC0_BKP            0x19E0  /* 6-byte backup MAC address register (8125)     */
#define RTL_RSS_CTRL_8125       0x4500  /* 32-bit RSS control (0 = disabled)             */
#define RTL_Q_NUM_CTRL_8125     0x4800  /* 16-bit RX queue count control (0 = 1 queue)   */
#define RTL_EEE_TXIDLE_8125     0x6048  /* 16-bit EEE TX idle timer (8125)               */
#define RTL_TXCONFIG_V2         0x60B0  /* 32-bit extended chip version ID               */

/* ---- ChipCmd (0x37) bits ------------------------------------------------------------ */
#define CMD_STOPREQ             0x80
#define CMD_RESET               0x10
#define CMD_RX_ENB              0x08
#define CMD_TX_ENB              0x04

/* ---- IntrMask_8125 (0x38) / IntrStatus_8125 (0x3C) bits ----------------------------- */
#define INTR_SYSERR             0x00008000UL
#define INTR_PCSTIMEOUT         0x00004000UL
#define INTR_SWINT              0x00000100UL
#define INTR_TXDESC_UNAVAIL     0x00000080UL
#define INTR_RXFIFO_OVER        0x00000040UL
#define INTR_LINKCHG            0x00000020UL
#define INTR_RXOVERFLOW         0x00000010UL
#define INTR_TXERR              0x00000008UL
#define INTR_TXOK               0x00000004UL
#define INTR_RXERR              0x00000002UL
#define INTR_RXOK               0x00000001UL

#define RTL8125_IRQ_MASK        (INTR_RXOK | INTR_RXERR | INTR_TXOK | INTR_TXERR | INTR_LINKCHG)
#define RTL8125_IRQ_MASK_TIMER  (INTR_RXERR | INTR_TXERR | INTR_LINKCHG | INTR_PCSTIMEOUT)

/* ---- TxConfig (0x40) bits ----------------------------------------------------------- */
#define TX_DMA_BURST_UNLIM      7UL
#define TX_DMA_SHIFT            8
#define TX_IFG_SHORTEST         3UL
#define TX_IFG_SHIFT            24

/* ---- RxConfig (0x44) bits ----------------------------------------------------------- */
#define RX_FETCH_DFLT_8125      (8UL << 27)
#define RX_PAUSE_SLOT_ON        (1UL << 11)     /* RTL8125B and later                    */
#define RX_DMA_BURST_UNLIM      (7UL << 8)
#define RX_ACCEPT_ERR           0x00000020UL
#define RX_ACCEPT_RUNT          0x00000010UL
#define RX_ACCEPT_BCAST         0x00000008UL
#define RX_ACCEPT_MCAST         0x00000004UL
#define RX_ACCEPT_MYPHYS        0x00000002UL
#define RX_ACCEPT_ALLPHYS       0x00000001UL
#define RX_ACCEPT_OK_MASK       0x0000000FUL
#define RX_ACCEPT_ALL_MASK      0x0000003FUL

/* ---- Cfg9346 (0x50) / Config1..5 / PMCH / MCU / MISC bits --------------------------- */
#define CFG9346_LOCK            0x00
#define CFG9346_UNLOCK          0xC0

#define CFG2_CLKREQ_EN          0x80
#define CFG3_RDY_TO_L23         0x02
#define CFG5_ASPM_EN            0x01

#define PMCH_D3COLD_NO_PLL      0x80
#define PMCH_D3HOT_NO_PLL       0x40

#define MCU_NOW_IS_OOB          0x80
#define MCU_TX_EMPTY            0x20
#define MCU_RX_EMPTY            0x10
#define MCU_RXTX_EMPTY          (MCU_TX_EMPTY | MCU_RX_EMPTY)
#define MCU_LINK_LIST_RDY       0x02

#define MISC_RXDV_GATED_EN      (1UL << 19)

/* ---- PHYstatus (0x6C) bits ---------------------------------------------------------- */
#define PHYSTAT_TXFLOW          0x40
#define PHYSTAT_RXFLOW          0x20
#define PHYSTAT_1000F           0x10
#define PHYSTAT_100             0x08
#define PHYSTAT_10              0x04
#define PHYSTAT_LINK            0x02
#define PHYSTAT_FULLDUP         0x01

/* ---- CSI / ERI / EPHY / OCP / GPHY indirect access flags ---------------------------- */
#define CSIAR_FLAG              0x80000000UL
#define CSIAR_WRITE_CMD         0x80000000UL
#define CSIAR_BYTE_ENABLE       0x0000F000UL
#define CSIAR_ADDR_MASK         0x00000FFFUL

#define ERIAR_FLAG              0x80000000UL
#define ERIAR_WRITE_CMD         0x80000000UL
#define ERIAR_READ_CMD          0x00000000UL
#define ERIAR_EXGMAC            0x00000000UL
#define ERIAR_OOB               0x00020000UL
#define ERIAR_MASK_1111         0x0000F000UL

#define EPHYAR_FLAG             0x80000000UL
#define EPHYAR_WRITE_CMD        0x80000000UL
#define EPHYAR_REG_MASK_8125    0x0000007FUL
#define EPHYAR_REG_SHIFT        16
#define EPHYAR_DATA_MASK        0x0000FFFFUL

#define OCPAR_FLAG              0x80000000UL

/* ---- GPHY OCP standard MII & 2.5G registers ----------------------------------------- */
#define OCP_STD_PHY_BASE        0xA400U
#define PHY_OCP_MII(reg)        ((USHORT)(OCP_STD_PHY_BASE + ((USHORT)(reg) * 2U)))
#define PHY_OCP_PAGED(pg, reg)  ((USHORT)(((USHORT)(pg) << 4) + (((USHORT)(reg) - 0x10U) * 2U)))

/* Standard IEEE MII register numbers */
#define MII_BMCR                0x00
#define MII_BMSR                0x01
#define MII_PHYSID1             0x02
#define MII_PHYSID2             0x03
#define MII_ADVERTISE           0x04
#define MII_LPA                 0x05
#define MII_CTRL1000            0x09
#define MII_STAT1000            0x0A
#define MII_RTL_PHYSR           0x1A            /* OCP 0xA434: Realtek speed/duplex reg  */

/* MII BMCR bits */
#define BMCR_RESET              0x8000U
#define BMCR_ANENABLE           0x1000U
#define BMCR_PDOWN              0x0800U
#define BMCR_ANRESTART          0x0200U
#define BMCR_FULLDPLX           0x0100U
#define BMCR_SPEED100           0x2000U
#define BMCR_SPEED1000          0x0040U

/* MII BMSR bits */
#define BMSR_LSTATUS            0x0004U
#define BMSR_ANEGCOMPLETE       0x0020U

/* MII ADVERTISE (reg 4) bits */
#define ADV_CSMA                0x0001U
#define ADV_10HALF              0x0020U
#define ADV_10FULL              0x0040U
#define ADV_100HALF             0x0080U
#define ADV_100FULL             0x0100U
#define ADV_PAUSE_CAP           0x0400U
#define ADV_PAUSE_ASYM          0x0800U
#define ADV_ALL_10_100          (ADV_10HALF | ADV_10FULL | ADV_100HALF | ADV_100FULL)

/* MII CTRL1000 (reg 9) bits */
#define ADV_1000HALF            0x0100U
#define ADV_1000FULL            0x0200U

/* Realtek GPHY OCP 2.5G / EEE registers (MDIO_MMD_VEND2 mapped directly to GPHY OCP) */
#define RTL_OCP_AN_EEE_ADV      0xA5D0U
#define RTL_OCP_AN_10GBT_CTRL   0xA5D4U         /* bit 7 = 0x0080: advertise 2.5GBASE-T  */
#define RTL_OCP_AN_10GBT_STAT   0xA5D6U
#define RTL_OCP_AN_EEE_ADV2     0xA6D4U         /* bit 0 = 0x0001: 2.5G EEE adv          */

#define AN_10GBT_ADV_2500       0x0080U
#define AN_10GBT_ADV_5000       0x0100U
#define AN_10GBT_ADV_10000      0x1000U
#define AN_EEE_ADV_100TX        0x0002U
#define AN_EEE_ADV_1000T        0x0004U
#define AN_EEE_ADV2_2500T       0x0001U

/* Realtek PHYSR (MII reg 0x1A / OCP 0xA434) speed & duplex bits */
#define RTL_PHYSR_DUPLEX        0x0008U         /* bit 3: 1 = Full Duplex                */
#define RTL_PHYSR_SPEED_MASK    0x0630U         /* bits [10:9] | [5:4]                   */
#define RTL_PHYSR_SPEED_10      0x0000U
#define RTL_PHYSR_SPEED_100     0x0010U
#define RTL_PHYSR_SPEED_1000    0x0020U
#define RTL_PHYSR_SPEED_10000   0x0200U
#define RTL_PHYSR_SPEED_2500    0x0210U
#define RTL_PHYSR_SPEED_5000    0x0220U

/* ---- TX / RX Descriptor bits (classic 16-byte format) ------------------------------- */
#define DESC_OWN                0x80000000UL
#define DESC_RING_END           0x40000000UL
#define DESC_FIRST_FRAG         0x20000000UL
#define DESC_LAST_FRAG          0x10000000UL

#define RX_DESC_RWT             (1UL << 22)     /* Receive watchdog / oversize           */
#define RX_DESC_RES             (1UL << 21)     /* Receive error summary                 */
#define RX_DESC_RUNT            (1UL << 20)     /* Runt frame                            */
#define RX_DESC_CRC             (1UL << 19)     /* CRC error                             */
#define RX_DESC_LEN_MASK        0x00003FFFUL

/* ---- OOB DASH commands (RTL8125BP) -------------------------------------------------- */
#define OOB_CMD_DRIVER_START    0x05
#define OOB_CMD_DRIVER_STOP     0x06

/* ---- 16-byte TX/RX hardware descriptor ---------------------------------------------- */
#pragma pack(push, 1)
typedef struct {
   ULONG opts1;
   ULONG opts2;
   ULONG addr_lo;
   ULONG addr_hi;
} RTL_DESC;
#pragma pack(pop)

#endif
