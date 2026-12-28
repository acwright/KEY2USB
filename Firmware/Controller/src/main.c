/* =============================================================================
 *  KEY2USB - ATmega328/328P controller firmware
 * =============================================================================
 *  Reads C64/C128 key events from the 74LS273 latch (raised by the RDY flag),
 *  translates keyID -> USB HID usage, and reports them over USB using V-USB
 *  (low-speed USB 1.1, software stack).
 *
 *  Two host modes, chosen by a key held while the computer is switched on and
 *  kept in the ATmega's EEPROM until changed:
 *
 *    V  VICE (the default). A HID boot keyboard, byte for byte what v1.3.0
 *       presented; the joystick ports arrive as keypad keys.
 *    M  MiSTer (experimental). The MiSTer C64 core's key layout (keymapMister
 *       in keymap.h), and both joystick ports as USB game controllers.
 *
 *  The two firmware halves share only the event byte; see src/protocol.h.
 */

#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <avr/eeprom.h>
#include <string.h>
#include <avr/wdt.h>
#include <util/delay.h>

#include "usbdrv.h"
#include "protocol.h"
#include "keymap.h"

/* --------------------------------------------------------------------------
 *  Host mode
 *
 *  Hold V or M while switching the computer on. The cartridge sends SYNC as
 *  it starts, then reports keys already held on its first scan, so the mode
 *  key is the first make event shortly after the first SYNC. Only that window
 *  counts - and only within SELECT_WAIT_TICKS of the ATmega's own power-up -
 *  so the later once-a-second SYNCs can never turn typing into a mode change.
 *  The ATmega is powered from the expansion port, so it powers up with the
 *  computer; the reset button does not restart it.
 *
 *  The mode key itself never reaches the host. Choosing the mode already in
 *  use changes nothing; choosing the other one rewrites EEPROM and makes the
 *  device leave and rejoin the USB bus with the new descriptors.
 * -------------------------------------------------------------------------- */
#define KEY_SELECT_VICE    31      /* V (matrix col 3, row 7) */
#define KEY_SELECT_MISTER  36      /* M (matrix col 4, row 4) */

#define EE_MODE            ((uint8_t *)0)
#define EE_MISTER          'M'     /* anything else, e.g. erased 0xFF = VICE */
#define EE_VICE            'V'

#define SELECT_WAIT_TICKS  2500    /* 10 s: first SYNC must come before this */
#define SELECT_WINDOW_TICKS  50    /* 200 ms after it for the held key       */

enum { SEL_WAIT_SYNC, SEL_WINDOW, SEL_DONE };
#define NO_KEY             0xFF

static uint8_t mister;             /* 1 = MiSTer mode, 0 = VICE mode          */
static uint8_t selState = SEL_WAIT_SYNC;
static uint8_t selStart;           /* tick at which the window opened         */
static uint8_t swallowKey = NO_KEY;/* mode key still held: hide its events    */
static uint8_t pendingMode;        /* 0 = none, else 1 + requested mister     */

/* --------------------------------------------------------------------------
 *  HID report descriptors
 * -------------------------------------------------------------------------- */

/* VICE mode: standard 8-byte boot keyboard [modifiers][reserved][keys x6].
 * Unchanged from v1.3.0. */
PROGMEM const char hidReportVice[] = {
    0x05, 0x01,        /* Usage Page (Generic Desktop)          */
    0x09, 0x06,        /* Usage (Keyboard)                      */
    0xA1, 0x01,        /* Collection (Application)              */
    0x05, 0x07,        /*   Usage Page (Keyboard/Keypad)        */
    0x19, 0xE0,        /*   Usage Minimum (LeftControl)         */
    0x29, 0xE7,        /*   Usage Maximum (RightGUI)            */
    0x15, 0x00,        /*   Logical Minimum (0)                 */
    0x25, 0x01,        /*   Logical Maximum (1)                 */
    0x75, 0x01,        /*   Report Size (1)                     */
    0x95, 0x08,        /*   Report Count (8)                    */
    0x81, 0x02,        /*   Input (Data,Var,Abs) - modifier byte*/
    0x95, 0x01,        /*   Report Count (1)                    */
    0x75, 0x08,        /*   Report Size (8)                     */
    0x81, 0x01,        /*   Input (Const) - reserved byte       */
    0x95, 0x06,        /*   Report Count (6)                    */
    0x75, 0x08,        /*   Report Size (8)                     */
    0x15, 0x00,        /*   Logical Minimum (0)                 */
    0x25, 0x65,        /*   Logical Maximum (101)               */
    0x05, 0x07,        /*   Usage Page (Keyboard/Keypad)        */
    0x19, 0x00,        /*   Usage Minimum (0)                   */
    0x29, 0x65,        /*   Usage Maximum (101)                 */
    0x81, 0x00,        /*   Input (Data,Array) - 6 key slots    */
    0xC0               /* End Collection                        */
};

