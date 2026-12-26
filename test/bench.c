/* Exercise the actual firmware parser, entry points, reports and state machine.
   Hardware registers are byte-valued stand-ins. No USB attached to this simulator. */
#define Y115_TEST
#include "../main.c"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static unsigned checks;
#define test(x) do { ++checks; if (!(x)) { fprintf(stderr,"failure at %d: %s\n",__LINE__,#x); abort(); } } while(0)

static void step(uint16_t elapsed) {
    now+=elapsed;
    io_tick();
}
static void boot(uint16_t time) {
    memset(mock_flash,0xff,sizeof(mock_flash)); writes=fail_at=0; PCON=RST_FLAG_POR;
    pin_en=pin_sel=USB_MIS_ST=0;
    now=time;
    start_switch();
    configure(1);
    step(0);
    test(phase==BREAKING && !pin_en);
    step(1000);
    test(phase==PARKING && !pin_en);
    step(100);
    test(phase==IDLE && !pin_en && !pin_sel);
}
static void usb(uint8_t token, uint8_t n) {
    U_TOG_OK=UIF_TRANSFER=1; USB_RX_LEN=n; USB_INT_ST=token; usb_isr();
}
static void setup(uint8_t type, uint8_t r, uint16_t value, uint8_t idx, uint8_t want) {
    uint8_t s[8]={type,r,value&255,value>>8,idx,0,want,0};
    memcpy(ep0,s,8); usb(UIS_TOKEN_SETUP,8);
}
static void report(void) {
    uint8_t i,check=0;
    setup(0xa1,HID_GET_REPORT,0x0302,2,16);
    test(UEP0_T_LEN==16 && ep0[0]==2 && ep0[3]==2 && ep0[14]==250);
    test(ep0[4]==observed() && ep0[5]==target && ep0[6]==phase && ep0[7]==pin_en && ep0[8]==pin_sel);
    for (i=1;i<16;++i) check^=ep0[i];
    test(check==0 && ep0[11]==seq && ep0[12]==aux_bits());
}
static char reply[200];
static char *exchange(const char *c) {
    size_t n=0;
    test(!tx_wait);
    while (strlen(c)>=64) {
        memcpy(ep2,c,64); c+=64;
        usb(UIS_TOKEN_OUT|2,64); step(0);
    }
    strcpy((char*)ep2,c);
    ep2[strlen(c)]='\n';
    usb(UIS_TOKEN_OUT|2,(uint8_t)strlen(c)+1);
    step(0);
    while (tx_wait) {
        test(UEP2_T_LEN<=64 && n+UEP2_T_LEN<sizeof(reply));
        memcpy(reply+n,ep2+64,UEP2_T_LEN); n+=UEP2_T_LEN;
        usb(UIS_TOKEN_IN|2,0); step(0);
    }
    test(n>=2 && reply[n-1]=='\n' && reply[n-2]=='\r');
    reply[n-2]=0;
    return reply;
}
static void expect(const char *c,const char *r) {
    char *s=exchange(c);
    if (strcmp(s,r)) {fprintf(stderr,"command %s returned %s, wanted %s\n",c,s,r); abort();}
    ++checks;
}
static void descriptors(void) {
    uint8_t i;
    char expected[11];
    test(snprintf(expected, sizeof expected, "Y115-R1-%02d", Y115_UNIT)==10);
    setup(0x80,6,0x0303,0,255);
    test(UEP0_T_LEN==22 && ep0[0]==22 && ep0[1]==3);
    for (i=0;i<10;i++) test(ep0[2+2*i]==expected[i] && ep0[3+2*i]==0);
    setup(0x80,6,0x0200,0,9); test(UEP0_T_LEN==9 && ep0[4]==3 && ep0[8]==250);
    setup(0x80,6,0x0200,0,255);
    test(UEP0_T_LEN==64 && !memcmp(ep0,config_desc,64));
    usb(UIS_TOKEN_IN,0); test(UEP0_T_LEN==36 && !memcmp(ep0,config_desc+64,36));
    for (i=0;i<sizeof(config_desc);i+=config_desc[i]) test(config_desc[i]>=2);
    test(i==config_desc[2] && config_desc[HID_OFFSET+1]==0x21);
    setup(0x81,6,0x2200,2,128);
    test(UEP0_T_LEN==sizeof(report_desc) && !memcmp(ep0,report_desc,sizeof(report_desc)));
    setup(0x81,6,0x2100,2,9); test(UEP0_T_LEN==9 && ep0[1]==0x21);
    setup(0x21,HID_SET_REPORT,0x0302,2,16); test(UEP0_CTRL==STALL && !pin_en);
    setup(0x21,0x20,0,0,7); test(action==CTRL_LINE);
    usb(UIS_TOKEN_OUT,7);
    setup(0xa1,0x21,0,0,7); test(UEP0_T_LEN==7);
    setup(0x21,0x20,0,0,8); test(UEP0_CTRL==STALL && !pin_en);
    report();
}
static void cycle(int data) {
    uint8_t s;
    const char *op=data?"DATA":"CHG", *other=data?"CHG":"DATA";
    expect(op,data?"OK DATA target=DATA":"OK CHG target=CHG");
    test(!pin_en && pin_sel==data && phase==SELECTING);
    step(99); expect(other,"ERR BUSY"); test(!pin_en);
    step(1); test(pin_en && pin_sel==data && phase==MAKING);
    step(100); test(phase==LIVE); report();
    s=seq; expect(other,"ERR OFF_REQUIRED"); expect(op,"ERR OFF_REQUIRED");
    expect("SELFTEST 01234567","ERR NOT_READY");
    test(phase==LIVE && seq==s && pin_sel==data);
    expect("OFF","OK OFF target=OFF"); report();
    test(phase==BREAKING && !pin_en && pin_sel==data);
    s=seq;
    for (int j=0;j<10;++j) {
        step(99); expect(other,"ERR BUSY"); expect("OFF","OK OFF target=OFF");
        test(phase==BREAKING && seq==s && !pin_en && pin_sel==data);
    }
    step(10); test(phase==PARKING && !pin_sel && !pin_en);
    step(99); expect(other,"ERR BUSY"); step(1);
    test(phase==IDLE && !pin_en && !pin_sel); report();
}
static void begin_data(void) {
    expect("DATA","OK DATA target=DATA"); step(100); step(100); test(phase==LIVE);
}
static void reboot(void) {
    pin_en=pin_sel=USB_MIS_ST=configured=0;
    now=0;
    start_switch(); configure(0); step(0);
}
static void persistence(void) {
    unsigned n,j;
    for (int m=M_CHG;m<=M_DATA;m++) {
        boot(0); test(!writes && saved==M_OFF);
        exchange(m==M_CHG ? "CHG" : "DATA");
        step(100); step(100);
        test(saved==m && phase==LIVE && writes==4);
        n=writes;
        for(j=0;j<16;j++) {step(60000); test(phase==LIVE && observed()==m);}
        reboot(); test(restore_pending && !pin_en);
        step(1100); step(100); test(!pin_en);  /* no USB configuration */
        configure(1); step(0); test(phase==SELECTING && !pin_en);
        step(99); test(!pin_en); step(1); step(100);
        test(phase==LIVE && observed()==m && writes==n); report();
        expect("KEEP","OK KEEP"); exchange("STATUS"); step(15000);
        test(phase==LIVE && writes==n && saved==m);
        reboot(); configure(1); step(0); expect("OFF","OK OFF target=OFF");
        step(1000); step(100); test(saved==M_OFF && !pin_en && !restore_pending);
        n=writes; expect("OFF","OK OFF target=OFF"); test(n==writes);
        reboot(); configure(1); step(1000); step(100); test(phase==IDLE && !pin_en && saved==M_OFF);
    }
    boot(0); begin_data(); mock_flash[slot+2]^=1;
    reboot(); test(!pin_en && nv_error && phase==FAULT);
    for(j=1;j<=4;j++) {
        boot(0); fail_at=j;
        expect("CHG","OK CHG target=CHG"); step(100); step(100);
        test(phase==FAULT && !pin_en && reason==WHY_NV);
        reboot(); test(!restore_pending && saved==M_OFF);
    }
    for(j=2;j<=5;j++) {
        boot(0); begin_data(); fail_at=writes+j;
        expect("OFF","ERR SAVE"); test(phase==FAULT && !pin_en);
        reboot(); test(!restore_pending && saved==M_OFF);
    }
    boot(0);
    for(j=0;j<130;j++) {
        int m=(j%2) ? M_OFF : ((j%4)?M_CHG:M_DATA);
        test(store_route(m)); load_route();
        test(saved==m && slot==4*(j%32) && !nv_error);
    }
    boot(0); begin_data(); PCON=RST_FLAG_WDOG; reboot();
    test(!restore_pending && !pin_en);
}
#include "actions.h"
/* Characterize hazards on the original R1. A successful regression here
   documents a limitation and is never proof of physical isolation. */
