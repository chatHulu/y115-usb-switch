/* CH552DS1 sections 6.2, 6.5. Data Flash only. A slot is four bytes.
   Retire the old tag before publishing the new one. With no committed
   record the board starts OFF. Read back each byte. No periodic writes. */
#define SLOT_TAG 0xa5
#define SLOT_NONE 0xff
static __xdata uint8_t saved, slot, restore_pending, nv_error;

#ifdef Y115_TEST
static uint8_t mock_flash[128];
static unsigned writes, fail_at;
static uint8_t df_read(uint8_t i) { return mock_flash[i]; }
static uint8_t df_write(uint8_t i, uint8_t v) {
    if (++writes == fail_at) return 0;
    mock_flash[i] = v;
    return 1;
}
#else
static uint8_t df_read(uint8_t i) {
    ROM_ADDR_H = DATA_FLASH_ADDR >> 8;
    ROM_ADDR_L = i << 1;
    ROM_CTRL = ROM_CMD_READ;
    if (ROM_STATUS & bROM_CMD_ERR) nv_error = 1;
    return ROM_DATA_L;
}
static uint8_t df_write(uint8_t i, uint8_t v) {
    uint8_t status_byte;
    if (i >= 128) return 0;
    /* Only called by the main loop, with interrupts enabled. No code WE. */
    EA=0;
    SAFE_MOD=0x55; SAFE_MOD=0xaa; GLOBAL_CFG|=bDATA_WE; SAFE_MOD=0;
    ROM_ADDR_H=DATA_FLASH_ADDR >> 8;
    ROM_ADDR_L=i << 1;
    ROM_DATA_L=v;
    ROM_CTRL=ROM_CMD_WRITE;
    status_byte=ROM_STATUS;
    SAFE_MOD=0x55; SAFE_MOD=0xaa; GLOBAL_CFG&=~bDATA_WE; SAFE_MOD=0;
    EA=1;
    if ((status_byte & (bROM_ADDR_OK|bROM_CMD_ERR)) != bROM_ADDR_OK) return 0;
    return df_read(i)==v && !nv_error;
}
#endif

static uint8_t code_for(uint8_t m) {
    return m==M_CHG ? 0x69 : (m==M_DATA ? 0x96 : 0x3c);
}
static void load_route(void) {
    uint8_t i, value, mode;
    slot=SLOT_NONE;
    saved=M_OFF;
    nv_error=restore_pending=0;
    for (i=0; i<128; i+=4) {
        if (df_read(i)!=SLOT_TAG) continue;
        value=df_read(i+1);
        mode=value==0x69 ? M_CHG : (value==0x96 ? M_DATA : M_OFF);
        if (slot!=SLOT_NONE || value!=code_for(mode) ||
            df_read(i+2)!=(uint8_t)(value^0xff) ||
            df_read(i+3)!=(uint8_t)(value^i^0x53)) {
            nv_error=1;
            break;
        }
        slot=i;
        saved=mode;
    }
    if (nv_error) saved=M_OFF;
    else if (saved!=M_OFF && (PCON & MASK_RST_FLAG)!=RST_FLAG_WDOG)
        restore_pending=1;
}
static uint8_t store_route(uint8_t mode) {
    uint8_t i, value;
    if (nv_error || mode>M_DATA) return 0;
    if (saved==mode) return 1;
    i=0;
    if (slot!=SLOT_NONE) {
        if (!df_write(slot,0)) return 0;
        i=(slot+4)&0x7f;
        slot=SLOT_NONE;
        saved=M_OFF;
    }
    value=code_for(mode);
    if (!df_write(i+1,value) ||
        !df_write(i+2,(uint8_t)(value^0xff)) ||
        !df_write(i+3,(uint8_t)(value^i^0x53)) ||
        !df_write(i,SLOT_TAG)) return 0;
    slot=i;
    saved=mode;
    return 1;
}