/* MiSTer mode.
 *
 * Why this shape. MiSTer runs Linux, whose generic HID driver makes one input
 * device per top-level collection TYPE, so two joysticks in one collection
 * type would merge into a single device. MiSTer itself (Main_MiSTer
 * input.cpp, mergedevs()) then merges input devices that share a USB
 * interface into one player, and keys controller mappings by VID:PID - so the
 * two sticks must sit in different interfaces and must report identically.
 * V-USB offers only two interrupt-in endpoints, hence:
 *
 *   interface 0 (EP1): keyboard (report ID 1) + port-1 joystick (report ID 2)
 *   interface 1 (EP3): port-2 joystick (no report ID)
 *
 * The keyboard report drops the boot layout's reserved byte, so that report
 * ID + modifiers + 6 keys still fits a low-speed 8-byte packet. Interface 0
 * is therefore not a boot keyboard (BIOS-style hosts would not read it).
 *
 * A joystick: X and Y at -127/0/+127, one button, padding. */
#define JOYSTICK_COLLECTION_BODY                                          \
    0x09, 0x01,        /*   Usage (Pointer)                     */       \
    0xA1, 0x00,        /*   Collection (Physical)               */       \
    0x09, 0x30,        /*     Usage (X)                         */       \
    0x09, 0x31,        /*     Usage (Y)                         */       \
    0x15, 0x81,        /*     Logical Minimum (-127)            */       \
    0x25, 0x7F,        /*     Logical Maximum (127)             */       \
    0x75, 0x08,        /*     Report Size (8)                   */       \
    0x95, 0x02,        /*     Report Count (2)                  */       \
    0x81, 0x02,        /*     Input (Data,Var,Abs)              */       \
    0xC0,              /*   End Collection                      */       \
    0x05, 0x09,        /*   Usage Page (Button)                 */       \
    0x19, 0x01,        /*   Usage Minimum (1)                   */       \
    0x29, 0x01,        /*   Usage Maximum (1)                   */       \
    0x15, 0x00,        /*   Logical Minimum (0)                 */       \
    0x25, 0x01,        /*   Logical Maximum (1)                 */       \
    0x75, 0x01,        /*   Report Size (1)                     */       \
    0x95, 0x01,        /*   Report Count (1)                    */       \
    0x81, 0x02,        /*   Input (Data,Var,Abs) - fire         */       \
    0x75, 0x07,        /*   Report Size (7)                     */       \
    0x95, 0x01,        /*   Report Count (1)                    */       \
    0x81, 0x03         /*   Input (Const) - padding             */

#define RID_KEYBOARD  1
#define RID_JOY1      2

PROGMEM const char hidReportMister0[] = {
    0x05, 0x01,        /* Usage Page (Generic Desktop)          */
    0x09, 0x06,        /* Usage (Keyboard)                      */
    0xA1, 0x01,        /* Collection (Application)              */
    0x85, RID_KEYBOARD,/*   Report ID (1)                       */
    0x05, 0x07,        /*   Usage Page (Keyboard/Keypad)        */
    0x19, 0xE0,        /*   Usage Minimum (LeftControl)         */
    0x29, 0xE7,        /*   Usage Maximum (RightGUI)            */
    0x15, 0x00,        /*   Logical Minimum (0)                 */
    0x25, 0x01,        /*   Logical Maximum (1)                 */
    0x75, 0x01,        /*   Report Size (1)                     */
    0x95, 0x08,        /*   Report Count (8)                    */
    0x81, 0x02,        /*   Input (Data,Var,Abs) - modifier byte*/
    0x95, 0x06,        /*   Report Count (6)                    */
    0x75, 0x08,        /*   Report Size (8)                     */
    0x15, 0x00,        /*   Logical Minimum (0)                 */
    0x25, 0x65,        /*   Logical Maximum (101)               */
    0x05, 0x07,        /*   Usage Page (Keyboard/Keypad)        */
    0x19, 0x00,        /*   Usage Minimum (0)                   */
    0x29, 0x65,        /*   Usage Maximum (101)                 */
    0x81, 0x00,        /*   Input (Data,Array) - 6 key slots    */
    0xC0,              /* End Collection                        */

    0x05, 0x01,        /* Usage Page (Generic Desktop)          */
    0x09, 0x04,        /* Usage (Joystick)                      */
    0xA1, 0x01,        /* Collection (Application)              */
    0x85, RID_JOY1,    /*   Report ID (2)                       */
    JOYSTICK_COLLECTION_BODY,
    0xC0               /* End Collection                        */
};

