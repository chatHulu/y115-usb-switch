/* Y115 R1 K4 / K5. Each channel has one live job. No Data Flash writes.
 * Odd-numbered stages close NO, even stages release it. End released.
 * Only the foreground can assert an output. USB ISR can always drop both. */
#define AUX_STEPS 16
#define AUX_HELP "OK HELP VER CAPS PING STATUS SELFTEST <8HEX> | OFF then DATA/CHG | AUX1/AUX2 ON|OFF|STATUS|PULSE 200|SEQ 150 150 150 (ON/OFF,10-60000ms x1-16,end OFF) | AUX ALL OFF | HELP/HALF"
typedef struct {
    uint16_t ms[AUX_STEPS], start, job;
    uint8_t count, index, on;
} Aux;
static __xdata Aux channels[2];
static __xdata uint16_t staging[AUX_STEPS];

static void aux_clear(Aux __xdata *a) {
    a->on=a->count=a->index=0;
}
static void aux_reset(void) {
    if (channels[0].count || channels[0].on) ++channels[0].job;
    if (channels[1].count || channels[1].on) ++channels[1].job;
    pin_a1=0;
    pin_a2=0;
    aux_clear(&channels[0]);
    aux_clear(&channels[1]);
}
static uint8_t aux_bits(void) {
    return 0x80 | (pin_a1?1:0) | (pin_a2?2:0) |
        (channels[0].count?4:0) | (channels[1].count?8:0);
}
static uint8_t aux_write(uint8_t ch, uint8_t on) {
    uint8_t ok=1;
    EA=0;
    if (on && (!LINK_OK() || UIF_BUS_RST || UIF_SUSPEND || phase==FAULT)) {
        ok=0;
        on=0;
    }
    if (ch) pin_a2=!!on; else pin_a1=!!on;
#ifndef Y115_TEST
    /* Time an edge at the GPIO write, not before parsing a long CDC frame. */
    now=ticks;
#endif
    EA=1;
    channels[ch].start=now;
    channels[ch].on=on;
    return ok;
}
static void aux_tick(void) {
    uint8_t ch;
    Aux __xdata *a;
    if (!LINK_OK() || phase==FAULT) {
        aux_reset();
        return;
    }
    for (ch=0;ch<2;ch++) {
        a=&channels[ch];
        if (!a->count || (uint16_t)(now-a->start)<a->ms[a->index]) continue;
        /* Do not compress an overdue release gap into a burst of edges. */
        if (++a->index>=a->count) {
            aux_write(ch,0);
            aux_clear(a);
        } else {
            if (!aux_write(ch,!(a->index&1))) {
                ++a->job; /* aborted, never report successful completion */
                aux_clear(a);
            }
        }
    }
}
static void number16(uint16_t x) {
    uint16_t div=10000;
    uint8_t started=0;
    while (div) {
        if (x>=div || started || div==1) {
            digit((uint8_t)(x/div));
            x%=div;
            started=1;
        }
        div/=10;
    }
}
static uint8_t durations(uint8_t pos) {
    uint8_t count=0;
    uint16_t v;
    while (pos<line_len && count<AUX_STEPS) {
        v=0;
        if (line[pos]=='0') return 0;
        while (pos<line_len && line[pos]>='0' && line[pos]<='9') {
            if (v>6000) return 0;
            v=v*10+(line[pos++]-'0');
        }
        if (v<10 || v>60000) return 0;
        staging[count++]=v;
        if (pos==line_len) return count;
        if (line[pos++]!=' ') return 0;
    }
    return 0;
}
static void aux_state(uint8_t ch) {
    Aux __xdata *a=&channels[ch];
    uint16_t elapsed, left=0;
    if (a->count) {
        elapsed=(uint16_t)(now-a->start);
        if (elapsed<a->ms[a->index]) left=a->ms[a->index]-elapsed;
    }
    emit("OK AUX"); digit(ch+1);
    emit(" on="); digit(ch ? (pin_a2?1:0) : (pin_a1?1:0));
    emit(" job="); number16(a->job);
    emit(" step="); decimal(a->count?a->index+1:0);
    emit(" total="); decimal(a->count);
    emit(" left_ms="); number16(left);
}
static void aux_command(void) {
    uint8_t ch,i,n=0;
    Aux __xdata *a;
    if (equals("AUX ALL OFF")) {
        aux_reset();
        emit("OK AUX ALL OFF");
        return;
    }
    if (line_len<7 || line[4]!=' ' || (line[3]!='1' && line[3]!='2')) {
        emit("ERR ARG"); return;
    }
    ch=line[3]-'1';
    a=&channels[ch];
    if (!strcmp(line+5,"STATUS")) { aux_state(ch); return; }
    if (!strcmp(line+5,"OFF")) {
        aux_write(ch,0); aux_clear(a);
    } else {
        if (!strncmp(line+5,"PULSE ",6)) {
            n=durations(11);
            if (n!=1) { emit("ERR ARG"); return; }
        } else if (!strncmp(line+5,"SEQ ",4)) {
            n=durations(9);
            if (!n) { emit("ERR ARG"); return; }
        } else if (strcmp(line+5,"ON")) { emit("ERR ARG"); return; }
        if (a->count || (n && a->on)) { emit("ERR BUSY"); return; }
        for (i=0;i<n;i++) a->ms[i]=staging[i];
        if (!aux_write(ch,1)) { aux_clear(a); emit("ERR NOT_READY"); return; }
        a->count=n; a->index=0;
    }
    ++a->job;
    aux_state(ch);
}
