/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * mem.c - GDT selector allocation, contiguous low-memory USB DMA blocks, and physical
 * address mapping for the mixed 16/32-bit OS/2 RTL8156 driver (KEE32).
 *
 * Allocates 7 GDT selectors at INIT:
 *   [0..3] g_ndis_rx_sel[4] : 4 x 48640-byte NDIS 16:16 ReceiveChain buffer blocks
 *   [4]    g_scr_tx_sel     : 1 interrupt-safe scratch selector for NDIS TransmitChain ptrType==0
 *   [5]    g_usb_buf_sel    : 1 permanent selector for the contiguous 16 KB USB ctrl+TX DMA block
 *   [6]    g_usb_rx_sel     : 1 permanent selector for the contiguous 16 KB USB RX DMA block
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
   USHORT i;

   if (!g_init16 || rt_dh_alloc_gdt16(7))
      return -1;
   for (i = 0; i < 4; i++)
      g_ndis_rx_sel[i] = g_init16->gdt_sels[i];
   g_scr_tx_sel  = g_init16->gdt_sels[4];
   g_usb_buf_sel = g_init16->gdt_sels[5];
   g_usb_rx_sel  = g_init16->gdt_sels[6];

   /* Contiguous fixed LOW kernel memory for SETUP + sync bounce + 8 TX slots (16 KB) */
   if (alloc_contig_block(USBDMA_TOTAL_SIZE, g_usb_buf_sel, &g_usb_buf_va, &g_usb_buf_phys) != 0)
      return -2;
   g_usb_buf_size = USBDMA_TOTAL_SIZE;

   /* Contiguous fixed LOW kernel memory for async Bulk-IN RX buffer (16 KB, page-aligned) */
   if (alloc_contig_block(USBDMA_RX_SIZE, g_usb_rx_sel, &g_usb_rx_va, &g_usb_rx_phys) != 0) {
      KernVMFree(g_usb_buf_va);
      g_usb_buf_va = NULL;
      return -5;
   }
   g_usb_rx_size = USBDMA_RX_SIZE;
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
