/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * usb16.h - OS/2 USBD 16-bit IDC wire structures and DATA16 / contiguous DMA buffer layout.
 *
 * USBD.SYS and OS/2 USB host controller drivers are 16-bit PDDs. Every pointer passed into
 * USBD via IDC (RP_GENIOCTL, RT_USBRB, RT_USBRB.buffer1/buffer2, RT_USBCLASS, RT_USBSETCONF,
 * RT_USBCANCEL) must be a 16:16 FARPTR16.
 *
 * Control/IDC request structures live in DATA16:usb16_base (812 bytes).
 * Control + sync bounce + 8 async TX DMA buffers live in one physically contiguous 16 KB
 * low-memory KernVMAlloc block mapped to g_usb_buf_sel.
 * The async Bulk-IN RX DMA buffer lives in a dedicated physically contiguous 16 KB
 * page-aligned low-memory KernVMAlloc block mapped to g_usb_rx_sel.
 */
#ifndef R8152_USB16_H
#define R8152_USB16_H

#include "os2dd.h"

#pragma pack(push, 1)

/* USB 2.0 section 9.3: setup packet (8 bytes) */
typedef struct {
   UCHAR  bmRequestType;
   UCHAR  bRequest;
   USHORT wValue;
   USHORT wIndex;
   USHORT wLength;
} RT_SETUP;

/* USB 2.0 section 9.6.1: device descriptor (18 bytes) */
typedef struct {
   UCHAR  bLength;
   UCHAR  bDescriptorType;
   USHORT bcdUSB;
   UCHAR  bDeviceClass;
   UCHAR  bDeviceSubClass;
   UCHAR  bDeviceProtocol;
   UCHAR  bMaxPacketSize0;
   USHORT idVendor;
   USHORT idProduct;
   USHORT bcdDevice;
   UCHAR  iManufacturer;
   UCHAR  iProduct;
   UCHAR  iSerialNumber;
   UCHAR  bNumConfigurations;
} RT_DEVDESC;

/* USBPRM 6.1.3.3: device information handed to the class/client driver (USBD's segment, 39 bytes) */
typedef struct {
   UCHAR      ctrlID;
   UCHAR      deviceAddress;
   UCHAR      bConfigurationValue;
   UCHAR      bInterfaceNumber;
   UCHAR      lowSpeedDevice;
   UCHAR      portNum;
   USHORT     parentHubIndex;
   ULONG      rmDevHandle;
   RT_SETUP   clearStalled;
   RT_DEVDESC descriptor;
   UCHAR      configurationData[1];
} RT_DEVINFO;

/* USBPRM 6.1.1.1: I/O request block (55 bytes) */
typedef struct {
   UCHAR    controllerId;
   UCHAR    deviceAddress;
   UCHAR    endPointId;
   UCHAR    status;
   USHORT   flags;
   FARPTR16 buffer1;                /* 16:16 GDT pointer to DMA buffer      */
   USHORT   buffer1Length;
   FARPTR16 buffer2;                /* 16:16 GDT pointer to DMA buffer      */
   USHORT   buffer2Length;
   USHORT   serviceTime;
   USHORT   maxPacketSize;
   FARPTR16 usbIDC;                 /* 16:16 far entry called on completion */
   USHORT   usbDS;                  /* its 16-bit DATA16 segment            */
   UCHAR    category;               /* category value used in the IRQ call  */
   ULONG    requestData1;
   ULONG    requestData2;
   ULONG    requestData3;
   UCHAR    maxErrorCount;
   FARPTR16 nextRb;                 /* not used, 0                          */
   UCHAR    altInterface;
   UCHAR    isoFlags;
   USHORT   isoFrameLength;
   USHORT   isoBuffers;
   UCHAR    Mult;
   UCHAR    HubAddr;
   UCHAR    PortNumb;
} RT_USBRB;

/* USBPRM 6.1.1.2: cancel I/O requests (3 bytes; endPointId 0xFF = all) */
typedef struct {
   UCHAR  controllerId;
   UCHAR  deviceAddress;
   UCHAR  endPointId;
} RT_USBCANCEL;