PROGMEM const char hidReportMister1[] = {
    0x05, 0x01,        /* Usage Page (Generic Desktop)          */
    0x09, 0x04,        /* Usage (Joystick)                      */
    0xA1, 0x01,        /* Collection (Application)              */
    JOYSTICK_COLLECTION_BODY,
    0xC0               /* End Collection                        */
};

/* --------------------------------------------------------------------------
 *  Configuration descriptors (with the HID descriptors inline)
 * -------------------------------------------------------------------------- */
#define CFG_ATTRIBUTES   ((1 << 7) | USBATTR_SELFPOWER)  /* powered by the C64 */

#define HID_DESCRIPTOR(report)                                            \
    9, USBDESCR_HID, 0x01, 0x01, 0x00, 0x01, USBDESCR_HID_REPORT,         \
    (sizeof(report) & 0xFF), (sizeof(report) >> 8)

#define INTR_ENDPOINT(addr)                                               \
    7, USBDESCR_ENDPOINT, (char)(addr), 0x03, 8, 0, USB_CFG_INTR_POLL_INTERVAL

/* VICE mode: identical to the descriptor V-USB built for v1.3.0. */
PROGMEM const char cfgVice[] = {
    9, USBDESCR_CONFIG, 34, 0, 1, 1, 0, CFG_ATTRIBUTES, 0,
    9, USBDESCR_INTERFACE, 0, 0, 1, 0x03, 0x01, 0x01, 0,  /* HID, boot kbd */
    HID_DESCRIPTOR(hidReportVice),
    INTR_ENDPOINT(0x81),
};
#define CFG_VICE_HID      18       /* offset of the HID descriptor */

PROGMEM const char cfgMister[] = {
    9, USBDESCR_CONFIG, 59, 0, 2, 1, 0, CFG_ATTRIBUTES, 0,
    9, USBDESCR_INTERFACE, 0, 0, 1, 0x03, 0x00, 0x00, 0,  /* HID, no boot */
    HID_DESCRIPTOR(hidReportMister0),
    INTR_ENDPOINT(0x81),
    9, USBDESCR_INTERFACE, 1, 0, 1, 0x03, 0x00, 0x00, 0,
    HID_DESCRIPTOR(hidReportMister1),
    INTR_ENDPOINT(0x80 | USB_CFG_EP3_NUMBER),
};
#define CFG_MISTER_HID0   18
#define CFG_MISTER_HID1   43

_Static_assert(sizeof(cfgVice) == 34, "VICE configuration length");
_Static_assert(sizeof(cfgMister) == 59, "MiSTer configuration length");

usbMsgLen_t usbFunctionDescriptor(struct usbRequest *rq)
{
    uint8_t iface = rq->wIndex.bytes[0];
    const char *p;
    uint8_t len;

    switch (rq->wValue.bytes[1]) {
    case USBDESCR_CONFIG:
        p   = mister ? cfgMister : cfgVice;
        len = mister ? sizeof(cfgMister) : sizeof(cfgVice);
        break;
    case USBDESCR_HID:
        p   = !mister ? cfgVice + CFG_VICE_HID
            : iface   ? cfgMister + CFG_MISTER_HID1 : cfgMister + CFG_MISTER_HID0;
        len = 9;
        break;
    case USBDESCR_HID_REPORT:
        if (!mister)    { p = hidReportVice;    len = sizeof(hidReportVice); }
        else if (iface) { p = hidReportMister1; len = sizeof(hidReportMister1); }
        else            { p = hidReportMister0; len = sizeof(hidReportMister0); }
        break;
    default:
        return 0;
    }
    usbMsgPtr = (usbMsgPtr_t)p;
    return len;
}

/* --------------------------------------------------------------------------
 *  Key state and report
 * -------------------------------------------------------------------------- */
static uint8_t txBuffer[8];        /* interrupt reports (V-USB copies it)     */
static uint8_t ctrlBuffer[8];      /* GET_REPORT replies (read out later)     */
static uint8_t modifiers;          /* current modifier bitmap                 */
static uint8_t keys[6];            /* currently-held non-modifier HID usages  */
static uint8_t reportSends;        /* times the keyboard state still goes out */

static uint8_t idleRate;           /* HID idle rate, in 4 ms units (0 = off)  */
static uint8_t protocol = 1;       /* HID protocol: 0 = boot, 1 = report      */

static uint8_t c128;               /* 1 = the C128 bank sent SYNC128          */
static uint8_t crsrSent[2];        /* C128: usage sent for CRSR L/R, U/D      */
static uint8_t tapUsage;           /* C128: latch tap waiting to be released  */

#define MOD_SHIFTS 0x22            /* LShift (bit 1) | RShift (bit 5)         */

/* MiSTer mode joysticks: [0] = port 2, [1] = port 1. Closed-contact bits in
 * cartridge order (JOY*_UP + n). */
