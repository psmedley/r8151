/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * r8152_regs.h - Register and bitfield definitions for Realtek RTL8152/RTL8153/RTL8156
 * USB Ethernet controllers, ported from Linux drivers/net/usb/r8152.c and
 * include/linux/usb/r8152.h (Copyright (c) 2014-2020 Realtek Semiconductor Corp.).
 */
#ifndef R8152_REGS_H
#define R8152_REGS_H

#ifndef BIT
#define BIT(n)  (1UL << (n))
#endif

/* USB Vendor Control Requests (include/linux/usb/r8152.h) */
#define RTL8152_REQT_READ               0xC0
#define RTL8152_REQT_WRITE              0x40
#define RTL8152_REQ_GET_REGS            0x05
#define RTL8152_REQ_SET_REGS            0x05

#define BYTE_EN_DWORD                   0xFF
#define BYTE_EN_WORD                    0x33
#define BYTE_EN_BYTE                    0x11
#define BYTE_EN_SIX_BYTES               0x3F
#define BYTE_EN_START_MASK              0x0F
#define BYTE_EN_END_MASK                0xF0

#define MCU_TYPE_PLA                    0x0100
#define MCU_TYPE_USB                    0x0000

/* PLA Registers */
#define PLA_IDR                         0xC000
#define PLA_RCR                         0xC010
#define PLA_RCR1                        0xC012
#define PLA_RMS                         0xC016
#define PLA_RXFIFO_CTRL0                0xC0A0
#define PLA_RXFIFO_FULL                 0xC0A2
#define PLA_RXFIFO_CTRL1                0xC0A4
#define PLA_RX_FIFO_FULL                0xC0A6
#define PLA_RXFIFO_CTRL2                0xC0A8
#define PLA_RX_FIFO_EMPTY               0xC0AA
#define PLA_DMY_REG0                    0xC0B0
#define PLA_FMC                         0xC0B4
#define PLA_CFG_WOL                     0xC0B6
#define PLA_TEREDO_CFG                  0xC0BC
#define PLA_TEREDO_WAKE_BASE            0xC0C4
#define PLA_MAR                         0xCD00
#define PLA_BACKUP                      0xD000
#define PLA_BDC_CR                      0xD1A0
#define PLA_TEREDO_TIMER                0xD2CC
#define PLA_REALWOW_TIMER               0xD2E8
#define PLA_SUSPEND_FLAG                0xD38A
#define PLA_INDICATE_FALG               0xD38C
#define PLA_EXTRA_STATUS                0xD398
#define PLA_GPHY_CTRL                   0xD3AE
#define PLA_POL_GPIO_CTRL               0xDC6A
#define PLA_EFUSE_DATA                  0xDD00
#define PLA_EFUSE_CMD                   0xDD02
#define PLA_BOOT_CTRL                   0xE004
#define PLA_LWAKE_CTRL_REG              0xE007
#define PLA_EEE_CR                      0xE040
#define PLA_EEE_TXTWSYS                 0xE04C
#define PLA_EEE_TXTWSYS_2P5G            0xE058
#define PLA_EEEP_CR                     0xE080
#define PLA_MAC_PWR_CTRL                0xE0C0
#define PLA_MAC_PWR_CTRL2               0xE0CA
#define PLA_MAC_PWR_CTRL3               0xE0CC
#define PLA_MAC_PWR_CTRL4               0xE0CE
#define PLA_WDT6_CTRL                   0xE428
#define PLA_TCR0                        0xE610
#define PLA_TCR1                        0xE612
#define PLA_MTPS                        0xE615
#define PLA_TXFIFO_CTRL                 0xE618
#define PLA_TXFIFO_FULL                 0xE61A
#define PLA_RSTTALLY                    0xE800
#define PLA_CR                          0xE813
#define PLA_CRWECR                      0xE81C
#define PLA_CONFIG12                    0xE81E
#define PLA_CONFIG34                    0xE820
#define PLA_CONFIG5                     0xE822
#define PLA_PHY_PWR                     0xE84C
#define PLA_OOB_CTRL                    0xE84F
#define PLA_CPCR                        0xE854
#define PLA_MISC_0                      0xE858
#define PLA_MISC_1                      0xE85A
#define PLA_OCP_GPHY_BASE               0xE86C
#define PLA_TALLYCNT                    0xE890
#define PLA_SFF_STS_7                   0xE8DE
#define PLA_PHYSTATUS                   0xE908
#define PLA_CONFIG6                     0xE90A
#define PLA_USB_CFG                     0xE952

