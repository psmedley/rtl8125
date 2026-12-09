/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * rtl8125_data.c - RTL8125 256-entry TX/RX DMA descriptor rings, transmit submission,
 * receive polling, IRQ top-half, and serialized context-hook bottom-half.
 */
#include "drv.h"
#include "ndis.h"

/* Compile-time descriptor size check (RTL8125 classic descriptor = 16 bytes) */
typedef char chk_rtl_desc_sz[(sizeof(RTL_DESC) == 16) ? 1 : -1];

static USHORT g_tx_lock;

int rtl8125_rings_alloc(void)
{
   USHORT i;

   if (g_rtl.rings_alloc)
      return 0;

   /* Descriptor rings MUST be 256-byte aligned in physical memory */
   if (dma_get_al((USHORT)(RTL_NUM_TX_DESC * sizeof(RTL_DESC)), 256, &g_rtl.tx_ring_dma) != 0)
      return -1;
   if (dma_get_al((USHORT)(RTL_NUM_RX_DESC * sizeof(RTL_DESC)), 256, &g_rtl.rx_ring_dma) != 0)
      return -2;

   g_rtl.tx_desc = (RTL_DESC *)g_rtl.tx_ring_dma.va;
   g_rtl.rx_desc = (RTL_DESC *)g_rtl.rx_ring_dma.va;

   for (i = 0; i < RTL_NUM_TX_DESC; i++) {
      if (dma_get_al(RTL_TX_BUF_STRIDE, 64, &g_rtl.tx_buf[i]) != 0)
         return -3;
   }
   for (i = 0; i < RTL_NUM_RX_DESC; i++) {
      if (dma_get_al(RTL_RX_BUF_STRIDE, 64, &g_rtl.rx_buf[i]) != 0)
         return -4;
   }

   g_rtl.rings_alloc = 1;
   return 0;
}

void rtl8125_rings_reset(void)
{
   USHORT i;

   g_rtl.cur_tx   = 0;
   g_rtl.dirty_tx = 0;
   g_rtl.cur_rx   = 0;

   for (i = 0; i < RTL_NUM_TX_DESC; i++) {
      g_rtl.tx_desc[i].opts1   = 0UL;
      g_rtl.tx_desc[i].opts2   = 0UL;
      g_rtl.tx_desc[i].addr_lo = g_rtl.tx_buf[i].phys;
      g_rtl.tx_desc[i].addr_hi = 0UL;
   }
   for (i = 0; i < RTL_NUM_RX_DESC; i++) {
      ULONG flags = DESC_OWN | RTL_RX_DMA_BUF_SIZE;
      if (i == RTL_NUM_RX_DESC - 1)
         flags |= DESC_RING_END;
      g_rtl.rx_desc[i].addr_lo = g_rtl.rx_buf[i].phys;
      g_rtl.rx_desc[i].addr_hi = 0UL;
      g_rtl.rx_desc[i].opts2   = 0UL;
      g_rtl.rx_desc[i].opts1   = flags;
   }
   rt_mb();
}

int rtl8125_tx_ready(void)
{
   return (g_rtl.up && g_rtl.rings_alloc) ? 1 : 0;
}

/* Reclaim completed TX descriptors (called under g_tx_lock or from context hook) */
static USHORT tx_reclaim_locked(void)
{
   ULONG  dirty = g_rtl.dirty_tx;
   ULONG  cur   = g_rtl.cur_tx;
   USHORT done  = 0;

   while (dirty != cur) {
      USHORT entry = (USHORT)(dirty & (RTL_NUM_TX_DESC - 1));
      volatile RTL_DESC *txd = &g_rtl.tx_desc[entry];

      if (txd->opts1 & DESC_OWN)
         break;
      dirty++;
      done++;
      g_rtl.tx_reclaimed++;
   }

   if (dirty != g_rtl.dirty_tx) {
      g_rtl.dirty_tx = dirty;
      g_rtl.work_seq++;
      /* Kick TX doorbell if more frames remain queued (prevents lost TX polls on bursts) */
      if (dirty != g_rtl.cur_tx && g_rtl.up)
         mmio_wr16(RTL_TXPOLL_8125, 0x0001U);
   }
   return done;
}

static USHORT tx_reclaim_count(void)
{
   USHORT fl, cid, done = 0;

   if (!g_rtl.rings_alloc)
      return 0;
   fl = rt_irq_save();
   cid = (USHORT)(rt_cpu_id() + 1);
   if (rt_lock_try(&g_tx_lock, cid) == 0) {
      done = tx_reclaim_locked();
      rt_lock_release(&g_tx_lock);
   }
   rt_irq_restore(fl);
   return done;
}