#define JOY_UP     0x01
#define JOY_DOWN   0x02
#define JOY_LEFT   0x04
#define JOY_RIGHT  0x08
#define JOY_FIRE   0x10
static uint8_t joy[2];
static uint8_t joySends[2];

/* Port-1 phantom keys. A closed port-1 contact grounds matrix row 0-4 (up,
 * down, left, right, fire), so the cartridge sees all 8 keys of that row (11
 * in the C128 bank) go down. They are not passed on: an emulated C64 grounds
 * the same row itself when it gets the stick, and real keys held on top of
 * that would also pull its port-2 lines low.
 * Bitmaps per row, bit = column (keyID / 8). */
#define PORT1_ROWS        5
#define PORT1_KEYS        88       /* matrix 0..63 + C128 extended 64..87    */
#define ROW_SETTLE_TICKS  25       /* 100 ms without an event from the row   */
static uint16_t rowDown[PORT1_ROWS];   /* down, as the cartridge reports it  */
static uint16_t rowSent[PORT1_ROWS];   /* passed on as pressed               */
static uint16_t rowFresh[PORT1_ROWS];  /* ...only since the row last settled */
static uint8_t  rowTick[PORT1_ROWS];   /* tick of the row's last event       */
static uint8_t  rowBusy;               /* bit per row: not settled yet       */
static uint8_t  rowGrounded;           /* bit per row: port-1 contact closed */

/* V-USB marks an interrupt report as sent the moment it transmits it, without
 * waiting for the host's ACK (see asmcommon.inc). A report the host failed to
 * receive is simply gone. A host that sets an idle rate gets the state again
 * soon anyway (macOS asks for it every 24 ms), but with idle rate 0 nothing
 * would repeat it - a lost "all released" report leaves a key held on the
 * host. So every state change goes out twice, one poll apart; hosts ignore an
 * identical repeat. */
#define REPORT_SENDS 2

static void keyDown(uint8_t usage)
{
    uint8_t i;
    if (usage >= 0xE0 && usage <= 0xE7) {         /* modifier */
        modifiers |= (uint8_t)(1 << (usage - 0xE0));
        return;
    }
    for (i = 0; i < 6; i++)                        /* already held? */
        if (keys[i] == usage) return;
    for (i = 0; i < 6; i++)                        /* find a free slot */
        if (keys[i] == 0) { keys[i] = usage; return; }
    /* all slots full: drop (n-key rollover limit) */
}

static void keyUp(uint8_t usage)
{
    uint8_t i;
    if (usage >= 0xE0 && usage <= 0xE7) {
        modifiers &= (uint8_t)~(1 << (usage - 0xE0));
        return;
    }
    for (i = 0; i < 6; i++)
        if (keys[i] == usage) { keys[i] = 0; return; }
}

/* SYNC: release every key. Returns 1 if anything was still held. */
static uint8_t releaseAll(void)
{
    uint8_t i, held = modifiers;
    modifiers = 0;
    for (i = 0; i < 6; i++) {
        held |= keys[i];
        keys[i] = 0;
    }
    tapUsage = 0;
    for (i = 0; i < PORT1_ROWS; i++)
        rowDown[i] = rowSent[i] = rowFresh[i] = 0;
    rowBusy = rowGrounded = 0;
    return held != 0;
}

/* Search a {keyID, usage} override table in flash. */
static uint8_t findOverride(const uint8_t (*table)[2], uint8_t n,
                            uint8_t keyID, uint8_t *usage)
{
    uint8_t i;
    for (i = 0; i < n; i++)
        if (pgm_read_byte(&table[i][0]) == keyID) {
            *usage = pgm_read_byte(&table[i][1]);
            return 1;
        }
    return 0;
}

#define COUNT(t) ((uint8_t)(sizeof(t) / sizeof((t)[0])))

/* keyID -> HID usage for the current machine and host. */
static uint8_t lookup(uint8_t keyID)
{
    uint8_t usage;
    if (c128) {
        if (findOverride(keymap128, COUNT(keymap128), keyID, &usage))
            return usage;
    } else if (mister) {
        if (findOverride(keymapMister, COUNT(keymapMister), keyID, &usage))
            return usage;
    }
    return pgm_read_byte(&keymap[keyID]);
}

/* One make/break event. Returns 1 if the report changed. */
static uint8_t keyEvent(uint8_t ev)
{
    uint8_t keyID = EV_KEYID(ev);
    uint8_t usage = lookup(keyID);

    if (usage == HID_NONE)
        return 0;
    if (c128) {
        if (keyID == KEY_CAPS || keyID == KEY_4080) {
            /* Latch moved either way: one press for x128 to toggle on.
             * Released once the press has gone out (see main loop). */
            if (tapUsage)
                keyUp(tapUsage);
            keyDown(usage);
            tapUsage = usage;
            return 1;
        }
        if (keyID == KEY_CRSR_LR || keyID == KEY_CRSR_UD) {
            uint8_t ud = (keyID == KEY_CRSR_UD);
            if (ev & EV_PRESSED) {
                if (modifiers & MOD_SHIFTS)
                    usage = ud ? HID_UP : HID_LEFT;
                crsrSent[ud] = usage;
            } else {
                usage = crsrSent[ud];  /* release what was pressed */
            }
        }
    }
    if (ev & EV_PRESSED) keyDown(usage);
    else                 keyUp(usage);
    return 1;
}

