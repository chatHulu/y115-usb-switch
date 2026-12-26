/* Y115 production R1, CH552G. Local bench only. No ISP entry or config writes.
   EP0 64 B, EP1 notification, EP2 bidirectional CDC, EP3 HID input. */
#include <stdint.h>
#include <string.h>
#include "ch552_r1.h"
#include "descriptors.h"

SBIT(pin_en,  0x90, 4);
SBIT(pin_sel, 0x90, 6);
SBIT(pin_run, 0xb0, 2);
SBIT(pin_a1,  0x90, 7);
SBIT(pin_a2,  0xb0, 4);
#define WRITE_EN(x) (pin_en=!!(x))
#define WRITE_SEL(x) (pin_sel=!!(x))
#define READ_EN() ((uint8_t)(pin_en ? 1 : 0))
#define READ_SEL() ((uint8_t)(pin_sel ? 1 : 0))
#define RELEASE() do { P1_DIR_PU &= ~0x50; P1_MOD_OC &= ~0x50; } while (0)
#define DRIVE_LOW() do { pin_en=0; pin_sel=0; P1_DIR_PU |= 0x50; } while (0)

static __xdata __at(0x0000) uint8_t ep0[64];
static __xdata __at(0x0040) uint8_t ep1[64];
static __xdata __at(0x0080) uint8_t ep2[128];
static __xdata __at(0x0100) uint8_t ep3[64];
static volatile __xdata uint16_t ticks;
static volatile __xdata uint8_t configured, cut, rx_len, tx_wait, hid_wait, hid_idle;
static __xdata uint16_t now;
#define LINK_OK() (configured==1 && !cut && !(USB_MIS_ST & (bUMS_SUSPEND|bUMS_BUS_RESET)))
static uint8_t enable_if_linked(void) {
    uint8_t ok=0;
    EA=0;
    if (LINK_OK() && !UIF_BUS_RST && !UIF_SUSPEND && !pin_en) {
        pin_en=1;
        ok=1;
    }
    EA=1;
    return ok;
}
#include "switch.h"

#define CTRL_NONE 0
#define CTRL_ADDR 1
#define CTRL_LINE 2
#define CTRL_DESC 3
#define STALL (bUEP_R_TOG|bUEP_T_TOG|UEP_R_RES_STALL|UEP_T_RES_STALL)
#define EP_IN (bUEP_AUTO_TOG|UEP_R_RES_NAK|UEP_T_RES_NAK)
#define EP_RW (bUEP_AUTO_TOG|UEP_R_RES_ACK|UEP_T_RES_NAK)
#define SETUP ((PXUSB_SETUP_REQ)ep0)
static __xdata uint8_t action, address, pending;
static const __code uint8_t * __xdata desc;
static __xdata uint8_t coding[7]={0,0xc2,1,0,0,0,8}; /* nominal 115200 8N1 */