void rtl8125_tx_reclaim(void)
{
   (void)tx_reclaim_count();
}

int rtl8125_tx_frame(const UCHAR *frame, USHORT len)
{
   USHORT fl, cid, entry, tx_len;
   volatile RTL_DESC *txd;
   ULONG opts1;

   if (!g_rtl.up || !g_rtl.rings_alloc)
      return -1;
   if (len < 14 || len > MAX_FRAME_SIZE)
      return -1;

   fl = rt_irq_save();
   cid = (USHORT)(rt_cpu_id() + 1);
   if (rt_lock_acquire(&g_tx_lock, cid)) {
      rt_irq_restore(fl);
      return -2;
   }

   tx_reclaim_locked();
   if ((g_rtl.cur_tx - g_rtl.dirty_tx) >= (ULONG)(RTL_NUM_TX_DESC - 1)) {
      rt_lock_release(&g_tx_lock);
      rt_irq_restore(fl);
      return -2;
   }

   entry = (USHORT)(g_rtl.cur_tx & (RTL_NUM_TX_DESC - 1));
   rt_movmem(g_rtl.tx_buf[entry].va, frame, len);

   /* Zero-pad short Ethernet frames to 60 bytes (avoids RTL8125 short-UDP quirk and data leak) */
   tx_len = len;
   if (tx_len < RTL_MIN_ETH_TX_LEN) {
      rt_setmem(g_rtl.tx_buf[entry].va + tx_len, 0, (USHORT)(RTL_MIN_ETH_TX_LEN - tx_len));
      tx_len = RTL_MIN_ETH_TX_LEN;
   }

   txd = &g_rtl.tx_desc[entry];
   txd->addr_lo = g_rtl.tx_buf[entry].phys;
   txd->addr_hi = 0UL;
   txd->opts2   = 0UL;

   opts1 = DESC_OWN | DESC_FIRST_FRAG | DESC_LAST_FRAG | (ULONG)tx_len;
   if (entry == RTL_NUM_TX_DESC - 1)
      opts1 |= DESC_RING_END;

   rt_mb();
   txd->opts1 = opts1;
   rt_mb();

   g_rtl.cur_tx++;
   mmio_wr16(RTL_TXPOLL_8125, 0x0001U);

   rt_lock_release(&g_tx_lock);
   rt_irq_restore(fl);
   return 0;
}

/* ---- RX ring drain (called in serialized context hook) ------------------------------ */
static USHORT rtl_rx_poll(USHORT budget)
{
   USHORT count;

   for (count = 0; count < budget; count++) {
      USHORT entry = (USHORT)(g_rtl.cur_rx & (RTL_NUM_RX_DESC - 1));
      volatile RTL_DESC *desc = &g_rtl.rx_desc[entry];
      ULONG status, eor;
      USHORT pkt_size, h;
      UCHAR *dst;

      status = desc->opts1;
      if (status & DESC_OWN)
         break;

      rt_mb();

      if (status & RX_DESC_RES) {
         g_rtl.rx_hw_err++;
         if (status & RX_DESC_CRC)
            ndis_add_rx_crc_err();
         goto recycle;
      }

      /* Drop fragmented / oversize frames */
      if ((status & (DESC_FIRST_FRAG | DESC_LAST_FRAG)) != (DESC_FIRST_FRAG | DESC_LAST_FRAG)) {
         g_rtl.rx_hw_err++;
         goto recycle;
      }

      pkt_size = (USHORT)(status & RX_DESC_LEN_MASK);
      /* Minimum valid Ethernet frame with 4-byte FCS is 18 bytes (14 hdr + 4 FCS) */
      if (pkt_size < 18 || pkt_size > (USHORT)(MAX_FRAME_SIZE + 4)) {
         g_rtl.rx_hw_err++;
         goto recycle;
      }

      /* Strip 4-byte Ethernet FCS */
      pkt_size = (USHORT)(pkt_size - 4);

      dst = ndis_rx_get(&h);
      if (dst) {
         rt_movmem(dst, g_rtl.rx_buf[entry].va, pkt_size);
         ndis_rx_put(h, pkt_size);
      }

recycle:
      eor = (entry == RTL_NUM_RX_DESC - 1) ? DESC_RING_END : 0UL;
      desc->addr_lo = g_rtl.rx_buf[entry].phys;
      desc->addr_hi = 0UL;
      desc->opts2   = 0UL;
      rt_mb();
      desc->opts1   = DESC_OWN | eor | RTL_RX_DMA_BUF_SIZE;

      g_rtl.cur_rx++;
      g_rtl.work_seq++;
   }
   return count;
}