/* MiSTer mode: a joystick contact. Returns 0 if ev is not a joystick event. */
static uint8_t joyEvent(uint8_t ev)
{
    uint8_t keyID = EV_KEYID(ev), port, bit;

    if (keyID >= JOY2_UP && keyID <= JOY2_FIRE) {
        port = 0;
        bit  = (uint8_t)(1 << (keyID - JOY2_UP));
    } else if (keyID >= JOY1_UP && keyID <= JOY1_FIRE) {
        port = 1;
        bit  = (uint8_t)(1 << (keyID - JOY1_UP));
    } else {
        return 0;
    }
    if (ev & EV_PRESSED) joy[port] |= bit;
    else                 joy[port] &= (uint8_t)~bit;
    joySends[port] = REPORT_SENDS;
    return 1;
}

/* MiSTer mode, C64 bank: digits 6-0.
 *
 * The core turns PC keycaps into C64 keys, so while SHIFT is held it presses
 * a different digit key from the one the host sent (fpga64_keyboard.vhd):
 *
 *     host SHIFT +   6   7   8   9   0
 *     C64  SHIFT +   7   6   *   8   9
 *
 * keys[] holds the key really pressed; hostDigit() picks the one that makes
 * the core press it. SHIFT+0 can't be reached that way. It types a plain 0 on
 * a C64, so it goes out as 0 without the SHIFT while it is the only key down,
 * and is left out while others are (they need the SHIFT). */
#define IS_DIGIT(u)  ((u) >= HID_6 && (u) <= HID_0)

static uint8_t hostDigit(uint8_t usage)
{
    switch (usage) {               /* SHIFT is held                       */
    case HID_6: return HID_7;
    case HID_7: return HID_6;
    case HID_8: return HID_9;
    case HID_9: return HID_0;
    default:    return 0;          /* 0: see above                        */
    }
}

static uint8_t buildKeyboard(uint8_t *p)
{
    uint8_t i, mods = modifiers, fix = 0;

    if (mister && !c128 && (mods & MOD_SHIFTS)) {
        uint8_t others = 0, zero = 0;
        for (i = 0; i < 6; i++) {
            if (keys[i] == HID_0) zero = 1;
            else                  others |= keys[i];
        }
        if (zero && !others)
            mods &= (uint8_t)~MOD_SHIFTS;
        else
            fix = 1;
    }
    if (mister)
        *p++ = RID_KEYBOARD;       /* [ID][modifiers][keys x6]            */
    *p++ = mods;
    if (!mister)
        *p++ = 0;                  /* [modifiers][reserved][keys x6]      */
    for (i = 0; i < 6; i++)
        *p++ = (fix && IS_DIGIT(keys[i])) ? hostDigit(keys[i]) : keys[i];
    return 8;
}

/* The next keyboard report for EP1.
 *
 * In MiSTer mode SHIFT must not change while the host holds a digit 6-0: the
 * core would press another digit key at once (release SHIFT before the 6 of
 * SHIFT+6, and it sees a 7). Changing both in one report is no better. Linux
 * passes on the modifiers first, and MiSTer handles one event per pass of its
 * main loop. So the digit is released first, in a report of its own, and
 * stays released until it is pressed again: pressing it again here would type
 * it a second time. */
static uint8_t kbSent[8];          /* MiSTer mode: last keyboard report   */
static uint8_t kbDigits;           /* ...and the C64 digits in it, by bit */
static uint8_t liftSends;          /* times "digit released" still goes   */

#define DIGIT_BIT(u) ((uint8_t)(1 << ((u) - HID_6)))

static void nextKeyboard(uint8_t *p)
{
    uint8_t i;

    buildKeyboard(p);
    if (!mister) {
        reportSends--;
        return;
    }
    /* Swapping one SHIFT for the other counts as a change too: the first may
     * be let go before the second goes down. */
    if (kbDigits && ((p[1] | kbSent[1]) & MOD_SHIFTS) &&
        !(p[1] & kbSent[1] & MOD_SHIFTS)) {
        for (i = 0; i < 6; i++) {
            if (IS_DIGIT(kbSent[2 + i]))
                kbSent[2 + i] = 0;
            if (IS_DIGIT(keys[i]) && (kbDigits & DIGIT_BIT(keys[i])))
                keys[i] = 0;
        }
        kbDigits  = 0;
        liftSends = REPORT_SENDS;
    }
    if (liftSends) {
        liftSends--;
        memcpy(p, kbSent, 8);
        reportSends = REPORT_SENDS;    /* the new state follows           */
        return;
    }
    memcpy(kbSent, p, 8);
    kbDigits = 0;
    if (!c128)
        for (i = 0; i < 6; i++)
            if (IS_DIGIT(keys[i]) && p[2 + i])
                kbDigits |= DIGIT_BIT(keys[i]);
    reportSends--;
}