static void bus_cut(void) {
    pin_en=0;                      /* keep SEL unchanged until the main loop has waited */
    pin_a1=0; pin_a2=0;
    cut=1;
    rx_idle=rx_len=0;
    tx_wait=hid_wait=0;
    UEP2_T_LEN=UEP3_T_LEN=0;
    UEP2_CTRL=(UEP2_CTRL & (bUEP_R_TOG|bUEP_T_TOG))|EP_RW;
    UEP3_CTRL=(UEP3_CTRL & bUEP_T_TOG)|EP_IN;
}
static void configure(uint8_t cfg) {
    bus_cut();
    configured=cfg;
    UEP1_CTRL=UEP3_CTRL=EP_IN;
    UEP2_CTRL=EP_RW;
    hid_idle=0;
}
static uint8_t desc_packet(void) {
    uint8_t i, n = pending > 64 ? 64 : pending;
    for (i=0;i<n;++i) ep0[i]=*desc++;
    pending-=n;
    return n;
}
#define CHOOSE(a) do { desc=(a); n=sizeof(a); } while(0)
static uint8_t setup_request(void) {
    uint8_t i, n=0, req=SETUP->bRequest, typ=SETUP->bRequestType;
    uint8_t lo=SETUP->wValueL, hi=SETUP->wValueH, idx=SETUP->wIndexL;
    uint8_t want=SETUP->wLengthH ? 255 : SETUP->wLengthL;
    action=CTRL_NONE;
    if (USB_RX_LEN!=8) return 255;
    if (req==USB_GET_DESCRIPTOR && (typ==0x80 || typ==0x81)) {
        if (typ==0x81 && idx==2 && hi==0x22 && !lo) CHOOSE(report_desc);
        else if (typ==0x81 && idx==2 && hi==0x21 && !lo) { desc=config_desc+HID_OFFSET; n=9; }
        else if (typ!=0x80) return 255;
        else if (hi==1 && !lo) CHOOSE(dev_desc);
        else if (hi==2 && !lo) CHOOSE(config_desc);
        else if (hi==3) {
            if (lo==0) CHOOSE(lang_desc);
            else if (lo==1) CHOOSE(maker_desc);
            else if (lo==2) CHOOSE(product_desc);
            else if (lo==3) CHOOSE(serial_desc);
            else return 255;
        } else return 255;
        pending=n<want ? n : want;
        action=CTRL_DESC;
        return desc_packet();
    }
    if (SETUP->wIndexH) return 255;
    if (typ==0 && req==USB_SET_ADDRESS && !hi && lo<128 && !want) {
        address=lo; action=CTRL_ADDR;
    } else if (typ==0 && req==USB_SET_CONFIGURATION && !hi && lo<=1 && !want) {
        configure(lo);
    } else if (typ==0x80 && req==USB_GET_CONFIGURATION) {
        ep0[0]=configured; n=1;
    } else if (typ==0x81 && req==USB_GET_INTERFACE && idx<=2) {
        ep0[0]=0; n=1;
    } else if (typ==0x01 && req==USB_SET_INTERFACE && idx<=2 && !lo && !hi && !want) {
        /* Only alternate setting zero exists. */
    } else if (typ>=0x80 && typ<=0x82 && req==USB_GET_STATUS) {
        ep0[0]=ep0[1]=0; n=2;
        if (typ==0x82) {
            if (idx==0x81) ep0[0]=(UEP1_CTRL&MASK_UEP_T_RES)==UEP_T_RES_STALL;
            else if (idx==0x82) ep0[0]=(UEP2_CTRL&MASK_UEP_T_RES)==UEP_T_RES_STALL;
            else if (idx==0x83) ep0[0]=(UEP3_CTRL&MASK_UEP_T_RES)==UEP_T_RES_STALL;
            else if (idx==2) ep0[0]=(UEP2_CTRL&MASK_UEP_R_RES)==UEP_R_RES_STALL;
            else if (idx & 0x7f) return 255;
        }
    } else if (typ==2 && (req==USB_CLEAR_FEATURE || req==USB_SET_FEATURE) && !lo && !hi && !want) {
        i=(req==USB_SET_FEATURE) ? UEP_T_RES_STALL : UEP_T_RES_NAK;
        if (idx==0x81) UEP1_CTRL=bUEP_AUTO_TOG|UEP_R_RES_NAK|i;
        else if (idx==0x83) { UEP3_CTRL=bUEP_AUTO_TOG|UEP_R_RES_NAK|i; hid_wait=0; }
        else if (idx==0x82) { UEP2_CTRL=(UEP2_CTRL&~(bUEP_T_TOG|MASK_UEP_T_RES))|i; tx_wait=0; }
        else if (idx==2) {
            rx_len=0;
            UEP2_CTRL=(UEP2_CTRL&~(bUEP_R_TOG|MASK_UEP_R_RES))|
                ((req==USB_SET_FEATURE) ? UEP_R_RES_STALL : UEP_R_RES_ACK);
        } else return 255;
    } else if (idx==0 && typ==0xa1 && req==0x21) {
        for (i=0;i<7;++i) ep0[i]=coding[i];
        n=7;
    } else if (idx==0 && typ==0x21 && req==0x20 && want==7) {
        action=CTRL_LINE;
    } else if (idx==0 && typ==0x21 && req==0x22 && !want) {
        /* DTR/RTS have no connection to the relays, UART or bootloader. */
    } else if (idx==2 && typ==0xa1 && req==HID_GET_REPORT &&
               ((hi==1 && lo==1) || (hi==3 && lo==2))) {
        for (i=1;i<REPORT_LEN;++i) ep0[i]=snapshot[i];
        ep0[0]=lo; n=REPORT_LEN;
    } else if (idx==2 && typ==0x21 && req==HID_SET_IDLE && lo<=1 && !want) {
        hid_idle=hi;
    } else if (idx==2 && typ==0xa1 && req==HID_GET_IDLE && lo<=1) {
        ep0[0]=hid_idle; n=1;
    } else return 255;              /* includes SET_REPORT and vendor-specific requests */
    return n>want ? want : n;
}