/* USB Registers */
#define USB_USB2PHY                     0xB41E
#define USB_SSPHYLINK1                  0xB426
#define USB_SSPHYLINK2                  0xB428
#define USB_L1_CTRL                     0xB45E
#define USB_U2P3_CTRL                   0xB460
#define USB_CSR_DUMMY1                  0xB464
#define USB_CSR_DUMMY2                  0xB466
#define USB_DEV_STAT                    0xB808
#define USB_CONNECT_TIMER               0xCBF8
#define USB_MSC_TIMER                   0xCBFC
#define USB_BURST_SIZE                  0xCFC0
#define USB_FW_FIX_EN0                  0xCFCA
#define USB_FW_FIX_EN1                  0xCFCC
#define USB_LPM_CONFIG                  0xCFD8
#define USB_ECM_OPTION                  0xCFEE
#define USB_MISC_2                      0xCFFF
#define USB_ECM_OP                      0xD26B
#define USB_GPHY_CTRL                   0xD284
#define USB_SPEED_OPTION                0xD32A
#define USB_FW_CTRL                     0xD334
#define USB_FC_TIMER                    0xD340
#define USB_USB_CTRL                    0xD406
#define USB_PHY_CTRL                    0xD408
#define USB_TX_AGG                      0xD40A
#define USB_RX_BUF_TH                   0xD40C
#define USB_LPM_CTRL                    0xD41A
#define USB_USB_TIMER                   0xD428
#define USB_RX_EARLY_TIMEOUT            0xD42C
#define USB_RX_EARLY_SIZE               0xD42E
#define USB_RX_EXTRA_AGGR_TMR           0xD432
#define USB_TX_DMA                      0xD434
#define USB_UPT_RXDMA_OWN               0xD437
#define USB_UPHY3_MDCMDIO               0xD480
#define USB_TOLERANCE                   0xD490
#define USB_BMU_RESET                   0xD4B0
#define USB_BMU_CONFIG                  0xD4B4
#define USB_U1U2_TIMER                  0xD4DA
#define USB_FW_TASK                     0xD4E8
#define USB_RX_AGGR_NUM                 0xD4EE
#define USB_UPS_CTRL                    0xD800
#define USB_POWER_CUT                   0xD80A
#define USB_MISC_0                      0xD81A
#define USB_MISC_1                      0xD81F
#define USB_AFE_CTRL2                   0xD824
#define USB_UPHY_XTAL                   0xD826
#define USB_UPS_CFG                     0xD842
#define USB_UPS_FLAGS                   0xD848

/* OCP GPHY Registers */
#define OCP_BASE_MII                    0xA400
#define OCP_PHY_STATUS                  0xA420
#define OCP_INTR_EN                     0xA424
#define OCP_NCTL_CFG                    0xA42C
#define OCP_POWER_CFG                   0xA430
#define OCP_EEE_CFG                     0xA432
#define OCP_SRAM_ADDR                   0xA436
#define OCP_SRAM_DATA                   0xA438
#define OCP_DOWN_SPEED                  0xA442
#define OCP_EEE_ABLE                    0xA5C4
#define OCP_EEE_ADV                     0xA5D0
#define OCP_EEE_LPABLE                  0xA5D2
#define OCP_10GBT_CTRL                  0xA5D4
#define OCP_10GBT_STAT                  0xA5D6
#define OCP_EEE_LPABLE2                 0xA6D0
#define OCP_EEE_ADV2                    0xA6D4
#define OCP_PHY_STATE                   0xA708
#define OCP_PHY_PATCH_STAT              0xB800
#define OCP_PHY_PATCH_CMD               0xB820
#define OCP_PHY_LOCK                    0xB82E
#define OCP_SRAM2_ADDR                  0xB87C
#define OCP_SRAM2_DATA                  0xB87E
#define OCP_SYSCLK_CFG                  0xC416

