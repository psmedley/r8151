/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * drv.h - Top-level interface between the OS/2 USB/NDIS layer (os2/) and the
 * Realtek RTL8156 Ethernet hardware layer (rtl/).
 */
#ifndef R8152_DRV_H
#define R8152_DRV_H

#include "os2dd.h"
#include "usb16.h"

#define DRV_NAME      "R8152"
#define DRV_NIF       "R8152_NIF"
#define DRV_VERSION   "0.1.0"
#define DRV_BUILD     "mixed16/32"

/* IDC categories and functions (USBPRM 6.1) */
#define USB_IDC_CATEGORY_HOST       0x90
#define USB_IDC_CATEGORY_USBD       0x91
#define USB_IDC_CATEGORY_CLASS      0x92
#define USB_IDC_CATEGORY_CLIENT     0x93
#define USB_IDC_FUNCTION_ACCIO      0x41
#define USB_IDC_FUNCTION_CANCEL     0x42
#define USB_IDC_FUNCTION_REGISTER   0x43
#define USB_IDC_FUNCTION_PRCIRQ     0x44
#define USB_IDC_FUNCTION_CHKSERV    0x45
#define USB_IDC_FUNCTION_DETDEV     0x46
#define USB_IDC_FUNCTION_SETCONF    0x48
#define USB_IDC_FUNCTION_SETINTF    0x49
#define USB_IDC_FUNCTION_CLRSTALL   0x4A
#define USB_IDC_FUNCTION_UNREGISTER 0x4F

/* Return codes in the request header status (USBPRM 6.1) */
#define USB_IDC_RC_OK               0x0100
#define USB_IDC_ALLOCERR            0x14
#define USB_IDC_RC_SERVREJCTD       0x0119

/* Request flags (USBPRM 6.1.1.1) */
#define USRB_FLAGS_TTYPE_IN         0x0001
#define USRB_FLAGS_TTYPE_OUT        0x0002
#define USRB_FLAGS_TTYPE_SETUP      0x0004
#define USRB_FLAGS_DET_BULK         0x2000
#define USRB_FLAGS_DET_DTGGLEON     0x0800

/* Target USB device: Realtek Semiconductor Corp. USB 10/100/1G/2.5G LAN */
#define R8152_VID_REALTEK           0x0BDA
#define R8152_PID_RTL8156           0x8156

/* USB defaults */
#define USB_DEFAULT_CTRL_ENDPT      0
#define USB_DEFAULT_SRV_INTV        0
#define USB_DEFAULT_PKT_SIZE        64
#define USB_MAX_ERROR_COUNT         3

/* USB bus speeds (determined from endpoint MPS & bcdUSB) */
#define R8152_USB_SPEED_FULL        1
#define R8152_USB_SPEED_HIGH        2
#define R8152_USB_SPEED_SUPER       3

/* Direction for usb_bulk_msg */
#define USB_DIR_OUT                 0
#define USB_DIR_IN                  1

/* Async USB RX / TX data path sizing */
#define USB_RXBUF                   16384U
#define USB_TXAGG_SLOTS             2
#define USB_TXAGG_SZ                16384U  /* 16 KB Bulk-OUT aggregation buffer (Linux default) */
#define USB_TXQ_SLOTS               64      /* power-of-2 software TX ring (64 x 1536 = 96 KB)   */
#define USB_TXQ_STRIDE              1536U   /* 8-byte tx_desc + up to 1514-byte Ethernet frame   */
#define USB_TXSLOTS                 USB_TXQ_SLOTS
#define USB_TXBUF                   1536U
#define TX_ETH_OFF                  8       /* sizeof(r8152_tx_desc_t)                           */

/* SMP transmit-stall mitigation */
#define RT_TX_DROP_STUCK            1

/* Debug / diagnostics */
#define DBG_ADMIN                   0       /* 1 = allow raw register writes via \DEV\R8152$ */
#define TRACE                       0       /* 1 = verbose COM1 trace                        */
#if TRACE
#define tcom(c) tcom_always(c)
#else
#define tcom(c) ((void)(c))
#endif

typedef struct _usb_xfer {
   volatile int  done;
   UCHAR         status;
   USHORT        actual;
} usb_xfer_t;

typedef struct _usb_dev {
   FARPTR16      pDevInfo;
   UCHAR         ctrlId;
   UCHAR         devAddr;
   UCHAR         portNum;
   UCHAR         configValue;
   UCHAR         ifaceNum;
   UCHAR         epBulkIn;
   UCHAR         epBulkOut;
   UCHAR         epIntrIn;
   UCHAR         usbSpeed;
   USHORT        bcdUSB;
   USHORT        bcdDevice;
   USHORT        idVendor;
   USHORT        idProduct;
   USHORT        ep0Mps;
   USHORT        epBulkInMps;
   USHORT        epBulkOutMps;
   USHORT        epIntrInMps;
   UCHAR         epIntrInterval;
   UCHAR         bNumConfigs;
   UCHAR         origConfigValue;
   UCHAR         origBulkIf;
   UCHAR         origBulkAlt;
   UCHAR         origEpIn;
   UCHAR         origEpOut;
   UCHAR         usbdAltIntf;
   UCHAR         needVendorCfgProbe;
   int           attached;
   USHORT        cfgDescLen;
   UCHAR         cfgDesc[512];
} usb_dev_t;