void usb_isr(void) __interrupt(INT_NO_USB) {
    uint8_t i;
    if (UIF_BUS_RST) {
        USB_DEV_AD=0;
        configure(0);
        action=CTRL_NONE;
        UEP0_CTRL=UEP_R_RES_ACK|UEP_T_RES_NAK;
        UEP0_T_LEN=0;
        UIF_TRANSFER=0; UIF_SUSPEND=0; UIF_BUS_RST=0;
        return;
    }
    if (UIF_TRANSFER) {
        switch (USB_INT_ST&(MASK_UIS_TOKEN|MASK_UIS_ENDP)) {
        case UIS_TOKEN_SETUP:
            i=setup_request();
            if (i==255) { action=CTRL_NONE; UEP0_CTRL=STALL; }
            else {
                UEP0_T_LEN=i;
                UEP0_CTRL=bUEP_R_TOG|bUEP_T_TOG|UEP_R_RES_ACK|UEP_T_RES_ACK;
            }
            break;
        case UIS_TOKEN_IN:
            if (action==CTRL_DESC && pending) {
                UEP0_T_LEN=desc_packet();
                UEP0_CTRL^=bUEP_T_TOG;
            } else {
                if (action==CTRL_ADDR) USB_DEV_AD=address;
                action=CTRL_NONE;
                UEP0_T_LEN=0;
                UEP0_CTRL=UEP_R_RES_ACK|UEP_T_RES_NAK;
            }
            break;
        case UIS_TOKEN_OUT:
            if (action==CTRL_LINE && U_TOG_OK) {
                action=CTRL_NONE;
                if (USB_RX_LEN!=7) { UEP0_CTRL=STALL; break; }
                for (i=0;i<7;++i) coding[i]=ep0[i];
                UEP0_T_LEN=0;
                UEP0_CTRL=bUEP_T_TOG|UEP_R_RES_ACK|UEP_T_RES_ACK;
            } else UEP0_CTRL=UEP_R_RES_ACK|UEP_T_RES_NAK;
            break;
        case UIS_TOKEN_IN|1:
            UEP1_CTRL=(UEP1_CTRL&~MASK_UEP_T_RES)|UEP_T_RES_NAK;
            break;
        case UIS_TOKEN_OUT|2:
            if (U_TOG_OK && USB_RX_LEN && USB_RX_LEN<=64) {
                UEP2_CTRL=(UEP2_CTRL&~MASK_UEP_R_RES)|UEP_R_RES_NAK;
                rx_idle=(phase==IDLE && LINK_OK());
                rx_len=USB_RX_LEN;
            }
            break;
        case UIS_TOKEN_IN|2:
            UEP2_CTRL=(UEP2_CTRL&~MASK_UEP_T_RES)|UEP_T_RES_NAK;
            tx_wait=0;
            break;
        case UIS_TOKEN_IN|3:
            UEP3_CTRL=(UEP3_CTRL&~MASK_UEP_T_RES)|UEP_T_RES_NAK;
            hid_wait=0;
            break;
        }
        UIF_TRANSFER=0;
    }
    if (UIF_SUSPEND) {
        if (USB_MIS_ST&bUMS_SUSPEND) bus_cut();
        UIF_SUSPEND=0;
    }
}

