#ifndef CH552_R1_H
#define CH552_R1_H
/* Peripheral map used by the Y115 firmware only. Numeric addresses are for
   CH552G. Consecutive-byte DMA pointers use SDCC's little-endian SFR16.
   Host stand-ins do not model electrical levels or register side effects. */
#ifdef Y115_TEST
# define __code
# define __xdata
# define __at(x)
# define __interrupt(x)
# define SBIT(n,a,b) uint8_t n
# define REG8(n,a) uint8_t n
# define DMA(n,a) uint16_t n
#else
# include <compiler.h>
# define REG8(n,a) SFR(n,a)
# define DMA(n,a) SFR16(n,a)
#endif

/* Reset, oscillator and watchdog */
REG8(PCON,0x87);
REG8(SAFE_MOD,0xa1);
REG8(GLOBAL_CFG,0xb1);
REG8(CLOCK_CFG,0xb9);
REG8(WDOG_COUNT,0xff);
#define bWDOG_EN 1
#define bDATA_WE 4
#define MASK_SYS_CK_SEL 7
#define MASK_RST_FLAG 0x30
#define RST_FLAG_POR 0x10
#define RST_FLAG_WDOG 0x20

/* Flash data path */
REG8(ROM_ADDR_L,0x84);
REG8(ROM_ADDR_H,0x85);
REG8(ROM_CTRL,0x86);
REG8(ROM_DATA_L,0x8e);
#define DATA_FLASH_ADDR 0xc000
#define ROM_STATUS ROM_CTRL
#define ROM_CMD_READ 0x8e
#define ROM_CMD_WRITE 0x9a
#define bROM_ADDR_OK 0x40
#define bROM_CMD_ERR 2

/* GPIO and timer */
REG8(P1_MOD_OC,0x92);
REG8(P1_DIR_PU,0x93);
REG8(P3_MOD_OC,0x96);
REG8(P3_DIR_PU,0x97);
REG8(TMOD,0x89);
REG8(TL0,0x8a);
REG8(TH0,0x8c);
REG8(T2MOD,0xc9);
SBIT(ET0,0xa8,1);
SBIT(EA,0xa8,7);
SBIT(TF0,0x88,5);
SBIT(TR0,0x88,4);
#define bT0_CLK 0x10
#define INT_NO_TMR0 1
#define INT_NO_USB 8

/* USB device */
REG8(USB_CTRL,0xe2);
REG8(USB_DEV_AD,0xe3);
REG8(UDEV_CTRL,0xd1);
REG8(USB_INT_EN,0xe1);
REG8(USB_INT_FG,0xd8);
REG8(USB_INT_ST,0xd9);
REG8(USB_MIS_ST,0xda);
REG8(USB_RX_LEN,0xdb);
SBIT(IE_USB,0xe8,2);
SBIT(UIF_BUS_RST,0xd8,0);
SBIT(UIF_TRANSFER,0xd8,1);
SBIT(UIF_SUSPEND,0xd8,2);
SBIT(U_TOG_OK,0xd8,6);
#define bUD_PD_DIS 128
#define bUD_PORT_EN 1
#define bUC_DEV_PU_EN 32
#define bUC_INT_BUSY 8
#define bUC_DMA_EN 1
#define bUIE_SUSPEND 4
#define bUIE_TRANSFER 2
#define bUIE_BUS_RST 1
#define bUMS_BUS_RESET 8
#define bUMS_SUSPEND 4
#define MASK_UIS_TOKEN 0x30
#define MASK_UIS_ENDP 15
#define UIS_TOKEN_SETUP 0x30
#define UIS_TOKEN_IN 0x20
#define UIS_TOKEN_OUT 0

/* Endpoints 0..3 */
REG8(UEP4_1_MOD,0xea);
REG8(UEP2_3_MOD,0xeb);
DMA(UEP0_DMA,0xec);
DMA(UEP1_DMA,0xee);
DMA(UEP2_DMA,0xe4);
DMA(UEP3_DMA,0xe6);
REG8(UEP0_CTRL,0xdc);
REG8(UEP1_CTRL,0xd2);
REG8(UEP2_CTRL,0xd4);
REG8(UEP3_CTRL,0xd6);
REG8(UEP0_T_LEN,0xdd);
REG8(UEP1_T_LEN,0xd3);
REG8(UEP2_T_LEN,0xd5);
REG8(UEP3_T_LEN,0xd7);
#define bUEP1_TX_EN 0x40
#define bUEP2_RX_EN 8
#define bUEP2_TX_EN 4
#define bUEP3_TX_EN 0x40
#define bUEP_R_TOG 0x80
#define bUEP_T_TOG 0x40
#define bUEP_AUTO_TOG 0x10
#define MASK_UEP_R_RES 12
#define MASK_UEP_T_RES 3
#define UEP_R_RES_ACK 0
#define UEP_R_RES_NAK 8
#define UEP_R_RES_STALL 12
#define UEP_T_RES_ACK 0
#define UEP_T_RES_NAK 2
#define UEP_T_RES_STALL 3

/* USB setup is eight bytes, fields in transfer order. */
typedef struct {
    uint8_t bRequestType, bRequest, wValueL, wValueH;
    uint8_t wIndexL, wIndexH, wLengthL, wLengthH;
} R1Setup;
typedef R1Setup __xdata *PXUSB_SETUP_REQ;
#define USB_GET_STATUS 0
#define USB_CLEAR_FEATURE 1
#define USB_SET_FEATURE 3
#define USB_SET_ADDRESS 5
#define USB_GET_DESCRIPTOR 6
#define USB_GET_CONFIGURATION 8
#define USB_SET_CONFIGURATION 9
#define USB_GET_INTERFACE 10
#define USB_SET_INTERFACE 11
#define HID_GET_REPORT 1
#define HID_GET_IDLE 2
#define HID_SET_REPORT 9
#define HID_SET_IDLE 10
#endif