extern usb_dev_t g_usbdev;
extern FARPTR16  gpUSBDIDC;
extern USHORT    gdsUSBDIDC;

/* ---- os2/usb.c ---- */
int    usb_register_client(void);
void   usb_unregister_client(void);
int    usb_probe_vendor_config(usb_dev_t *dev);
int    usb_set_configuration(usb_dev_t *dev, UCHAR configValue);
void   usb_mdelay(USHORT ms);
void   usb_xfer_lock(void);
void   usb_xfer_unlock(void);
int    usb_ctrl_msg(usb_dev_t *dev, UCHAR bmRequestType, UCHAR bRequest,
                    USHORT wValue, USHORT wIndex, void *pData, USHORT len);
int    usb_bulk_msg(usb_dev_t *dev, UCHAR endpoint, int dir,
                    void *pData, USHORT len, USHORT *pActual);

int    usb_rx_start(usb_dev_t *dev, UCHAR ep);
void   usb_rx_stop(void);
void   usb_rx_cancel(usb_dev_t *dev);

USHORT usb_txq_lock(void);
void   usb_txq_unlock(USHORT flags);
USHORT usb_tx_alloc(void);
UCHAR *usb_tx_buf(USHORT slot);
void   usb_tx_release(USHORT slot);
void   usb_tx_reset(void);
int    usb_tx_submit(usb_dev_t *dev, UCHAR ep, USHORT slot, USHORT len);
USHORT usb_tx_qdepth(void);
int    usb_tx_stuck(void);
void   usb_tx_reclaim(void);

USHORT usb_ep_info(USHORT what);
extern USHORT g_xfer_timeout_ms;
extern USHORT g_rx_run, g_rx_err, g_rx_errtot;
extern USHORT g_tx_busy, g_tx_err, g_tx_reclaims;
extern ULONG  g_rx_done_cnt, g_tx_sub_cnt, g_tx_cmp_cnt;

/* USB registration / CHKSERV diagnostics (exposed via \DEV\R8152$) */
#define USB_CHK_LOG_MAX 12
typedef struct _usb_chk_entry {
   USHORT vid;
   USHORT pid;
   USHORT bcdUSB;
   UCHAR  bNumCfg;
   UCHAR  diCfg;
   UCHAR  diIf;
   UCHAR  descType;
   UCHAR  descCfg;
   UCHAR  firstCls;
   UCHAR  flags;       /* bit0=has_vendor, bit1=matched_id, bit2=accepted */
   USHORT descTot;
} usb_chk_entry_t;

extern USHORT          g_initcomplete_cnt;
extern USHORT          g_usb_reg_rc;
extern USHORT          g_usb_setconf_rc;
extern USHORT          g_usb_sc3_rc;
extern USHORT          g_usb_ep0si_rc;
extern UCHAR           g_usb_sc_cb;
extern USHORT          g_usb_ep0sc_rc;
extern UCHAR           g_usb_probe_cfg;
extern USHORT          g_bringup_step;
extern USHORT          g_rx_lastrc2;
extern USHORT          g_tx_lastrc;
extern USHORT          g_usb_chk_cnt;
extern USHORT          g_usb_det_cnt;
extern UCHAR           g_usb_last_fn;
extern USHORT          g_usb_chk_logged;
extern usb_chk_entry_t g_usb_chk_log[USB_CHK_LOG_MAX];

/* ---- rtl/r8152_data.c / rtl/r8152_hw.c ---- */
extern UCHAR g_mymac[6];
extern int   g_hw_ready;
extern int   g_hw_failed;

void   r8152_init_state(void);
int    r8152_early_bringup(void);
int    r8152_open_adapter(void);
void   r8152_close_adapter(void);
void   r8152_reset_mac(void);
void   r8152_on_detach(void);
void   r8152_shutdown(void);
int    r8152_set_station_addr(const UCHAR *mac);
void   r8152_update_rx_mode(void);
void   r8152_poll_link(void);
int    r8152_tx_ready(void);
int    r8152_tx_slot(USHORT slot, USHORT eth_len);
void   r8152_rx_feed(const UCHAR *buf, USHORT len);

/* ---- os2/dbg.c ---- */
void   dbg_init(void);
USHORT r8152_dbg_read(ULONG phys, USHORT max_len);
void   r8152_dbg_write(ULONG phys, USHORT len);

#endif