/* ---- Interrupt top-half (called from pci.c:dd_irq_c at interrupt time) -------------- */
USHORT rtl8125_irq(void)
{
   ULONG status;

   if (!g_rtl.up)
      return 0;

   status = mmio_rd32(RTL_INTRSTATUS_8125);
   if ((status & 0xFFFFUL) == 0xFFFFUL || !(status & g_rtl.irq_mask))
      return 0;

   /* Mask device interrupts until context hook completes, then acknowledge status */
   mmio_wr32(RTL_INTRMASK_8125, 0UL);
   mmio_wr32(RTL_INTRSTATUS_8125, status);
   (void)mmio_rd32(RTL_INTRMASK_8125);

   g_rtl.pending_isr |= status;
   return 1;
}

/* ---- Context-hook bottom-half (called from pci.c:dd_hook_c) ------------------------- */
void rtl8125_hook(void)
{
   ULONG  isr;
   UCHAR  poll_link;
   USHORT fl, rx_done, tx_done;

   if (!g_rtl.up)
      return;

   fl = rt_irq_save();
   isr = g_rtl.pending_isr;
   g_rtl.pending_isr = 0;
   poll_link = g_rtl.link_poll_req;
   g_rtl.link_poll_req = 0;
   rt_irq_restore(fl);

   tx_done = tx_reclaim_count();
   rx_done = rtl_rx_poll(128);

   if ((isr & INTR_LINKCHG) || poll_link)
      rtl8125_phy_check_link();

   if (!g_rtl.up)
      return;

   /* Dynamic hardware timer-based interrupt moderation (modeled on OpenBSD if_rge):
    * zero delay when idle, batches burst traffic into TIMERINT0 intervals when busy. */
   if (g_rtl.coal_ticks && g_irq_count) {
      if (g_rtl.sim_im) {
         if (rx_done == 0 && tx_done == 0) {
            mmio_wr32(RTL_TIMERINT0, 0UL);
            mmio_wr32(RTL_INTRSTATUS_8125, INTR_PCSTIMEOUT);
            g_rtl.sim_im   = 0;
            g_rtl.irq_mask = RTL8125_IRQ_MASK;
            mmio_wr32(RTL_INTRMASK_8125, g_rtl.irq_mask);
            /* Drain any frame that arrived during the mask transition */
            tx_reclaim_count();
            rtl_rx_poll(64);
         } else {
            mmio_wr32(RTL_TIMERCNT, 1UL);
            mmio_wr32(RTL_INTRSTATUS_8125, INTR_PCSTIMEOUT);
            mmio_wr32(RTL_INTRMASK_8125, g_rtl.irq_mask);
         }
      } else if (rx_done > 0 || tx_done > 0) {
         mmio_wr32(RTL_TIMERINT0, g_rtl.coal_ticks);
         mmio_wr32(RTL_TIMERCNT, 1UL);
         mmio_wr32(RTL_INTRSTATUS_8125, INTR_PCSTIMEOUT);
         g_rtl.sim_im   = 1;
         g_rtl.irq_mask = RTL8125_IRQ_MASK_TIMER;
         mmio_wr32(RTL_INTRMASK_8125, g_rtl.irq_mask);
      } else {
         mmio_wr32(RTL_INTRMASK_8125, g_rtl.irq_mask);
      }
   } else {
      if (g_rtl.sim_im) {
         mmio_wr32(RTL_TIMERINT0, 0UL);
         mmio_wr32(RTL_INTRSTATUS_8125, INTR_PCSTIMEOUT);
         g_rtl.sim_im   = 0;
         g_rtl.irq_mask = RTL8125_IRQ_MASK;
      }
      mmio_wr32(RTL_INTRMASK_8125, g_rtl.irq_mask);
   }

   if (rx_done >= 128) {
      hook_arm();
   } else if (!g_rtl.sim_im) {
      USHORT next_rx = (USHORT)(g_rtl.cur_rx & (RTL_NUM_RX_DESC - 1));
      if (!(g_rtl.rx_desc[next_rx].opts1 & DESC_OWN))
         hook_arm();
   }
}

void rtl8125_timer_tick(void)
{
   g_rtl.link_poll_req = 1;
}

ULONG rtl8125_work(void)
{
   return g_rtl.work_seq;
}
