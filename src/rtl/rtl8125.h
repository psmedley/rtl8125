/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * rtl8125.h - Realtek RTL8125 2.5GbE OS/2 driver internal state and interfaces.
 */
#ifndef RTL8125_H
#define RTL8125_H

#include "rtl8125_regs.h"

/* Descriptor ring sizes (power of 2; 256 * 16 = 4096 bytes each, 256-byte aligned) */
#define RTL_NUM_TX_DESC         256
#define RTL_NUM_RX_DESC         256
#define RTL_TX_BUF_STRIDE       2048
#define RTL_RX_BUF_STRIDE       2048
#define RTL_RX_DMA_BUF_SIZE     2040            /* <= 2048, multiple of 8                */
#define RTL_MIN_ETH_TX_LEN      60              /* pad short frames to 60 bytes          */

typedef enum {
   RTL_VER_NONE = 0,
   RTL_VER_8125A,               /* XID 0x609                                             */
   RTL_VER_8125B,               /* XID 0x641                                             */
   RTL_VER_8125D,               /* XID 0x688 / 0x689 / 0x68A / 0x68B / 9151AS            */
   RTL_VER_8125CP,              /* XID 0x708                                             */
   RTL_VER_8125BP               /* XID 0x681 (DASH-capable)                              */
} RTL_CHIP_VER;

typedef struct {
   RTL_CHIP_VER ver;
   ULONG        xid;
   const char  *chip_name;
   UCHAR        probed;         /* 1 after BAR mapped, XID detected, MAC read            */
   UCHAR        rings_alloc;    /* 1 after DMA rings & buffers allocated                 */
   UCHAR        up;             /* 1 while MAC TX/RX & IRQ are active                    */
   UCHAR        dash_enabled;   /* 1 if RTL8125BP DASH firmware is active                */

   /* Link state */
   UCHAR        link_up;
   UCHAR        full_duplex;
   USHORT       link_speed_mbps;
   UCHAR        last_phystatus;
   USHORT       last_physr;
   UCHAR        link_poll_req;  /* set by timer tick to refresh link in context hook     */

   /* Interrupt & dynamic timer coalescing state */
   ULONG        irq_mask;
   ULONG        pending_isr;
   UCHAR        sim_im;         /* 1 while hardware timer moderation is active           */
   ULONG        coal_ticks;     /* TIMERINT0 threshold (125 ticks/us; 0 = disabled)      */

   /* DMA descriptor rings */
   DMA          tx_ring_dma;
   DMA          rx_ring_dma;
   RTL_DESC    *tx_desc;
   RTL_DESC    *rx_desc;
   DMA          tx_buf[RTL_NUM_TX_DESC];
   DMA          rx_buf[RTL_NUM_RX_DESC];

   /* Ring cursors (monotonically increasing; masked with NUM-1) */
   ULONG        cur_tx;
   ULONG        dirty_tx;
   ULONG        cur_rx;

   /* Hardware error & diagnostic counters */
   ULONG        rx_hw_err;
   ULONG        tx_reclaimed;
   ULONG        work_seq;
} RTL8125_STATE;

extern RTL8125_STATE g_rtl;

/* ---- PCI match & chip info (rtl8125_hw.c) ------------------------------------------- */
int         rtl8125_pci_match(USHORT ven, USHORT dev, USHORT subven, USHORT subdev);
const char *rtl8125_chip_name(void);
void        rtl8125_init_state(void);
int         rtl8125_probe_hw(void);
int         rtl8125_open_adapter(void);
void        rtl8125_close_adapter(void);
void        rtl8125_reset_mac(void);
void        rtl8125_shutdown(void);
void        rtl8125_set_station_addr(const UCHAR *mac);
void        rtl8125_set_rx_mode(void);
void        rtl8125_set_coalesce(USHORT usecs);
void        rtl8125_poll_link(void);

/* ---- MAC OCP / ERI / EPHY accessors (rtl8125_hw.c) ---------------------------------- */
USHORT      rtl8125_mac_ocp_read(USHORT reg);
void        rtl8125_mac_ocp_write(USHORT reg, USHORT val);
void        rtl8125_mac_ocp_modify(USHORT reg, USHORT mask, USHORT set);

/* ---- GPHY OCP & PHY initialization (rtl8125_phy.c) ---------------------------------- */
int         rtl8125_phy_ocp_read(USHORT reg);
void        rtl8125_phy_ocp_write(USHORT reg, USHORT val);
void        rtl8125_phy_ocp_modify(USHORT reg, USHORT mask, USHORT set);
void        rtl8125_phy_init(void);
void        rtl8125_phy_check_link(void);

/* ---- DMA rings, TX, RX, IRQ, context hook (rtl8125_data.c) -------------------------- */
int         rtl8125_rings_alloc(void);
void        rtl8125_rings_reset(void);
int         rtl8125_tx_ready(void);
int         rtl8125_tx_frame(const UCHAR *frame, USHORT len);
void        rtl8125_tx_reclaim(void);
USHORT      rtl8125_irq(void);
void        rtl8125_hook(void);
void        rtl8125_timer_tick(void);
ULONG       rtl8125_work(void);

#endif