static void off_limitations(void) {
    boot(0); begin_data(); fail_at=writes+1;
    expect("OFF","ERR SAVE");
    test(phase==FAULT && !pin_en);
    expect("OFF","ERR FAULT");
    reboot();
    test(restore_pending && saved==M_DATA);
    step(1000); step(100); configure(1); step(0); step(100); step(100);
    test(phase==LIVE && pin_en && pin_sel);
    puts("LIMIT: first write failed; old DATA can return after cold boot");

    boot(0); begin_data(); exchange("AUX1 ON"); test(pin_a1);
    exchange("AUX ALL OFF"); test(!pin_a1 && pin_en && phase==LIVE);
    exchange("AUX2 ON"); exchange("OFF"); step(1000); step(100);
    expect("SELFTEST A81CD342","OK SELFTEST A81CD342");
    test(!pin_en && pin_a2);
    exchange("AUX ALL OFF"); exchange("AUX1 SEQ 20 50 20"); step(20);
    test(!pin_a1 && !pin_a2 && channels[0].count==3);
    step(50); test(pin_a1);
    exchange("AUX ALL OFF");
}
int main(void) {
    off_limitations();
    aux_suite();
    persistence();
    boot(0); descriptors();
    expect("PING","OK PONG"); expect("VER","OK " FW);
    expect("SELFTEST 12AB34CD","OK SELFTEST 12AB34CD");
    expect("SELFTEST ABCD","ERR UNKNOWN");
    expect("000000000000000000000000000000DATA","ERR UNKNOWN");
    expect("DATA \r","ERR UNKNOWN"); expect("BOOT","ERR UNKNOWN");
    test(!pin_en);
    puts(exchange("CAPS")); puts(exchange("STATUS"));
    cycle(1); cycle(0); boot(64300); cycle(1);
    boot(0); expect("DATA","OK DATA target=DATA"); step(99);
    expect("OFF","OK OFF target=OFF"); step(55); test(!pin_en && pin_sel);
    step(945); step(100); test(phase==IDLE);
    begin_data(); step(4899); expect("PING","OK PONG"); exchange("STATUS"); step(1);
    test(pin_en && pin_sel && saved==M_DATA && phase==LIVE);
    boot(0); begin_data(); step(4000); expect("KEEP","OK KEEP"); step(4999);
    test(phase==LIVE); step(1); test(phase==LIVE && saved==M_DATA);
    boot(0); begin_data(); step(1700);
    UIF_BUS_RST=1; usb_isr(); test(!pin_en && pin_sel); step(0);
    step(999); test(phase==BREAKING && pin_sel && reason==WHY_LINK);
    configure(1); step(1); step(100); test(phase==IDLE && !pin_en && !pin_sel);
    begin_data(); USB_MIS_ST=bUMS_SUSPEND; UIF_SUSPEND=1; usb_isr(); step(0);
    test(!pin_en && pin_sel && phase==BREAKING); USB_MIS_ST=0; step(1000); step(100);
    test(phase==IDLE && !pin_en); report();
    boot(0); begin_data(); pin_en=0; step(1);
    test(phase==FAULT && !(P1_DIR_PU&0x50)); expect("OFF","ERR FAULT"); expect("DATA","ERR FAULT");
    pin_sel=1; start_switch(); test(phase==FAULT && !pin_en && pin_sel);
    /* Queue a second command behind an unread reply. It must not wait out the break. */
    boot(0); begin_data(); expect("OFF","OK OFF target=OFF");
    memcpy(ep2,"PING\nCHG\n",9); usb(UIS_TOKEN_OUT|2,9); step(0);
    test(tx_wait && rx_len && !rx_idle);
    step(1000); step(100); test(phase==IDLE);
    usb(UIS_TOKEN_IN|2,0); step(0);
    test(phase==IDLE && !pin_en && !memcmp(ep2+64,"ERR STALE",9));
    /* Split commands across USB packets, including a partial record across reset. */
    boot(0);
    memcpy(ep2,"DA",2); usb(UIS_TOKEN_OUT|2,2); step(0);
    expect("TA","OK DATA target=DATA");
    boot(0); memcpy(ep2,"DA",2); usb(UIS_TOKEN_OUT|2,2); step(0);
    configure(1); step(0); expect("TA","ERR UNKNOWN"); test(!pin_en);
    boot(0); expect("CHG","OK CHG target=CHG"); configure(0); step(101);
    test(!pin_en && phase==BREAKING);
    printf("PASS %u checks (native host simulation, no physical pins or contacts)\n",checks);
    return 0;
}
