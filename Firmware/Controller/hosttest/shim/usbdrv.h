/* Host stand-in for V-USB's usbdrv.h: records what the firmware sends. */
#ifndef SHIM_USBDRV_H
#define SHIM_USBDRV_H
#include <stdint.h>
typedef unsigned char uchar;
typedef signed char schar;
typedef uchar usbMsgLen_t;
typedef const uint8_t *usbMsgPtr_t;
typedef union { uint16_t word; uchar bytes[2]; } usbWord_t;
typedef struct usbRequest {
    uchar bmRequestType, bRequest;
    usbWord_t wValue, wIndex, wLength;
} usbRequest_t;
extern usbMsgPtr_t usbMsgPtr;

#define USBRQ_TYPE_MASK        0x60
#define USBRQ_TYPE_CLASS       (1 << 5)
#define USBRQ_HID_GET_REPORT   0x01
#define USBRQ_HID_GET_IDLE     0x02
#define USBRQ_HID_GET_PROTOCOL 0x03
#define USBRQ_HID_SET_IDLE     0x0a
#define USBRQ_HID_SET_PROTOCOL 0x0b
#define USBATTR_SELFPOWER      0x40
#define USBDESCR_CONFIG        2
#define USBDESCR_INTERFACE     4
#define USBDESCR_ENDPOINT      5
#define USBDESCR_HID           0x21
#define USBDESCR_HID_REPORT    0x22
#define USB_CFG_INTR_POLL_INTERVAL 10
#define USB_CFG_EP3_NUMBER     3

extern int shim_ep1_ready, shim_ep3_ready, shim_connects, shim_disconnects;
void usbInit(void);
void usbPoll(void);
void usbDeviceDisconnect(void);
void usbDeviceConnect(void);
void usbSetInterrupt(uchar *data, uchar len);
void usbSetInterrupt3(uchar *data, uchar len);
#define usbInterruptIsReady()  (shim_ep1_ready)
#define usbInterruptIsReady3() (shim_ep3_ready)
#endif
