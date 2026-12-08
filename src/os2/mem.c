/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * mem.c - GDT selector allocation, contiguous low-memory USB DMA blocks, and physical
 * address mapping for the mixed 16/32-bit OS/2 RTL8156 driver (KEE32).
 *
 * Allocates 9 GDT selectors at INIT:
 *   [0..3] g_ndis_rx_sel[4]  : 4 x 48640-byte NDIS 16:16 ReceiveChain buffer blocks
 *   [4]    g_scr_tx_sel      : 1 interrupt-safe scratch selector for NDIS TransmitChain ptrType==0
 *   [5]    g_usb_buf_sel     : 1 permanent selector for 16 KB USB ctrl + sync bounce DMA block
 *   [6]    g_usb_rx_sel      : 1 permanent selector for 16 KB USB Bulk-IN RX DMA block
 *   [7..8] g_usb_txa_sel[2]  : 2 permanent selectors for 2 x 16 KB USB Bulk-OUT TX agg DMA blocks
 */
#include "os2dd.h"
#include "usb16.h"

USHORT g_ndis_rx_sel[4];
USHORT g_scr_tx_sel;
USHORT g_usb_buf_sel;
UCHAR *g_usb_buf_va;
ULONG  g_usb_buf_phys;
ULONG  g_usb_buf_size;
USHORT g_usb_rx_sel;
UCHAR *g_usb_rx_va;
ULONG  g_usb_rx_phys;
ULONG  g_usb_rx_size;
USHORT g_usb_txa_sel[2];
UCHAR *g_usb_txa_va[2];
UCHAR *g_usb_txq_va;

static int alloc_contig_block(ULONG sz, USHORT gdt_sel, UCHAR **va_out, ULONG *phys_out)
{
   void *va = NULL;
   short sel = 0;
   KEEVMPageList pl;
   ULONG nrpages = 0;

   if (KernVMAlloc(sz, KEE_VMA_FIXED | KEE_VMA_CONTIG, &va, (void **)-1, &sel) != 0 || !va)
      return -1;
   if (KernLinToPageList(va, 4096UL, &pl, &nrpages) != 0) {
      KernVMFree(va);
      return -2;
   }
   if (rt_dh_lin_to_gdt(gdt_sel, (ULONG)va, sz) != 0) {
      KernVMFree(va);
      return -3;
   }
   rt_setmem(va, 0, (USHORT)sz);
   *va_out = (UCHAR *)va;
   if (phys_out)
      *phys_out = pl.addr;
   return 0;
}

int mem_init(void)
{
   void *qva = NULL;
   short sel = 0;
   USHORT i;

   if (!g_init16 || rt_dh_alloc_gdt16(9))
      return -1;
   for (i = 0; i < 4; i++)
      g_ndis_rx_sel[i] = g_init16->gdt_sels[i];
   g_scr_tx_sel     = g_init16->gdt_sels[4];
   g_usb_buf_sel    = g_init16->gdt_sels[5];
   g_usb_rx_sel     = g_init16->gdt_sels[6];
   g_usb_txa_sel[0] = g_init16->gdt_sels[7];
   g_usb_txa_sel[1] = g_init16->gdt_sels[8];

   /* Contiguous fixed LOW kernel memory for SETUP + sync bounce (16 KB) */
   if (alloc_contig_block(USBDMA_TOTAL_SIZE, g_usb_buf_sel, &g_usb_buf_va, &g_usb_buf_phys) != 0)
      return -2;
   g_usb_buf_size = USBDMA_TOTAL_SIZE;

   /* Contiguous fixed LOW kernel memory for async Bulk-IN RX buffer (32 KB preferred, 16 KB fallback) */
   if (alloc_contig_block(USBDMA_RX_SIZE, g_usb_rx_sel, &g_usb_rx_va, &g_usb_rx_phys) == 0) {
      g_usb_rx_size = USBDMA_RX_SIZE;
   } else if (alloc_contig_block(USBDMA_RX_FALLBACK, g_usb_rx_sel, &g_usb_rx_va, &g_usb_rx_phys) == 0) {
      g_usb_rx_size = USBDMA_RX_FALLBACK;
   } else {
      KernVMFree(g_usb_buf_va);
      g_usb_buf_va = NULL;
      return -5;
   }

   /* Two contiguous 16 KB Bulk-OUT TX aggregation DMA blocks */
   for (i = 0; i < 2; i++) {
      if (alloc_contig_block(USBDMA_TXAGG_SIZE, g_usb_txa_sel[i], &g_usb_txa_va[i], NULL) != 0) {
         if (i == 1) {
            KernVMFree(g_usb_txa_va[0]);
            g_usb_txa_va[0] = NULL;
         }
         KernVMFree(g_usb_rx_va);
         g_usb_rx_va = NULL;
         KernVMFree(g_usb_buf_va);
         g_usb_buf_va = NULL;
         return -6;
      }
   }

   /* Fixed (non-contiguous) 96 KB software TX staging ring (64 x 1536 bytes) */
   if (KernVMAlloc(USBDMA_TXQ_SIZE, KEE_VMA_FIXED, &qva, (void **)-1, &sel) != 0 || !qva) {
      KernVMFree(g_usb_txa_va[1]);
      KernVMFree(g_usb_txa_va[0]);
      KernVMFree(g_usb_rx_va);
      KernVMFree(g_usb_buf_va);
      g_usb_txa_va[0] = g_usb_txa_va[1] = g_usb_rx_va = g_usb_buf_va = NULL;
      return -7;
   }
   g_usb_txq_va = (UCHAR *)qva;
   return 0;
}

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
