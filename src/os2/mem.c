/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * mem.c - Flat 32-bit DMA memory and physical MMIO mapping (OS/2 KEE).
 *
 * Uses KernVMAlloc + KernLinToPageList so DMA descriptor rings, TX/RX DMA buffers,
 * and BAR MMIO all live in flat 32-bit kernel address space with zero per-packet
 * GDT selector remapping.
 * Only 5 GDT selectors are allocated at INIT: 4 for 16-bit NDIS ReceiveChain buffers
 * and 1 interrupt-safe scratch selector (g_scr_tx_sel) for NDIS TransmitChain
 * physical blocks (ptrType == 0).
 */
#include "drv.h"

#define NCHUNK      24                          /* 24 x 64 KB = 1.5 MB contiguous DMA pool */
#define CHUNK_SZ    0x10000UL

static UCHAR *g_cva[NCHUNK];
static ULONG  g_cphys[NCHUNK];
static ULONG  g_cused[NCHUNK];
static USHORT g_nchunk;

USHORT g_ndis_rx_sel[4];
USHORT g_scr_tx_sel;

/* Allocate fixed (optionally physically contiguous) 32-bit flat memory with EARLYMEMINIT fallback */
static int vmalloc_flat(ULONG size, ULONG extra_flags, void **out_va, ULONG *out_phys)
{
   void *va = NULL;
   short sel = 0;
   ULONG flags = KEE_VMA_FIXED | extra_flags | KEE_VMA_USEHIGHMEM;
   APIRET rc;

   rc = KernVMAlloc(size, flags, &va, (void **)-1, &sel);
   if (rc == 87 && (flags & KEE_VMA_USEHIGHMEM)) {
      flags &= ~KEE_VMA_USEHIGHMEM;
      rc = KernVMAlloc(size, flags, &va, (void **)-1, &sel);
   }
   if (rc != 0 || !va)
      return -1;
   if (out_phys) {
      KEEVMPageList pl;
      ULONG nrpages = 0;

      if (KernLinToPageList(va, 4096UL, &pl, &nrpages) != 0) {
         KernVMFree(va);
         return -2;
      }
      *out_phys = pl.addr;
   }
   *out_va = va;
   return 0;
}

/* INIT: reserve the 5 GDT selectors for NDIS 16-bit interop and allocate contiguous DMA chunks. */
int mem_init(void)
{
   USHORT i;

   if (!g_init16 || rt_dh_alloc_gdt16(5))
      return -1;
   for (i = 0; i < 4; i++)
      g_ndis_rx_sel[i] = g_init16->gdt_sels[i];
   g_scr_tx_sel = g_init16->gdt_sels[4];

   for (i = 0; i < NCHUNK; i++) {
      void *va = NULL;
      ULONG ph = 0;

      if (vmalloc_flat(CHUNK_SZ, KEE_VMA_CONTIG, &va, &ph))
         break;
      g_cva[i]   = (UCHAR *)va;
      g_cphys[i] = ph;
      g_cused[i] = 0;
   }
   g_nchunk = i;
   return g_nchunk ? 0 : -2;
}

/* Carve a buffer whose PHYSICAL address is aligned to align (power of 2, <= 4096). */
int dma_get_al(USHORT size, USHORT align, DMA *d)
{
   USHORT c;
   ULONG  pad, m, sz;

   if (align < 8)
      align = 8;
   m  = (ULONG)(align - 1);
   sz = ((ULONG)size + 7UL) & ~7UL;
   for (c = 0; c < g_nchunk; c++) {
      ULONG ph = g_cphys[c] + g_cused[c];

      pad = ((ULONG)align - (ph & m)) & m;
      if (g_cused[c] + pad + sz > CHUNK_SZ)
         continue;
      g_cused[c] += pad;
      d->va   = g_cva[c] + g_cused[c];
      d->phys = g_cphys[c] + g_cused[c];
      g_cused[c] += sz;
      rt_setmem(d->va, 0, (USHORT)sz);
      return 0;
   }
   return -1;
}

int dma_get(USHORT size, DMA *d)
{
   return dma_get_al(size, 8, d);
}

USHORT dma_free_bytes(void)
{
   USHORT c;
   ULONG  best = 0;

   for (c = 0; c < g_nchunk; c++) {
      ULONG rem = CHUNK_SZ - g_cused[c];
      if (rem > best)
         best = rem;
   }
   return (USHORT)(best > 0xFFFFUL ? 0xFFFFU : best);
}

USHORT dma_nchunks(void) { return g_nchunk; }
USHORT dma_chunk_free(USHORT c)
{
   ULONG rem = (c < g_nchunk) ? (CHUNK_SZ - g_cused[c]) : 0UL;
   return (USHORT)(rem > 0xFFFFUL ? 0xFFFFU : rem);
}

/* Task-time physical-to-linear mapping (same algorithm as iwlwifi / uniaud32). */
void *phys_ioremap(ULONG phys, ULONG size)
{
   ULONG off  = phys & 0xFFFUL;
   ULONG base = phys & ~0xFFFUL;
   ULONG len  = (size + off + 0xFFFUL) & ~0xFFFUL;
   void *va   = NULL;
   short sel  = 0;

   if (!len)
      len = 4096UL;
   if (KernVMAlloc(len, KEE_VMA_PHYS, &va, (void **)&base, &sel) != 0 || !va)
      return NULL;
   return (void *)((UCHAR *)va + off);
}

void phys_iounmap(void *va)
{
   if (va)
      KernVMFree((void *)(((ULONG)va) & ~0xFFFUL));
}