/* SRAM Registers */
#define SRAM_GREEN_CFG                  0x8011

/* PLA_RCR */
#define RCR_AAP                         0x00000001UL
#define RCR_APM                         0x00000002UL
#define RCR_AM                          0x00000004UL
#define RCR_AB                          0x00000008UL
#define RCR_ACPT_ALL                    (RCR_AAP | RCR_APM | RCR_AM | RCR_AB)
#define SLOT_EN                         BIT(11)

/* PLA_RCR1 */
#define OUTER_VLAN                      BIT(7)
#define INNER_VLAN                      BIT(6)

/* PLA_RXFIFO_FULL */
#define RXFIFO_FULL_MASK                0x0FFFU

/* PLA_FMC */
#define FMC_FCR_MCU_EN                  0x0001U

/* PLA_EEEP_CR */
#define EEEP_CR_EEEP_TX                 0x0002U

/* PLA_WDT6_CTRL */
#define WDT6_SET_MODE                   0x0010U

/* PLA_TCR0 / PLA_TCR1 */
#define TCR0_TX_EMPTY                   0x0800U
#define TCR0_AUTO_FIFO                  0x0080U
#define VERSION_MASK                    0x7CF0U
#define IFG_MASK                        (BIT(3) | BIT(9) | BIT(8))
#define IFG_144NS                       BIT(9)
#define IFG_96NS                        (BIT(9) | BIT(8))

/* PLA_MTPS */
#define MTPS_JUMBO                      (12 * 1024 / 64)
#define MTPS_DEFAULT                    (6 * 1024 / 64)

/* PLA_RSTTALLY */
#define TALLY_RESET                     0x0001U

/* PLA_CR */
#define CR_RST                          0x10U
#define CR_RE                           0x08U
#define CR_TE                           0x04U

/* PLA_CRWECR */
#define CRWECR_NORAML                   0x00U
#define CRWECR_CONFIG                   0xC0U

/* PLA_OOB_CTRL */
#define NOW_IS_OOB                      0x80U
#define TXFIFO_EMPTY                    0x20U
#define RXFIFO_EMPTY                    0x10U
#define LINK_LIST_READY                 0x02U
#define DIS_MCU_CLROOB                  0x01U
#define FIFO_EMPTY                      (TXFIFO_EMPTY | RXFIFO_EMPTY)

/* PLA_MISC_1 */
#define RXDY_GATED_EN                   0x0008U

/* PLA_SFF_STS_7 */
#define RE_INIT_LL                      0x8000U
#define MCU_BORW_EN                     0x4000U

/* PLA_CPCR */
#define FLOW_CTRL_EN                    BIT(0)
#define CPCR_RX_VLAN                    0x0040U

/* PLA_CFG_WOL */
#define MAGIC_EN                        0x0001U

/* PLA_CONFIG34 */
#define LINK_ON_WAKE_EN                 0x0010U
#define LINK_OFF_WAKE_EN                0x0008U

/* PLA_CONFIG5 */
#define BWF_EN                          0x0040U
#define MWF_EN                          0x0020U
#define UWF_EN                          0x0010U
#define LAN_WAKE_EN                     0x0002U

/* PLA_USB_CFG */
#define EN_XG_LIP                       BIT(1)
#define EN_G_LIP                        BIT(2)

/* PLA_PHY_PWR */
#define PFM_PWM_SWITCH                  0x0040U

/* PLA_MAC_PWR_CTRL2 / 3 / 4 */
#define MAC_CLK_SPDWN_EN                BIT(15)
#define EEE_SPDWN_RATIO_MASK            0x00FFU
#define PLA_MCU_SPDWN_EN                BIT(14)
#define TX10MIDLE_EN                    0x0100U
#define IDLE_SPDWN_EN                   BIT(6)
#define EEE_SPDWN_EN                    0x0001U

