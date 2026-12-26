/* Y115 local bench device. Preserve the example VID/PID for this one unit only. */
#ifdef SERIAL_TEXT
#error SERIAL_TEXT was unused. Set Y115_UNIT instead.
#endif
#ifndef Y115_UNIT
#define Y115_UNIT 2
#endif
#if Y115_UNIT < 1 || Y115_UNIT > 99
#error Invalid Y115 unit number
#endif
#define POWER_UNITS 250u
#define REPORT_LEN 16
#define HID_OFFSET 84
static const __code uint8_t dev_desc[] = {
    18,1,0,2,0xef,2,1,64, 0x86,0x1a,0x22,0x57,0,2,1,2,3,1
};
static const __code uint8_t report_desc[] = {
    0x06,0x31,0xff,0x09,0x74,0xa1,1,  /* vendor page FF31, application 74 */
    0x15,0,0x26,0xff,0,0x75,8,0x95,REPORT_LEN-1,
    0x85,1,0x09,1,0x81,2,              /* input #1 */
    0x85,2,0x09,2,0xb1,2,              /* snapshot feature #2. SET_REPORT stalls */
    0xc0
};
static const __code uint8_t config_desc[] = {
    9,2,100,0,3,1,0,0x80,POWER_UNITS,
    8,11,0,2,2,2,1,0,                   /* CDC IAD */
    9,4,0,0,1,2,2,1,0,
    5,0x24,0,0x10,1, 5,0x24,1,0,1, 4,0x24,2,2, 5,0x24,6,0,1,
    7,5,0x81,3,16,0,16,
    9,4,1,0,2,10,0,0,0,
    7,5,2,2,64,0,0, 7,5,0x82,2,64,0,0,
    9,4,2,0,1,3,0,0,0,                 /* independent vendor HID, no boot protocol */
    9,0x21,0x11,1,0,1,0x22,sizeof(report_desc),0,
    7,5,0x83,3,REPORT_LEN,0,10
};
static const __code uint8_t lang_desc[]={4,3,9,4};
static const __code uint8_t maker_desc[]={10,3,'Y',0,'1',0,'1',0,'5',0};
static const __code uint8_t product_desc[]={26,3,'U',0,'S',0,'B',0,'-',0,'S',0,'W',0,'-',0,'R',0,'E',0,'L',0,'A',0,'Y',0};
static const __code uint8_t serial_desc[]={22,3,'Y',0,'1',0,'1',0,'5',0,'-',0,'R',0,'1',0,'-',0,'0'+Y115_UNIT/10,0,'0'+Y115_UNIT%10,0};