static __xdata uint8_t rx_at, sent, zlp, published, published_aux, force_report;
static __xdata uint16_t last_hid, last_run;
static void io_tick(void) {
    uint8_t i, n;
    if (cut) {
        aux_reset();
        stop_switch(WHY_LINK);
        EA=0;
        rx_at=sent=zlp=tx_len=line_len=bad_line=0;
        force_report=1;
        cut=0;
        EA=1;
    }
    tick_switch();
    aux_tick();
    if (!LINK_OK()) return;
    if (!tx_len && !tx_wait && rx_len) {
        while (rx_at<rx_len && !tx_len && !cut) receive_byte(ep2[rx_at++]);
        EA=0;
        if (!cut && rx_at==rx_len) {
            rx_at=rx_len=0;
            UEP2_CTRL=(UEP2_CTRL&~MASK_UEP_R_RES)|UEP_R_RES_ACK;
        }
        EA=1;
    }
    if (!tx_wait && tx_len && (UEP2_CTRL&MASK_UEP_T_RES)==UEP_T_RES_NAK) {
        n=tx_len-sent;
        if (n>64) n=64;
        for (i=0;i<n;++i) ep2[64+i]=tx[sent++];
        zlp=(n==64 && sent==tx_len);
        if (sent==tx_len && !zlp) sent=tx_len=0;
        EA=0;
        if (!cut) {
            UEP2_T_LEN=n;
            tx_wait=1;
            UEP2_CTRL=(UEP2_CTRL&~MASK_UEP_T_RES)|UEP_T_RES_ACK;
        }
        EA=1;
    }
    if (force_report || snapshot[12]!=aux_bits() || snapshot[11]!=seq || snapshot[10]!=1 ||
        (phase==FAULT && (snapshot[7]!=READ_EN() || snapshot[8]!=READ_SEL()))) {
        EA=0;
        publish();
        EA=1;
    }
    if (!hid_wait && (UEP3_CTRL&MASK_UEP_T_RES)==UEP_T_RES_NAK &&
        (force_report || published_aux!=snapshot[12] || published!=seq || (hid_idle && (uint16_t)(now-last_hid)>=(uint16_t)hid_idle*4))) {
        for (i=0;i<REPORT_LEN;++i) ep3[i]=snapshot[i];
        EA=0;
        if (!cut) {
            published_aux=snapshot[12]; published=seq; last_hid=now; force_report=0;
            UEP3_T_LEN=REPORT_LEN;
            hid_wait=1;
            UEP3_CTRL=(UEP3_CTRL&~MASK_UEP_T_RES)|UEP_T_RES_ACK;
        }
        EA=1;
    }
}
#ifndef Y115_TEST
void timer0_isr(void) __interrupt(INT_NO_TMR0) {
    TL0=0x30; TH0=0xf8;             /* 24 MHz, divide by 12, 2000 clocks */
    ++ticks;
}
void main(void) {
    EA=0;
    RELEASE();                       /* high-Z before touching EN or SEL latches */
    P1_DIR_PU&=~0x80; P3_DIR_PU&=~0x14;
    P1_MOD_OC&=~0x80; P3_MOD_OC&=~0x14;
    pin_a1=0; pin_a2=0; pin_run=1;
    P1_DIR_PU|=0x80; P3_DIR_PU|=0x14;
    SAFE_MOD=0x55; SAFE_MOD=0xaa; CLOCK_CFG=(CLOCK_CFG&~MASK_SYS_CK_SEL)|6; SAFE_MOD=0;
    T2MOD&=~bT0_CLK;
    TMOD=(TMOD&0xf0)|1;
    TL0=0x30; TH0=0xf8; TF0=0;
    ET0=1; TR0=1;
    EA=1;
    while (ticks<8) { WDOG_COUNT=0; }
    EA=0;
    now=ticks;
    start_switch();
    USB_CTRL=0;
    UDEV_CTRL=bUD_PD_DIS;
    USB_DEV_AD=0;
    UEP0_DMA=0; UEP1_DMA=0x0040; UEP2_DMA=0x0080; UEP3_DMA=0x0100;
    UEP4_1_MOD=bUEP1_TX_EN;
    UEP2_3_MOD=bUEP2_RX_EN|bUEP2_TX_EN|bUEP3_TX_EN;
    UEP0_T_LEN=UEP1_T_LEN=0;
    UEP0_CTRL=UEP_R_RES_ACK|UEP_T_RES_NAK;
    configure(0);
    publish();
    USB_INT_FG=0x1f;
    USB_INT_EN=bUIE_TRANSFER|bUIE_BUS_RST|bUIE_SUSPEND;
    IE_USB=1;
    USB_CTRL=bUC_DEV_PU_EN|bUC_INT_BUSY|bUC_DMA_EN;
    UDEV_CTRL=bUD_PD_DIS|bUD_PORT_EN;
    SAFE_MOD=0x55; SAFE_MOD=0xaa; GLOBAL_CFG|=bWDOG_EN; SAFE_MOD=0;
    WDOG_COUNT=0;
    EA=1;
    for (;;) {
        EA=0; now=ticks; EA=1;
        io_tick();
        if ((uint16_t)(now-last_run)>=500) { last_run=now; pin_run=!pin_run; }
        WDOG_COUNT=0;
    }
}
#endif