/* PLA_EEE_CR */
#define EEE_RX_EN                       0x0001U
#define EEE_TX_EN                       0x0002U

/* PLA_BOOT_CTRL */
#define AUTOLOAD_DONE                   0x0002U

/* PLA_SUSPEND_FLAG / PLA_INDICATE_FALG / PLA_EXTRA_STATUS */
#define LINK_CHG_EVENT                  BIT(0)
#define UPCOMING_RUNTIME_D3             BIT(0)
#define CUR_LINK_OK                     BIT(15)
#define LINK_CHANGE_FLAG                BIT(8)
#define POLL_LINK_CHG                   BIT(0)

/* PLA_GPHY_CTRL / PLA_POL_GPIO_CTRL */
#define GPHY_FLASH                      BIT(1)
#define DACK_DET_EN                     BIT(15)

/* USB registers bitfields */
#define LPM_U1U2_EN                     BIT(0)
#define BMU_RESET_EP_IN                 0x01U
#define BMU_RESET_EP_OUT                0x02U
#define ACT_ODMA                        BIT(1)
#define OWN_UPDATE                      BIT(0)
#define OWN_CLEAR                       BIT(1)
#define FC_PATCH_TASK                   BIT(1)
#define RX_AGGR_NUM_MASK                0x01FFU
#define BYPASS_MAC_RESET                BIT(5)
#define UPS_FORCE_PWR_DOWN              BIT(0)
#define EN_ALL_SPEED                    BIT(0)
#define GPHY_PATCH_DONE                 BIT(2)
#define BYPASS_FLASH                    BIT(5)
#define RG_PWRDN_EN                     BIT(8)
#define ALL_SPEED_OFF                   BIT(9)
#define AUTO_SPEEDUP                    BIT(3)
#define FLOW_CTRL_PATCH_2               BIT(8)
#define CTRL_TIMER_EN                   BIT(15)
#define CDC_ECM_EN                      BIT(3)
#define RX_AGG_DISABLE                  0x0010U
#define RX_ZERO_EN                      0x0080U
#define U2P3_ENABLE                     0x0001U
#define RX_DETECT8                      BIT(3)
#define PWR_EN                          0x0001U
#define PHASE2_EN                       0x0008U
#define UPS_EN                          BIT(4)
#define USP_PREWAKE                     BIT(5)
#define PCUT_STATUS                     0x0001U
#define OOBS_POLLING                    BIT(8)
#define MID_REVERSE                     BIT(5)

/* USB_UPS_FLAGS */
#define UPS_FLAGS_R_TUNE                BIT(0)
#define UPS_FLAGS_EN_10M_CKDIV          BIT(1)
#define UPS_FLAGS_250M_CKDIV            BIT(2)
#define UPS_FLAGS_EN_ALDPS              BIT(3)
#define UPS_FLAGS_CTAP_SHORT_DIS        BIT(4)
#define ups_flags_speed(x)              (((ULONG)(x)) << 16)
#define UPS_FLAGS_EN_EEE                BIT(20)
#define UPS_FLAGS_EN_EEE_CKDIV          BIT(22)
#define UPS_FLAGS_EEE_PLLOFF_100        BIT(23)
#define UPS_FLAGS_EEE_PLLOFF_GIGA       BIT(24)
#define UPS_FLAGS_EN_GREEN              BIT(26)
#define UPS_FLAGS_EN_FLOW_CTR           BIT(27)

/* OCP bitfields */
#define PHY_STAT_MASK                   0x0007U
#define PHY_STAT_EXT_INIT               2U
#define PHY_STAT_LAN_ON                 3U
#define PHY_STAT_PWRDN                  5U
#define INTR_SPEED_FORCE                BIT(3)
#define EEE_CLKDIV_EN                   0x8000U
#define EN_ALDPS                        0x0004U
#define CTAP_SHORT_EN                   0x0040U
#define EEE10_EN                        0x0010U
#define EN_EEE_1000                     BIT(13)
#define EN_EEE_100                      BIT(12)
#define EN_10M_CLKDIV                   BIT(11)
#define RTL_ADV2_5G_F_R                 BIT(5)
#define PATCH_READY                     BIT(6)
#define PATCH_REQUEST                   BIT(4)
#define GREEN_ETH_EN                    BIT(15)
#define sysclk_div_expo(x)              ((USHORT)(((x) < 5 ? (x) : 5) << 8))