static int8_t axis(uint8_t s, uint8_t neg, uint8_t pos)
{
    if ((s & neg) && !(s & pos)) return -127;
    if ((s & pos) && !(s & neg)) return 127;
    return 0;
}

/* port 0 = port 2 (interface 1, no report ID), 1 = port 1 (report ID 2). */
static uint8_t buildJoy(uint8_t port, uint8_t *p)
{
    uint8_t s = joy[port], len = 3;
    if (port) {
        *p++ = RID_JOY1;
        len = 4;
    }
    *p++ = (uint8_t)axis(s, JOY_LEFT, JOY_RIGHT);
    *p++ = (uint8_t)axis(s, JOY_UP, JOY_DOWN);
    *p   = (s & JOY_FIRE) ? 1 : 0;
    return len;
}

/* --------------------------------------------------------------------------
 *  4 ms tick (Timer0 CTC, polled) - HID idle timer and power-up timing
 *
 *  Polled, not an interrupt: V-USB requires every other ISR to be
 *  interruptible (usbdrv.h, "Interrupt latency"), and v1.1's plain 1 ms ISR
 *  held off the USB interrupt for ~35 cycles each time. The main loop comes round
 *  far more often than every 4 ms, so no tick is missed. One tick is also the
 *  HID idle unit, so idleRate (max 255 = 1020 ms) compares directly against
 *  the 8-bit tick difference.
 * -------------------------------------------------------------------------- */
static uint8_t  tick;              /* free-running 4 ms counter               */
static uint16_t uptime;            /* 4 ms ticks since reset, saturating      */

static void timer0Init(void)
{
    /* CTC, prescaler 256: 16 MHz / 256 / 250 = 250 Hz */
    TCCR0A = (1 << WGM01);
    TCCR0B = (1 << CS02);
    OCR0A  = 249;
}

static void timer0Poll(void)
{
    if (TIFR0 & (1 << OCF0A)) {
        TIFR0 = (1 << OCF0A);      /* write 1 to clear */
        tick++;
        if (uptime != 0xFFFF)
            uptime++;
    }
}

/* --------------------------------------------------------------------------
 *  V-USB control-transfer handler (HID class requests)
 * -------------------------------------------------------------------------- */
usbMsgLen_t usbFunctionSetup(uchar data[8])
{
    usbRequest_t *rq = (usbRequest_t *)data;
    uint8_t iface = rq->wIndex.bytes[0];

    if ((rq->bmRequestType & USBRQ_TYPE_MASK) == USBRQ_TYPE_CLASS) {
        switch (rq->bRequest) {
        case USBRQ_HID_GET_REPORT: {          /* host wants the current state */
            uint8_t len;
            if (mister && iface == 1)
                len = buildJoy(0, ctrlBuffer);
            else if (mister && rq->wValue.bytes[0] == RID_JOY1)
                len = buildJoy(1, ctrlBuffer);
            else
                len = buildKeyboard(ctrlBuffer);
            usbMsgPtr = (usbMsgPtr_t)ctrlBuffer;
            return len;
        }
        case USBRQ_HID_GET_IDLE:              /* idle applies to the keyboard */
            usbMsgPtr = (usbMsgPtr_t)&idleRate;
            return 1;
        case USBRQ_HID_SET_IDLE:
            if (iface == 0)
                idleRate = rq->wValue.bytes[1];
            return 0;
        case USBRQ_HID_GET_PROTOCOL:          /* required of boot devices; */
            usbMsgPtr = (usbMsgPtr_t)&protocol;   /* both protocols share  */
            return 1;                             /* the same 8-byte report */
        case USBRQ_HID_SET_PROTOCOL:
            protocol = rq->wValue.bytes[0];
            return 0;
        default:
            break;
        }
    }
    return 0;   /* ignore unknown requests */
}

/* --------------------------------------------------------------------------
 *  Events from the cartridge
 * -------------------------------------------------------------------------- */
/* Press or release every key of a row whose column bit is set in `cols`.
 * Returns 1 if the report changed. */
static uint8_t rowKeys(uint8_t row, uint16_t cols, uint8_t pressed)
{
    uint8_t keyID, changed = 0;
    for (keyID = row; cols; keyID += 8, cols >>= 1)
        if (cols & 1)
            changed |= keyEvent(pressed | keyID);
    return changed;
}

