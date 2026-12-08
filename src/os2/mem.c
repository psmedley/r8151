/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * mem.c - GDT selector allocation, contiguous low-memory USB DMA blocks, and physical
 * address mapping for the mixed 16/32-bit OS/2 RTL8156 driver (KEE32).
 *
 * Allocates 11 GDT selectors at INIT:
 *   [0..3]  g_ndis_rx_sel[4] : 4 x 48640-byte NDIS 16:16 ReceiveChain buffer blocks
 *   [4]     g_scr_tx_sel     : 1 interrupt-safe scratch selector for NDIS TransmitChain ptrType==0
 *   [5]     g_usb_buf_sel    : 1 permanent selector for 16 KB USB ctrl + TX slots 0..7
 *   [6]     g_usb_tx2_sel    : 1 permanent selector for 16 KB USB TX slots 8..15 (optional)
 *   [7..10] g_usb_rx_sel[4]  : up to 4 x 16 KB contiguous USB Bulk-IN RX DMA blocks
 */
#include "os2dd.h"
#include "usb16.h"

USHORT g_ndis_rx_sel[4];
USHORT g_scr_tx_sel;
USHORT g_usb_buf_sel;
UCHAR *g_usb_buf_va;
ULONG  g_usb_buf_phys;
ULONG  g_usb_buf_size;
USHORT g_usb_tx2_sel;
UCHAR *g_usb_tx2_va;
USHORT g_usb_tx_slots;
USHORT g_usb_rx_sel[4];
UCHAR *g_usb_rx_va[4];
ULONG  g_usb_rx_phys[4];
ULONG  g_usb_rx_size;
USHORT g_usb_rx_slots;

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

   if (!g_init16 || rt_dh_alloc_gdt16(11))
      return -1;
   for (i = 0; i < 4; i++)
      g_ndis_rx_sel[i] = g_init16->gdt_sels[i];
   g_scr_tx_sel  = g_init16->gdt_sels[4];
   g_usb_buf_sel = g_init16->gdt_sels[5];
   g_usb_tx2_sel = g_init16->gdt_sels[6];
   for (i = 0; i < 4; i++)
      g_usb_rx_sel[i] = g_init16->gdt_sels[7 + i];

   /* Contiguous fixed LOW kernel memory for SETUP + sync bounce + TX slots 0..7 (16 KB) */
   if (alloc_contig_block(USBDMA_TOTAL_SIZE, g_usb_buf_sel, &g_usb_buf_va, &g_usb_buf_phys) != 0)
      return -2;
   g_usb_buf_size = USBDMA_TOTAL_SIZE;
   g_usb_tx_slots = 8;

   /* Optional 2nd 16 KB contiguous TX DMA block for TX slots 8..15 (16 total) */
   if (alloc_contig_block(USBDMA_TX2_SIZE, g_usb_tx2_sel, &g_usb_tx2_va, NULL) == 0)
      g_usb_tx_slots = 16;

   /* Up to 4 contiguous 16 KB Bulk-IN RX DMA blocks (slot 0 required, slots 1..3 for pipelining) */
   g_usb_rx_slots = 0;
   g_usb_rx_size  = USBDMA_RX_SIZE;
   for (i = 0; i < 4; i++) {
      if (alloc_contig_block(USBDMA_RX_SIZE, g_usb_rx_sel[i], &g_usb_rx_va[i], &g_usb_rx_phys[i]) != 0) {
         if (i == 0) {
            if (g_usb_tx2_va) {
               KernVMFree(g_usb_tx2_va);
               g_usb_tx2_va = NULL;
            }
            KernVMFree(g_usb_buf_va);
            g_usb_buf_va = NULL;
            return -5;
         }
         break;
      }
      g_usb_rx_slots++;
   }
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