/* PLA_PHYSTATUS bits */
#define PHYSTAT_2500BPS                 BIT(10)
#define PHYSTAT_1250BPS                 BIT(9)
#define PHYSTAT_500BPS                  BIT(8)
#define PHYSTAT_TX_FLOW                 BIT(6)
#define PHYSTAT_RX_FLOW                 BIT(5)
#define PHYSTAT_1000BPS                 0x0010U
#define PHYSTAT_100BPS                  0x0008U
#define PHYSTAT_10BPS                   0x0004U
#define PHYSTAT_LINK_STATUS             0x0002U
#define PHYSTAT_FULL_DUP                0x0001U

#define is_flow_control(s) (((s) & (PHYSTAT_TX_FLOW | PHYSTAT_RX_FLOW)) == (PHYSTAT_TX_FLOW | PHYSTAT_RX_FLOW))

/* Standard IEEE 802.3 MII / MDIO registers and bits (Linux uapi/linux/mii.h & mdio.h) */
#define MII_BMCR                        0x00U
#define MII_BMSR                        0x01U
#define MII_ADVERTISE                   0x04U
#define MII_CTRL1000                    0x09U

#define BMCR_SPEED10                    0x0000U
#define BMCR_SPEED1000                  0x0040U
#define BMCR_FULLDPLX                   0x0100U
#define BMCR_ANRESTART                  0x0200U
#define BMCR_PDOWN                      0x0800U
#define BMCR_ANENABLE                   0x1000U
#define BMCR_SPEED100                   0x2000U
#define BMCR_RESET                      0x8000U

#define BMSR_LSTATUS                    0x0004U

#define ADVERTISE_10HALF                0x0020U
#define ADVERTISE_10FULL                0x0040U
#define ADVERTISE_100HALF               0x0080U
#define ADVERTISE_100FULL               0x0100U
#define ADVERTISE_PAUSE_CAP             0x0400U
#define ADVERTISE_PAUSE_ASYM            0x0800U
#define ADVERTISE_1000HALF              0x0100U
#define ADVERTISE_1000FULL              0x0200U

#define MDIO_AN_10GBT_CTRL_ADV2_5G      0x0080U
#define MDIO_AN_10GBT_CTRL_ADV5G        0x0100U
#define MDIO_AN_10GBT_CTRL_ADV10G       0x1000U

#define MDIO_EEE_100TX                  0x0002U
#define MDIO_EEE_1000T                  0x0004U
#define MDIO_EEE_2_5GT                  0x0001U
#define MDIO_EEE_5GT                    0x0002U

/* Advertising bitmask (internal) */
#define RTL_ADVERTISED_10_HALF          BIT(0)
#define RTL_ADVERTISED_10_FULL          BIT(1)
#define RTL_ADVERTISED_100_HALF         BIT(2)
#define RTL_ADVERTISED_100_FULL         BIT(3)
#define RTL_ADVERTISED_1000_FULL        BIT(5)
#define RTL_ADVERTISED_2500_FULL        BIT(6)

/* TX / RX descriptor flags */
#define TX_FS                           BIT(31)
#define TX_LS                           BIT(30)
#define RX_LEN_MASK                     0x7FFFUL

#define ETH_ALEN                        6U
#define ETH_HLEN                        14U
#define VLAN_ETH_HLEN                   18U
#define ETH_ZLEN                        60U
#define ETH_FCS_LEN                     4U
#define ETH_DATA_LEN                    1500U
#define MTU_TO_SIZE(m)                  ((ULONG)(m) + VLAN_ETH_HLEN + ETH_FCS_LEN)

#endif