/* A key in a row that port 1 can ground. Returns 1 if the report changed. */
static uint8_t rowKeyEvent(uint8_t ev)
{
    uint8_t  keyID = EV_KEYID(ev), row = keyID & 7;
    uint16_t col = (uint16_t)1 << (keyID >> 3);

    rowTick[row] = tick;
    rowBusy |= (uint8_t)(1 << row);
    if (ev & EV_PRESSED) {
        rowDown[row] |= col;
        if (rowGrounded & (1 << row))
            return 0;                       /* phantom, or hidden by them */
        rowSent[row]  |= col;
        rowFresh[row] |= col;
    } else {
        rowDown[row]  &= ~col;
        rowFresh[row] &= ~col;
        if (!(rowSent[row] & col))
            return 0;                       /* never passed on            */
        rowSent[row]  &= ~col;
    }
    return keyEvent(ev);
}

/* A port-1 contact, before it is reported. Returns 1 if a key was released. */
static uint8_t port1Contact(uint8_t ev)
{
    uint8_t  row = EV_KEYID(ev) - JOY1_UP, bit = (uint8_t)(1 << row);
    uint16_t early;

    if (!(ev & EV_PRESSED)) {               /* its phantoms release next  */
        rowGrounded &= (uint8_t)~bit;
        rowTick[row] = tick;
        rowBusy |= bit;
        return 0;
    }
    /* Keys that went down just before the contact did are its phantoms: it
     * closed between the cartridge's joystick and matrix scans. A key held for
     * longer is real and stays down. */
    rowGrounded |= bit;
    early = rowFresh[row];
    rowFresh[row] = 0;
    rowSent[row] &= ~early;
    return rowKeys(row, early, 0);
}

/* Rows with no event for a while: anything still down but not passed on was
 * really pressed while the stick hid it. Returns 1 if the report changed. */
static uint8_t settleRows(void)
{
    uint8_t row, bit, changed = 0;
    for (row = 0, bit = 1; row < PORT1_ROWS; row++, bit <<= 1) {
        uint16_t hidden;
        if (!(rowBusy & bit) || (rowGrounded & bit) ||
            (uint8_t)(tick - rowTick[row]) < ROW_SETTLE_TICKS)
            continue;
        hidden = rowDown[row] & ~rowSent[row];
        if (hidden && !memchr(keys, 0, sizeof(keys)))
            continue;                       /* no free slot: try again later */
        rowBusy &= (uint8_t)~bit;
        rowFresh[row] = 0;
        rowSent[row] |= hidden;
        changed |= rowKeys(row, hidden, EV_PRESSED);
    }
    return changed;
}

static void handleEvent(uint8_t ev)
{
    uint8_t keyID = EV_KEYID(ev);

    if (ev == EV_SYNC || ev == EV_SYNC128) {
        uint8_t port;
        c128 = (ev == EV_SYNC128);          /* safe: nothing is held now */
        swallowKey = NO_KEY;                /* ...not even the mode key  */
        if (selState == SEL_WAIT_SYNC) {
            selState = SEL_WINDOW;
            selStart = tick;
        }
        if (releaseAll())
            reportSends = REPORT_SENDS;
        for (port = 0; port < 2; port++)
            if (joy[port]) {
                joy[port] = 0;
                joySends[port] = REPORT_SENDS;
            }
        return;
    }

    if (keyID == swallowKey) {              /* the mode key: never sent  */
        if (!(ev & EV_PRESSED))
            swallowKey = NO_KEY;
        return;
    }

    if (selState == SEL_WINDOW && (ev & EV_PRESSED)) {
        selState = SEL_DONE;                /* only the first make counts */
        if (keyID == KEY_SELECT_VICE || keyID == KEY_SELECT_MISTER) {
            swallowKey  = keyID;
            pendingMode = 1 + (keyID == KEY_SELECT_MISTER);
            return;
        }
    }

    if (keyID >= JOY1_UP && keyID <= JOY1_FIRE && port1Contact(ev))
        reportSends = REPORT_SENDS;
    if (mister && joyEvent(ev))
        return;
    if (keyID < PORT1_KEYS && (keyID & 7) < PORT1_ROWS ? rowKeyEvent(ev)
                                                       : keyEvent(ev))
        reportSends = REPORT_SENDS;
}

/* Drain one event, if the cartridge has latched one. */
static void serviceLatch(void)
{
    if (key2usb_event_ready()) {
        uint8_t ev = key2usb_read_latch();
        key2usb_clear_ready();
        handleEvent(ev);
    }
}

