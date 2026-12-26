static void aux_suite(void) {
    const char *bad[]={"AUX1 PULSE 0","AUX1 PULSE 9","AUX1 PULSE 60001",
        "AUX1 PULSE 65536","AUX1 SEQ 20 30 0","AUX1 SEQ 20 30 ",
        "AUX1 SEQ 10 -10","AUX1 PULSE 10 20","AUX1 SEQ 100 00",
        "AUX1 SEQ 10 10 10 10 10 10 10 10 10 10 10 10 10 10 10 10 10",
        "AUX1 SEQ 10  10","AUX1 SEQ 30 9999999999999","AUX3 ON","AUX2 STOP"};
    char longline[140];
    boot(0); memset(channels,0,sizeof channels);
    test(strlen(AUX_HELP)+2<sizeof(tx));
    expect("HELP",AUX_HELP);expect("HALF",AUX_HELP); expect("Half",AUX_HELP);
    for (unsigned i=0;i<sizeof bad/sizeof bad[0];i++) {
        expect(bad[i],"ERR ARG");test(!pin_a1 && !pin_a2 && !writes);
    }
    memset(longline,'0',sizeof longline);
    memcpy(longline,"AUX1 SEQ 20 ",12);longline[139]=0;
    expect(longline,"ERR FRAME"); test(!pin_a1);
    expect("AUX1 SEQ 150 150 150","OK AUX1 on=1 job=1 step=1 total=3 left_ms=150");
    expect("AUX2 PULSE 3000","OK AUX2 on=1 job=1 step=1 total=1 left_ms=3000");
    test(aux_bits()==143); report(); step(149);test(pin_a1 && pin_a2);
    step(1);test(!pin_a1 && pin_a2 && aux_bits()==142);report();
    expect("AUX1 ON","ERR BUSY");expect("AUX1 PULSE 99","ERR BUSY");
    step(149);test(!pin_a1);
    step(1);test(pin_a1 && pin_a2);
    step(150);test(!pin_a1 && pin_a2 && !channels[0].count);
    expect("AUX2 STATUS","OK AUX2 on=1 job=1 step=1 total=1 left_ms=2550");
    step(2550);test(!pin_a2 && !writes);
    expect("AUX1 ON","OK AUX1 on=1 job=2 step=0 total=0 left_ms=0");
    expect("AUX1 SEQ 100","ERR BUSY");
    step(60000);step(60000);test(pin_a1);
    begin_data(); test(pin_a1 && saved==M_DATA);
    unsigned w=writes;
    exchange("AUX2 SEQ 3000 500 150 200 150");
    step(3000);test(!pin_a2);step(500);test(pin_a2);step(150);test(!pin_a2);
    step(200);test(pin_a2);step(150);test(!pin_a2 && !channels[1].count);
    test(writes==w && saved==M_DATA && pin_en && pin_sel && pin_a1);
    expect("OFF","OK OFF target=OFF");test(pin_a1 && !pin_en);
    exchange("AUX2 SEQ 10 10 10");step(10);exchange("AUX2 OFF");
    step(10);test(!pin_a2 && pin_a1);
    expect("AUX ALL OFF","OK AUX ALL OFF");test(!pin_a1 && !pin_a2);
    boot(64430);
    exchange("AUX2 SEQ 60000 60000 60000 60000 60000 60000 60000 60000 60000 60000 60000 60000 60000 60000 60000 60000");
    for (int i=0;i<16;i++) {
        step(59999); test(pin_a2==!(i&1) && channels[1].index==i);
        step(1);
    }
    test(!channels[1].count && !pin_a2 && !writes);
    /* Keep USB IN stalled. Timed releases must still happen. */
    memcpy(ep2,"AUX1 PULSE 50\n",14);usb(UIS_TOKEN_OUT|2,14);step(0);
    test(pin_a1 && tx_wait);step(50);test(!pin_a1 && tx_wait);
    usb(UIS_TOKEN_IN|2,0);step(0);
    boot(0); begin_data(); exchange("AUX2 ON");exchange("AUX1 SEQ 100 100 100");
    UIF_BUS_RST=1;usb_isr(); test(!pin_a1 && !pin_a2);step(0);
    configure(1);step(500);test(!channels[0].count && !pin_a1 && !pin_a2);
    reboot();step(1100);step(100);configure(1);step(0);step(100);step(100);
    test(pin_en && pin_sel && saved==M_DATA && !pin_a1 && !pin_a2);
    exchange("AUX2 ON");USB_MIS_ST=bUMS_SUSPEND;UIF_SUSPEND=1;usb_isr();step(0);
    test(!pin_a2 && !channels[1].on);
    boot(0);exchange("AUX2 ON");pin_en=1;step(1);test(phase==FAULT && !pin_a2);
    expect("AUX2 ON","ERR NOT_READY");
    /* SAVE faults and cancellation in a gap must not replay any edges. */
    boot(0);exchange("AUX1 ON");fail_at=1;
    exchange("CHG"); step(100);step(100);
    test(phase==FAULT && nv_error && !pin_a1 && !pin_a2);
    boot(0); exchange("AUX1 SEQ 30 30 30");step(30);
    uint16_t prev=channels[0].job;
    expect("AUX ALL OFF","OK AUX ALL OFF");
    step(30);test(!pin_a1 && channels[0].job!=prev);
    boot(0);w=writes;
    for(unsigned i=0;i<1000;i++){
        exchange("AUX1 SEQ 200 300 2000");exchange("AUX2 SEQ 150 150 150");
        step(150);test(pin_a1&&!pin_a2);step(50);test(!pin_a1&&!pin_a2);
        step(100);test(!pin_a1&&pin_a2);step(150);test(!pin_a1&&!pin_a2);
        step(50);test(pin_a1&&!pin_a2);step(2000);test(aux_bits()==128);
    }
    test(writes==w);
    puts("PASS 1000 paired AUX sequences, no storage writes. Timings are simulated.");
}
