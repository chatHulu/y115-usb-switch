/* Common C for the MCU and host tests. Drive pins only in the main loop.
   The caller supplies physical pin reads, writes and release, plus a link check.
   No measurement of CC, VBUS or contact position is available on R1. */
#define FW "usbsw-fw 0.4.0-y115"
#define M_OFF 0
#define M_CHG 1
#define M_DATA 2
#define IDLE 0
#define BREAKING 1
#define PARKING 2
#define SELECTING 3
#define MAKING 4
#define LIVE 5
#define FAULT 6
#define OPEN_MS 1000u
#define RELAY_MS 100u
#define WHY_BOOT 0
#define WHY_OFF 1
#define WHY_LINK 3
#define WHY_PIN 4
#define WHY_NV 5

#include "route_store.h"

static volatile __xdata uint8_t phase;
static __xdata uint8_t target, drive_sel, seq, reason, line_idle;
static volatile __xdata uint8_t rx_idle;
static __xdata uint16_t phase_time;
static __xdata uint8_t tx[184], tx_len, line_len, bad_line;
static __xdata char line[112];
static volatile __xdata uint8_t snapshot[REPORT_LEN];

static uint8_t observed(void) {
    if (!READ_EN()) return M_OFF;
    return READ_SEL() ? M_DATA : M_CHG;
}
static uint8_t busy(void) { return phase >= BREAKING && phase <= MAKING; }
static void enter(uint8_t value) {
    phase = value;
    phase_time = now;
    ++seq;
}
static void isolation_fault(void) {
    /* External drives can override the board. Release, latch, require power cycle. */
    restore_pending=0;
    RELEASE();
    target = M_OFF;
    reason = WHY_PIN;
    enter(FAULT);
}
static void nv_fault(void) {
    WRITE_EN(0);
    restore_pending=0;
    nv_error=1;
    target=M_OFF;
    reason=WHY_NV;
    enter(FAULT);
}
static void start_switch(void) {
    target = M_OFF;
    reason = WHY_BOOT;
    seq = drive_sel = 0;
    if (READ_EN() || READ_SEL()) { isolation_fault(); return; }
    DRIVE_LOW();
    load_route();
    if (nv_error) { nv_fault(); return; }
    enter(BREAKING);
}
static void stop_switch(uint8_t why) {
    if (phase == FAULT || phase == IDLE || phase == BREAKING || phase == PARKING) return;
    WRITE_EN(0);                       /* K2 and K3 open first. Preserve old K1. */
    target = M_OFF;
    reason = why;
    enter(BREAKING);
}
static uint8_t pins_ok(void) {
    return READ_EN() == (phase == LIVE || phase == MAKING) && READ_SEL() == drive_sel;
}
static void select_route(uint8_t m) {
    drive_sel=(m==M_DATA);
    WRITE_SEL(drive_sel);
    target=m;
    enter(SELECTING);
}
static void tick_switch(void) {
    uint16_t elapsed;
    if (phase == FAULT) return;
    if (!LINK_OK()) stop_switch(WHY_LINK);
    elapsed = (uint16_t)(now - phase_time);
    if (!pins_ok()) { isolation_fault(); return; }
    if (phase == BREAKING && elapsed >= OPEN_MS) {
        WRITE_SEL(0);
        drive_sel = 0;
        enter(PARKING);
    } else if (phase == PARKING && elapsed >= RELAY_MS) {
        enter(IDLE);
    } else if (phase == SELECTING && elapsed >= RELAY_MS) {
        /* Entered only from isolated IDLE after a command or one cold start. */
        if (!enable_if_linked()) { stop_switch(WHY_LINK); return; }
        enter(MAKING);
    } else if (phase == MAKING && elapsed >= RELAY_MS) {
        if (!store_route(target)) { nv_fault(); return; }
        if (!LINK_OK()) { stop_switch(WHY_LINK); return; }
        enter(LIVE);
    }
    if (restore_pending && phase==IDLE && LINK_OK()) {
        restore_pending=0;
        select_route(saved);
    }
}
static void emit(const char *s) {
    while (*s && tx_len < sizeof(tx)) tx[tx_len++] = (uint8_t)*s++;
}
static void digit(uint8_t d) { if (tx_len < sizeof(tx)) tx[tx_len++] = '0'+d; }
static void decimal(uint8_t d) {
    if (d >= 100) digit(d/100);
    if (d >= 10) digit((d/10)%10);
    digit(d%10);
}
static void mode_name(uint8_t m) {
    if (m == M_DATA) emit("DATA");
    else if (m == M_CHG) emit("CHG");
    else emit("OFF");
}
static void status(void) {
    emit("OK STATUS mode="); mode_name(observed());
    emit(reason == WHY_PIN ? " ctl=MANUAL target=" : " ctl=MCU target="); mode_name(target);
    emit(" busy="); digit(busy());
    emit(" en="); digit(READ_EN());
    emit(" sel="); digit(READ_SEL());
    emit(" aux1="); digit(pin_a1?1:0);
    emit(" aux2="); digit(pin_a2?1:0);
    emit(" pulse_left=0 host_wd=0 conflict="); digit(phase==FAULT);
    emit(" usb_cfg="); digit(LINK_OK());
    emit(" phase="); digit(phase);
    emit(" seq="); decimal(seq);
    emit(" reason="); digit(reason);
    emit(" saved=");
    if (nv_error) emit("ERR"); else mode_name(saved);
}
static uint8_t aux_bits(void);
static void publish(void) {
    uint8_t i, check = 0;
    /* The caller excludes setup interrupts during publication. Byte 0 is replaced
       with 2 by GET_REPORT(Feature). The checksum does not include the ID. */
    snapshot[0]=1; snapshot[1]='Y'; snapshot[2]='1'; snapshot[3]=2;
    snapshot[4]=observed(); snapshot[5]=target; snapshot[6]=phase;
    snapshot[7]=READ_EN(); snapshot[8]=READ_SEL(); snapshot[9]=(phase==FAULT);
    snapshot[10]=LINK_OK(); snapshot[11]=seq; snapshot[12]=aux_bits();
    snapshot[13]=reason; snapshot[14]=POWER_UNITS;
    for (i=1; i<15; ++i) check ^= snapshot[i];
    snapshot[15]=check;
}
static uint8_t equals(const char *s) {
    uint8_t i=0;
    while (s[i] && s[i]==line[i]) ++i;
    return line[i]==0 && s[i]==0;
}
static uint8_t challenge(void) {
    uint8_t i;
    if (line_len!=17 || memcmp(line,"SELFTEST ",9)!=0) return 0;
    for (i=9; i<17; ++i)
        if (!(line[i]>='0' && line[i]<='9') && !(line[i]>='A' && line[i]<='F')) return 0;
    return 1;
}
#include "aux.h"
static void command(void) {
    uint8_t m;
    if (equals("HELP") || equals("HALF") || equals("Half") || equals("half") || equals("help")) emit(AUX_HELP);
    else if (line_len>=3 && !strncmp(line,"AUX",3)) aux_command();
    else if (equals("STATUS")) status();
    else if (equals("PING")) emit("OK PONG");
    else if (equals("VER")) emit("OK " FW);
    else if (equals("CAPS")) emit("OK CAPS proto=2 cdc=rw hid=ro off_required=1 lease_ms=0 ma=500 sense=0 restore=1 aux=2 stages=16");
    else if (challenge()) {
        if (phase!=IDLE || target!=M_OFF || !pins_ok() || !LINK_OK() ||
            sizeof(config_desc)!=100 || config_desc[8]!=250 || config_desc[HID_OFFSET+7]!=sizeof(report_desc))
            emit("ERR NOT_READY");
        else { emit("OK SELFTEST "); emit(line+9); }
    } else if (equals("OFF")) {
        if (phase==FAULT) { emit("ERR FAULT"); return; }
        restore_pending=0;
        stop_switch(WHY_OFF);
        if (!store_route(M_OFF)) { nv_fault(); emit("ERR SAVE"); return; }
        emit("OK OFF target=OFF");
    } else if (equals("KEEP")) {
        if (phase!=LIVE || !LINK_OK() || !pins_ok()) { emit("ERR NOT_LIVE"); return; }
        /* Compatibility only. No lease and no flash writes. */
        emit("OK KEEP");
    } else if (equals("DATA") || equals("CHG")) {
        if (phase==FAULT) { emit("ERR FAULT"); return; }
        if (busy()) { emit("ERR BUSY"); return; }
        if (phase!=IDLE || target!=M_OFF) { emit("ERR OFF_REQUIRED"); return; }
        /* A blocked host may read its previous reply late. Never apply a make
           queued before OFF finished, even if processed much later. */
        if (!line_idle || !rx_idle) { emit("ERR STALE"); return; }
        if (!LINK_OK() || READ_EN() || READ_SEL()) { emit("ERR NOT_READY"); return; }
        m=line[0]=='D' ? M_DATA : M_CHG;
        select_route(m);
        emit("OK "); mode_name(m); emit(" target="); mode_name(m);
    } else emit("ERR UNKNOWN");
}
/* Consume one byte at a time. Invalid records are discarded through the terminator.
   Do not append another reply before sending this one. */
static void receive_byte(uint8_t c) {
    if (c=='\r' || c=='\n') {
        if (bad_line || line_len) {
            line[line_len]=0;
            if (bad_line) emit("ERR FRAME"); else command();
            emit("\r\n");
            bad_line=line_len=0;
        }
    } else if (c<32 || c>126 || line_len>=sizeof(line)-1) bad_line=1;
    else if (!bad_line) {
        if (!line_len) line_idle=rx_idle;
        if (!rx_idle) line_idle=0;
        line[line_len++]=(char)c;
    }
}
