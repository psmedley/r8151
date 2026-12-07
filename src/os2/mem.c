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

int mem_init(void)
{
   void  *va = NULL;
   void  *rx_va = NULL;
   short  sel = 0;
   KEEVMPageList pl;
   ULONG  nrpages = 0;
   USHORT i;

   if (!g_init16 || rt_dh_alloc_gdt16(7))
      return -1;
   for (i = 0; i < 4; i++)
      g_ndis_rx_sel[i] = g_init16->gdt_sels[i];
   g_scr_tx_sel  = g_init16->gdt_sels[4];
   g_usb_buf_sel = g_init16->gdt_sels[5];
   g_usb_rx_sel  = g_init16->gdt_sels[6];

   /* Contiguous fixed LOW kernel memory for SETUP + sync bounce + 8 TX slots (16 KB) */
   if (KernVMAlloc(USBDMA_TOTAL_SIZE, KEE_VMA_FIXED | KEE_VMA_CONTIG, &va, (void **)-1, &sel) != 0 || !va)
      return -2;
   if (KernLinToPageList(va, 4096UL, &pl, &nrpages) != 0) {
      KernVMFree(va);
      return -3;
   }
   if (rt_dh_lin_to_gdt(g_usb_buf_sel, (ULONG)va, USBDMA_TOTAL_SIZE) != 0) {
      KernVMFree(va);
      return -4;
   }
   rt_setmem(va, 0, (USHORT)USBDMA_TOTAL_SIZE);
   g_usb_buf_va   = (UCHAR *)va;
   g_usb_buf_phys = pl.addr;
   g_usb_buf_size = USBDMA_TOTAL_SIZE;

   /* Contiguous fixed LOW kernel memory for async Bulk-IN RX buffer (16 KB, page-aligned) */
   if (KernVMAlloc(USBDMA_RX_SIZE, KEE_VMA_FIXED | KEE_VMA_CONTIG, &rx_va, (void **)-1, &sel) != 0 || !rx_va) {
      KernVMFree(va);
      g_usb_buf_va = NULL;
      return -5;
   }
   if (KernLinToPageList(rx_va, 4096UL, &pl, &nrpages) != 0) {
      KernVMFree(rx_va);
      KernVMFree(va);
      g_usb_buf_va = NULL;
      return -6;
   }
   if (rt_dh_lin_to_gdt(g_usb_rx_sel, (ULONG)rx_va, USBDMA_RX_SIZE) != 0) {
      KernVMFree(rx_va);
      KernVMFree(va);
      g_usb_buf_va = NULL;
      return -7;
   }
   rt_setmem(rx_va, 0, (USHORT)USBDMA_RX_SIZE);
   g_usb_rx_va   = (UCHAR *)rx_va;
   g_usb_rx_phys = pl.addr;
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