/* USBPRM 6.1.3.4: detach device (2 bytes) */
typedef struct {
   UCHAR  controllerId;
   UCHAR  deviceAddress;
} RT_USBDETACH;

/* USBPRM 6.1.2.2: set device configuration (14 bytes) */
typedef struct {
   UCHAR    controllerId;
   UCHAR    deviceAddress;
   USHORT   classDriverDS;
   UCHAR    configurationValue;
   ULONG    irqSwitchValue;
   UCHAR    category;
   FARPTR16 setConfiguration;       /* far pointer to setup packet: unused  */
} RT_USBSETCONF;

/* USBPRM 6.1.2.6: register a device class/client driver (6 bytes) */
typedef struct {
   FARPTR16 usbIDC;                 /* 16:16 far IDC entry of this driver   */
   USHORT   usbDS;                  /* its 16-bit DATA16 segment            */
} RT_USBCLASS;

/* USBPRM 6.1.3.3: accept/reject device (8 bytes) */
typedef struct {
   FARPTR16 pDeviceInfo;            /* 16:16 pointer to RT_DEVINFO in USBD  */
   FARPTR16 pFilter;                /* unused                               */
} RT_USBSERVE;

/* Mirror of DATA16:usb16_base in os2/startup16.asm (MUST be 812 bytes!) */
#define USB16_NRP          8
#define USB16_MAX_TXSLOTS  8
#define USB16_SHARED_SIZE  812

struct usb16_shared {
   RP_GENIOCTL   rp[USB16_NRP];            /* 8 * 29 = 232 */
   RT_USBCLASS   reg_rd;                   /* 6            */
   RT_USBSETCONF setconf;                  /* 14           */
   RT_USBCANCEL  cancel_sync;              /* 3            */
   RT_USBCANCEL  cancel_tx;                /* 3            */
   RT_USBCANCEL  cancel_rx;                /* 3            */
   UCHAR         pad1;                     /* 1            */
   RT_USBRB      sync_rb;                  /* 55           */
   RT_USBRB      rx_rb;                    /* 55           */
   RT_USBRB      tx_rb[USB16_MAX_TXSLOTS]; /* 8 * 55 = 440 */
};

#pragma pack(pop)

/* Contiguous low-memory USB control + TX DMA block (mapped by g_usb_buf_sel, 16 KB = 4 pages) */
#define USBDMA_OFF_SETUP     0x0000U    /* RT_SETUP (8 bytes, padded to 16)             */
#define USBDMA_OFF_DATABUF   0x0010U    /* sync control/bulk bounce buffer (1600 bytes) */
#define USBDMA_DATABUF_SZ    1600U
#define USBDMA_OFF_TXBASE    0x0650U    /* 8 x 1600-byte async bulk-OUT TX buffers      */
#define USBDMA_TXSLOT_STRIDE 1600U      /* 8-byte tx_desc + 1514-byte frame + pad       */
#define USBDMA_TOTAL_SIZE    16384UL    /* 0x4000 (4 contiguous 4 KB pages < 64 KB)     */

/* Dedicated contiguous low-memory USB RX DMA block (mapped by g_usb_rx_sel, 32 KB preferred, 16 KB fallback) */
#define USBDMA_RX_SIZE       32768UL    /* 0x8000 (8 contiguous 4 KB pages, 8-byte aligned) */
#define USBDMA_RX_FALLBACK   16384UL    /* 0x4000 fallback if 32 KB contiguous unavailable  */

/* Dedicated contiguous low-memory USB TX aggregation DMA blocks (2 x 16 KB) */
#define USBDMA_TXAGG_SIZE    16384UL    /* 0x4000 (matches Linux r8152 agg_buf_sz = 16 KB)  */
#define USBDMA_TXQ_SIZE      98304UL    /* 64 x 1536-byte fixed CPU TX staging ring (96 KB) */

/* Setup called from rt_init32() before INIT COMPLETE */
void usb_setup_16(USHORT data16_sel, USHORT off_usb16);

#endif