/* --------------------------------------------------------------------------
 *  USB (re)connection
 *
 *  The 1.5k pull-up is hard-wired to +5V, so to make the host enumerate afresh
 *  V-USB drives the data lines low for a while ("disconnect"). Events keep
 *  being read meanwhile: the cartridge cannot tell that nobody is listening,
 *  and a SYNC or a mode key arriving now must not be overwritten in the latch.
 * -------------------------------------------------------------------------- */
static void disconnectWindow(void)
{
    uint8_t i;
    usbDeviceDisconnect();
    for (i = 0; i < 250; i++) {
        wdt_reset();
        _delay_ms(1);
        timer0Poll();
        serviceLatch();
    }
}

static void switchMode(uint8_t wantMister)
{
    uint8_t port;

    if (wantMister == mister)
        return;                    /* already in that mode: nothing to do */

    cli();                         /* no USB traffic while we change       */
    eeprom_update_byte(EE_MODE, wantMister ? EE_MISTER : EE_VICE);
    mister = wantMister;

    /* The host is about to forget this device; start it from clean state. */
    releaseAll();
    for (port = 0; port < 2; port++)
        joy[port] = joySends[port] = 0;
    reportSends = 0;
    kbDigits    = liftSends = 0;
    idleRate    = 0;
    protocol    = 1;

    disconnectWindow();
    usbInit();                     /* reset data toggles and EP1/EP3 status */
    usbDeviceConnect();
    sei();
}

/* --------------------------------------------------------------------------
 *  Port setup
 * -------------------------------------------------------------------------- */
static void ioInit(void)
{
    /* PC0..PC5 = latch KB0..KB5 (inputs, no pull-ups: 74LS273 drives them) */
    DDRC  &= (uint8_t)~0x3F;
    PORTC &= (uint8_t)~0x3F;
    /* PB0..PB1 = latch KB6..KB7 (inputs) */
    DDRB  &= (uint8_t)~0x03;
    PORTB &= (uint8_t)~0x03;
    /* PD4 = RDY (input, driven by 74LS74) */
    DDRD  &= (uint8_t)~(1 << RDY_PIN);
    PORTD &= (uint8_t)~(1 << RDY_PIN);
    /* PD5 = /CLRRDY (output, idle high) */
    DDRD  |= (1 << CLRRDY_PIN);
    PORTD |= (1 << CLRRDY_PIN);
}

static uint8_t lastSent;           /* tick of the last keyboard report        */

static void setup(void)
{
    /* Guard against a watchdog reset loop: clear the flag and disable the WDT
     * before it can expire at its post-reset (16 ms) timeout. */
    MCUSR = 0;
    wdt_disable();

    mister = (eeprom_read_byte(EE_MODE) == EE_MISTER);

    ioInit();
    key2usb_clear_ready();          /* start with a clean latch flag */

    wdt_enable(WDTO_1S);
    timer0Init();

    /* Force a USB re-enumeration so the host always sees a fresh connect. */
    usbInit();
    disconnectWindow();
    usbDeviceConnect();
    sei();
}

static void loop(void)
{
    wdt_reset();
    usbPoll();
    timer0Poll();

    /* Power-up mode selection closes on its own after a while. */
    if (selState == SEL_WAIT_SYNC && uptime >= SELECT_WAIT_TICKS)
        selState = SEL_DONE;
    if (selState == SEL_WINDOW &&
        (uint8_t)(tick - selStart) >= SELECT_WINDOW_TICKS)
        selState = SEL_DONE;

    /* Drain one key event per iteration (the 6502 paces its writes). */
    serviceLatch();

    if (pendingMode) {
        uint8_t want = pendingMode - 1;
        pendingMode = 0;
        switchMode(want);
        return;
    }

    if (rowBusy && settleRows())
        reportSends = REPORT_SENDS;

    /* HID idle: resend the keyboard report every idleRate*4 ms. */
    if (idleRate != 0 && reportSends == 0 &&
        (uint8_t)(tick - lastSent) >= idleRate)
        reportSends = 1;

    /* EP1: the keyboard, and in MiSTer mode also the port-1 joystick. */
    if (usbInterruptIsReady()) {
        if (reportSends) {
            nextKeyboard(txBuffer);
            usbSetInterrupt(txBuffer, 8);
            lastSent = tick;
            if (reportSends == 0 && tapUsage) {   /* tap pressed: release */
                keyUp(tapUsage);
                tapUsage = 0;
                reportSends = REPORT_SENDS;
            }
        } else if (mister && joySends[1]) {
            usbSetInterrupt(txBuffer, buildJoy(1, txBuffer));
            joySends[1]--;
        }
    }

    /* EP3 (MiSTer mode only): the port-2 joystick. */
    if (mister && joySends[0] && usbInterruptIsReady3()) {
        usbSetInterrupt3(txBuffer, buildJoy(0, txBuffer));
        joySends[0]--;
    }
}

int main(void)
{
    setup();
    for (;;)
        loop();
}
