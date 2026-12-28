/* =============================================================================
 *  Host test for the controller firmware (src/main.c)
 * =============================================================================
 *  Compiles the real firmware source on the build machine against stand-ins
 *  for the AVR and V-USB headers (shim/), feeds it event bytes through the
 *  latch pins, and checks the USB reports and descriptors it produces.
 *  Covers the power-on mode selection, both key layouts, the MiSTer-mode
 *  joysticks, the port-1 phantom keys, and the digits 6-0 against a model of
 *  the MiSTer C64 core's keyboard logic. It cannot test USB timing or a real
 *  host: see the README.
 *
 *  Run: make -C hosttest
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define main firmware_main
#include "../src/main.c"
#undef main

/* ---- shim state ---------------------------------------------------------- */
volatile uint8_t PINB, PINC, PIND, PORTB, PORTC, PORTD, DDRB, DDRC, DDRD;
volatile uint8_t TCCR0A, TCCR0B, OCR0A, TIFR0, MCUSR;
uint8_t shim_eeprom[16];
int shim_eeprom_writes;
usbMsgPtr_t usbMsgPtr;
int shim_ep1_ready = 1, shim_ep3_ready = 1, shim_connects, shim_disconnects;

#define LOG 512
static uint8_t ep1[LOG][8], ep1len[LOG], ep3[LOG][8], ep3len[LOG];
static int nep1, nep3;

void usbInit(void) {}
void usbPoll(void) {}
void usbDeviceDisconnect(void) { shim_disconnects++; }
void usbDeviceConnect(void)    { shim_connects++; }
void usbSetInterrupt(uchar *d, uchar n)  { memcpy(ep1[nep1], d, n); ep1len[nep1++] = n; }
void usbSetInterrupt3(uchar *d, uchar n) { memcpy(ep3[nep3], d, n); ep3len[nep3++] = n; }

/* ---- helpers ------------------------------------------------------------- */
static int failures, checks;

#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++;           \
    printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__);         \
    printf("\n"); } } while (0)

static void step(int tickIt)
{
    TIFR0 = tickIt ? (1 << OCF0A) : 0;
    loop();
    TIFR0 = 0;
}

static void pump(void) { for (int i = 0; i < 8; i++) step(0); }

static void advanceTicks(int n) { for (int i = 0; i < n; i++) step(1); }

/* One event byte through the latch pins, then let the reports go out. */
static void ev(uint8_t b)
{
    PINC = b & 0x3F;
    PINB = (b >> 6) & 0x03;
    PIND = 1 << RDY_PIN;
    step(0);
    PIND = 0;
    pump();
}
#define MAKE(k)  ev(0x80 | (k))
#define BREAK(k) ev(k)

/* Simulate switching the computer on: every static back to its reset value. */
static void powerOn(uint8_t eepromMode)
{
    mister = 0; selState = SEL_WAIT_SYNC; selStart = 0; swallowKey = NO_KEY;
    pendingMode = 0; modifiers = 0; reportSends = 0; idleRate = 0;
    protocol = 1; c128 = 0; tapUsage = 0; tick = 0; uptime = 0; lastSent = 0;
    memset(keys, 0, sizeof keys); memset(crsrSent, 0, sizeof crsrSent);
    kbDigits = liftSends = 0; memset(kbSent, 0, sizeof kbSent);
    memset(joy, 0, sizeof joy); memset(joySends, 0, sizeof joySends);
    releaseAll();                                   /* clears the row state */
    shim_eeprom[0] = eepromMode;
    shim_eeprom_writes = shim_connects = shim_disconnects = 0;
    nep1 = nep3 = 0;
    setup();
}

static int lastIs(uint8_t log[][8], uint8_t *len, int n,
                  const uint8_t *want, int wantLen)
{
    return n > 0 && len[n - 1] == wantLen && !memcmp(log[n - 1], want, wantLen);
}
#define EP1_IS(...) ({ const uint8_t w_[] = { __VA_ARGS__ };                 \
    lastIs(ep1, ep1len, nep1, w_, sizeof w_); })
#define EP3_IS(...) ({ const uint8_t w_[] = { __VA_ARGS__ };                 \
    lastIs(ep3, ep3len, nep3, w_, sizeof w_); })

/* Did any keyboard report since index `from` carry this usage? */
static int ep1HadUsage(int from, uint8_t usage)
{
    for (int i = from; i < nep1; i++)
        for (int j = 2; j < ep1len[i]; j++)   /* both layouts: keys from [2] */
            if (ep1[i][j] == usage) return 1;
    return 0;
}

static uint8_t descriptor(uint8_t type, uint8_t iface, const uint8_t **p)
{
    usbRequest_t rq = { 0 };
    rq.wValue.bytes[1] = type;
    rq.wIndex.bytes[0] = iface;
    uint8_t n = usbFunctionDescriptor(&rq);
    *p = usbMsgPtr;
    return n;
}

static uint8_t getReport(uint8_t iface, uint8_t reportId, const uint8_t **p)
{
    uint8_t setup[8] = { 0xA1, USBRQ_HID_GET_REPORT, reportId, 1, iface, 0, 8, 0 };
    uint8_t n = usbFunctionSetup(setup);
    *p = usbMsgPtr;
    return n;
}

/* ---- scenarios ----------------------------------------------------------- */
static void testViceDefault(void)
{
    const uint8_t *p;
    powerOn(0xFF);                                  /* erased EEPROM */
    CHECK(!mister, "erased EEPROM should start in VICE mode");
    CHECK(descriptor(USBDESCR_CONFIG, 0, &p) == 34, "VICE config length");
    CHECK(p[4] == 1 && p[14] == 3 && p[15] == 1 && p[16] == 1, "one boot-keyboard interface");

    ev(EV_SYNC);
    MAKE(10);                                       /* A */
    CHECK(EP1_IS(0, 0, 0x04, 0, 0, 0, 0, 0), "A -> boot report with usage 0x04");
    CHECK(nep1 >= 2 && !memcmp(ep1[nep1 - 1], ep1[nep1 - 2], 8), "sent twice");
    BREAK(10);
    CHECK(EP1_IS(0, 0, 0, 0, 0, 0, 0, 0), "A released");

    MAKE(126);                                      /* RESTORE */
    CHECK(EP1_IS(0, 0, HID_PGUP, 0, 0, 0, 0, 0), "VICE RESTORE = Page Up");
    BREAK(126);

    MAKE(JOY2_UP);
    CHECK(EP1_IS(0, 0, HID_KP_8, 0, 0, 0, 0, 0), "VICE joystick = keypad key");
    CHECK(nep3 == 0, "VICE mode never uses EP3");
    BREAK(JOY2_UP);

    MAKE(36);                                       /* M, long after power-on */
    CHECK(EP1_IS(0, 0, 0x10, 0, 0, 0, 0, 0), "M types m once the window is over");
    CHECK(!mister && shim_eeprom_writes == 0, "no mode change from typing");
    BREAK(36);
}

static void testSelectMister(void)
{
    const uint8_t *p;
    powerOn(0xFF);
    int connects = shim_connects;
    ev(EV_SYNC);
    MAKE(36);                                       /* M held at power-on */
    CHECK(mister, "M at power-on selects MiSTer mode");
    CHECK(shim_eeprom[0] == 'M' && shim_eeprom_writes == 1, "saved to EEPROM");
    CHECK(shim_connects == connects + 1, "re-enumerated once");
    BREAK(36);
    CHECK(!ep1HadUsage(0, 0x10), "the mode key never reaches the host");

    CHECK(descriptor(USBDESCR_CONFIG, 0, &p) == 59, "MiSTer config length");
    CHECK(p[4] == 2, "two interfaces");
    CHECK(descriptor(USBDESCR_HID, 1, &p) == 9 && p[0] == 9 && p[1] == 0x21 &&
          p[7] == sizeof(hidReportMister1), "interface 1 HID descriptor");
    CHECK(descriptor(USBDESCR_HID_REPORT, 0, &p) == sizeof(hidReportMister0),
          "interface 0 report descriptor");

    MAKE(126);
    CHECK(EP1_IS(RID_KEYBOARD, 0, HID_F(11), 0, 0, 0, 0, 0), "RESTORE = F11");
    BREAK(126);
    CHECK(EP1_IS(RID_KEYBOARD, 0, 0, 0, 0, 0, 0, 0), "RESTORE released");

    MAKE(58);                                       /* CTRL */
    CHECK(EP1_IS(RID_KEYBOARD, 0x01, 0, 0, 0, 0, 0, 0), "CTRL = Left Ctrl");
    BREAK(58);
    MAKE(61);                                       /* C= */
    CHECK(EP1_IS(RID_KEYBOARD, 0, HID_TAB, 0, 0, 0, 0, 0), "C= = Tab");
    BREAK(61);

    static const struct { uint8_t key, usage; const char *name; } m[] = {
        { 40, 0x2E, "+ = host =" }, { 43, 0x2D, "- = host -" },
        { 48, 0x31, "pound = host \\" }, { 53, 0x43, "= = F10" },
        { 54, 0x42, "up arrow = F9" }, { 19, HID_6, "6 = host 6" },
        { 24, HID_7, "7 = host 7" }, { 27, HID_8, "8 = host 8" },
        { 32, HID_9, "9 = host 9" }, { 35, HID_0, "0 = host 0" },
        { 10, 0x04, "A unchanged" }, { 63, HID_ESC, "RUN/STOP = Esc" },
        { 51, HID_HOME, "CLR/HOME = Home" },
    };
    for (unsigned i = 0; i < sizeof m / sizeof m[0]; i++) {
        MAKE(m[i].key);
        CHECK(EP1_IS(RID_KEYBOARD, 0, m[i].usage, 0, 0, 0, 0, 0), "%s", m[i].name);
        BREAK(m[i].key);
    }

    MAKE(15); MAKE(27);                             /* LSHIFT + 8 = ( */
    CHECK(EP1_IS(RID_KEYBOARD, 0x02, HID_9, 0, 0, 0, 0, 0), "SHIFT+8 = Shift+9");
    BREAK(27); BREAK(15);

    /* Joysticks */
    int k = nep1;
    MAKE(JOY2_UP); MAKE(JOY2_FIRE);
    CHECK(EP3_IS(0x00, 0x81, 0x01), "port 2 up + fire on EP3");
    CHECK(nep1 == k, "port 2 sends no keyboard report");
    MAKE(JOY2_RIGHT);
    CHECK(EP3_IS(0x7F, 0x81, 0x01), "port 2 up-right + fire");
    BREAK(JOY2_UP); BREAK(JOY2_FIRE); BREAK(JOY2_RIGHT);
    CHECK(EP3_IS(0, 0, 0), "port 2 centred");

    MAKE(JOY1_LEFT); MAKE(JOY1_DOWN);
    CHECK(EP1_IS(RID_JOY1, 0x81, 0x7F, 0x00), "port 1 down-left on EP1, ID 2");
    MAKE(JOY1_RIGHT);
    CHECK(EP1_IS(RID_JOY1, 0x00, 0x7F, 0x00), "left+right cancel");
    CHECK(getReport(1, 0, &p) == 3 && !memcmp(p, "\x00\x00\x00", 3),
          "GET_REPORT interface 1 = port 2");
    CHECK(getReport(0, RID_JOY1, &p) == 4 && p[0] == RID_JOY1 && p[2] == 0x7F,
          "GET_REPORT interface 0 ID 2 = port 1");
    ev(EV_SYNC);                                    /* SYNC releases all */
    CHECK(EP1_IS(RID_JOY1, 0, 0, 0), "SYNC centres port 1");

    MAKE(JOY2_FIRE); MAKE(10);                      /* both endpoints busy */
    CHECK(EP3_IS(0, 0, 1) && EP1_IS(RID_KEYBOARD, 0, 0x04, 0, 0, 0, 0, 0),
          "stick and key together");
    BREAK(JOY2_FIRE); BREAK(10);
}

static void testSelectBackToVice(void)
{
    const uint8_t *p;
    powerOn('M');
    CHECK(mister, "EEPROM 'M' boots in MiSTer mode");
    ev(EV_SYNC);
    MAKE(31);                                       /* V held at power-on */
    CHECK(!mister && shim_eeprom[0] == 'V', "V switches back to VICE");
    BREAK(31);
    CHECK(descriptor(USBDESCR_CONFIG, 0, &p) == 34, "VICE config again");
    MAKE(10);
    CHECK(EP1_IS(0, 0, 0x04, 0, 0, 0, 0, 0), "boot report layout again");
    BREAK(10);
}

static void testSameModeNoop(void)
{
    powerOn('M');
    int connects = shim_connects;
    ev(EV_SYNC);
    MAKE(36);
    CHECK(mister && shim_eeprom_writes == 0 && shim_connects == connects,
          "M in MiSTer mode: no EEPROM write, no re-enumeration");
    BREAK(36);
    CHECK(!ep1HadUsage(0, 0x10), "still swallowed");
}

static void testWindowCloses(void)
{
    powerOn(0xFF);
    ev(EV_SYNC);
    advanceTicks(SELECT_WINDOW_TICKS + 1);          /* > 200 ms later */
    MAKE(36);
    CHECK(!mister && ep1HadUsage(0, 0x10), "M after the window just types");
    BREAK(36);

    powerOn(0xFF);
    ev(EV_SYNC);
    MAKE(10);                                       /* another key first */
    BREAK(10);
    MAKE(36);
    CHECK(!mister, "only the first key in the window counts");
    BREAK(36);

    powerOn(0xFF);
    advanceTicks(SELECT_WAIT_TICKS);                /* no SYNC for 10 s */
    ev(EV_SYNC);
    MAKE(36);
    CHECK(!mister, "a SYNC after 10 s does not open the window");
    BREAK(36);
}

static void testC128InMister(void)
{
    powerOn('M');
    ev(EV_SYNC128);
    MAKE(4);                                        /* F1: x128 layout wins */
    CHECK(EP1_IS(RID_KEYBOARD, 0, HID_F(1), 0, 0, 0, 0, 0), "C128 F1 = F1");
    BREAK(4);
    MAKE(15); MAKE(19);                             /* SHIFT+6: untouched */
    CHECK(EP1_IS(RID_KEYBOARD, 0x02, HID_6, 0, 0, 0, 0, 0), "C128 SHIFT+6 = Shift+6");
    BREAK(19); BREAK(15);
    MAKE(KEY_CAPS);                                 /* latch tap still works */
    CHECK(EP1_IS(RID_KEYBOARD, 0, 0, 0, 0, 0, 0, 0) && ep1HadUsage(0, HID_F(12)),
          "CAPS tap pressed then released");
    MAKE(JOY2_DOWN);
    CHECK(EP3_IS(0, 0x7F, 0), "C128 bank joystick on EP3");
    BREAK(JOY2_DOWN);
}

/* ---- MiSTer C64 core model ------------------------------------------------
 * The SHIFT and digit logic of C64_MiSTer rtl/fpga64_keyboard.vhd. `latched`
 * picks the version before commit 011ddf3 (May 2026), which decided by SHIFT
 * at the moment a key moved; since then the C64 keys follow the main-row
 * digits and SHIFT on every clock, and keypad 6-0 have no effect.
 * Digits are bits 0-4 = 6 7 8 9 0. */
typedef struct {
    int latched, shift;            /* shift: bit per host SHIFT key       */
    uint8_t phys, key;             /* host digits; C64 digit keys pressed */
    int star;                      /* key_8s: SHIFT+8 pressed as '*'      */
} core_t;

static void coreSet(uint8_t *bits, int n, int on)
{
    if (on) *bits |= (uint8_t)(1 << n); else *bits &= (uint8_t)~(1 << n);
}

static void coreEvent(core_t *c, uint8_t usage, int down)
{
    /* host digit -> C64 digit while SHIFT is held; -1 = '*' */
    static const int shifted[5] = { 1, 0, -1, 2, 3 };
    int n = usage - HID_6;

    if (usage == HID_LSHIFT || usage == HID_RSHIFT) {
        int bit = usage == HID_LSHIFT ? 1 : 2;
        c->shift = down ? c->shift | bit : c->shift & ~bit;
    } else if (n >= 0 && n < 5) {
        coreSet(&c->phys, n, down);
        if (c->latched) {
            coreSet(&c->key, n, down && !c->shift);
            if (shifted[n] < 0) c->star = down && c->shift;
            else coreSet(&c->key, shifted[n], down && c->shift);
        }
    } else if (c->latched && usage >= HID_KP(6) && usage <= HID_KP(0)) {
        coreSet(&c->key, usage - HID_KP(6), down);
    }
    if (!c->latched) {
        c->key  = c->shift ? 0 : c->phys;
        c->star = c->shift && (c->phys & 4);
        for (n = 0; n < 5 && c->shift; n++)
            if (shifted[n] >= 0 && (c->phys & (1 << n)))
                c->key |= (uint8_t)(1 << shifted[n]);
    }
}

/* Digits keyIDs in the model's bit order. */
static const uint8_t digitKey[5] = { 19, 24, 27, 32, 35 };

static core_t core;
static uint8_t corePrev[8];        /* last keyboard report the host saw    */
static int     coreAt;             /* next ep1[] entry to play             */
static uint8_t coreEver, corePresses[5];   /* digits seen since coreMark() */
static int     coreStar;

static void coreMark(void)
{
    coreEver = 0; coreStar = 0;
    memset(corePresses, 0, sizeof corePresses);
}

static void coreStep(uint8_t usage, int down)
{
    uint8_t was = core.key;
    coreEvent(&core, usage, down);
    coreEver |= core.key;
    coreStar |= core.star;
    for (int d = 0; d < 5; d++)
        corePresses[d] += (core.key & ~was) >> d & 1;
}

/* Play the reports sent since last time, as Linux (hid_input_field) hands
 * them on: modifiers first, then slot by slot the release and the press.
 * MiSTer passes the core one such event at a time, so every step counts. */
static void corePlay(void)
{
    for (; coreAt < nep1; coreAt++) {
        const uint8_t *r = ep1[coreAt];
        if (r[0] != RID_KEYBOARD) continue;
        for (int b = 0; b < 8; b++)
            if ((r[1] ^ corePrev[1]) & (1 << b))
                coreStep(0xE0 + b, r[1] >> b & 1);
        for (int i = 2; i < 8; i++) {
            if (corePrev[i] && !memchr(r + 2, corePrev[i], 6))
                coreStep(corePrev[i], 0);
            if (r[i] && !memchr(corePrev + 2, r[i], 6))
                coreStep(r[i], 1);
        }
        memcpy(corePrev, r, 8);
    }
}

static void coreReset(int latched)
{
    memset(&core, 0, sizeof core); memset(corePrev, 0, sizeof corePrev);
    core.latched = latched;
    powerOn('M');
    ev(EV_SYNC);
    advanceTicks(SELECT_WINDOW_TICKS + 1);
    coreAt = nep1;
    coreMark();
}

static void testMisterDigits(int latched)
{
    const char *v = latched ? "old core" : "new core";

    for (int d = 0; d < 5; d++) {
        const uint8_t k = digitKey[d], bit = (uint8_t)(1 << d);
        static const uint8_t shifts[2] = { 15, 52 };
        const int name = "67890"[d];

        coreReset(latched);
        MAKE(k); corePlay();
        CHECK(core.key == bit && !core.shift, "%s: %c", v, name);
        BREAK(k); corePlay();
        CHECK(coreEver == bit && !core.key && corePresses[d] == 1, "%s: only %c", v, name);

        for (int s = 0; s < 2; s++) {
            /* SHIFT+digit, digit released first */
            coreReset(latched);
            MAKE(shifts[s]); MAKE(k); corePlay();
            CHECK(core.key == bit && !core.star, "%s: SHIFT+%c", v, name);
            CHECK(!core.shift == (d == 4), "%s: SHIFT with %c", v, name);
            BREAK(k); corePlay();
            CHECK(core.shift && !core.key, "%s: SHIFT stays after %c", v, name);
            BREAK(shifts[s]); corePlay();
            CHECK(coreEver == bit && !coreStar && corePresses[d] == 1,
                  "%s: SHIFT+%c types once, nothing else", v, name);

            /* SHIFT released first, as fast typists do */
            coreReset(latched);
            MAKE(shifts[s]); MAKE(k); BREAK(shifts[s]); BREAK(k); corePlay();
            CHECK(coreEver == bit && !coreStar && corePresses[d] == 1 && !core.key && !core.shift,
                  "%s: SHIFT up before %c", v, name);

            /* SHIFT pressed while the digit is still down */
            coreReset(latched);
            MAKE(k); MAKE(shifts[s]); MAKE(10); corePlay();
            CHECK(core.shift && memchr(corePrev + 2, 0x04, 6), "%s: %c then SHIFT+A", v, name);
            BREAK(k); BREAK(10); BREAK(shifts[s]); corePlay();
            CHECK(coreEver == bit && !coreStar && corePresses[d] == 1,
                  "%s: %c then SHIFT", v, name);

            /* both let go before the next report leaves */
            coreReset(latched);
            MAKE(shifts[s]); MAKE(k);
            shim_ep1_ready = 0;
            BREAK(k); BREAK(shifts[s]);
            shim_ep1_ready = 1; pump(); corePlay();
            CHECK(coreEver == bit && !coreStar && !core.key && !core.shift,
                  "%s: SHIFT and %c up together", v, name);
        }
    }

    /* Rolling from SHIFT+0 to SHIFT+6 brings the SHIFT back. */
    coreReset(latched);
    MAKE(15); MAKE(35); MAKE(19); corePlay();
    CHECK(core.shift && core.key == 1, "%s: SHIFT+0 rolls to SHIFT+6", v);
    BREAK(35); BREAK(19); BREAK(15); corePlay();
    CHECK(coreEver == 0x11 && !coreStar && !core.key, "%s: only 0 and 6", v);

    /* Random typing: SHIFTs, digits and A in any order, one to three events
     * per report. No digit may ever appear, even between two events, that was
     * not down on the C64 just then, and nothing may stay down at the end. */
    static const uint8_t pool[8] = { 19, 24, 27, 32, 35, 15, 52, 10 };
    int bad = 0, retyped = 0;
    srand(1);
    for (int run = 0; run < 4000; run++) {
        int down = 0;
        coreReset(latched);
        for (int n = 0; n < 12; n++) {
            int before = down, seen = down, made[5] = { 0 };
            coreMark();
            shim_ep1_ready = 0;
            for (int m = rand() % 3; m >= 0; m--) {
                int k = rand() % 8;
                if ((before ^ down) >> k & 1) continue;  /* once per report */
                down ^= 1 << k; seen |= down;
                if (k < 5 && (down >> k & 1)) made[k] = 1;
                ev((down >> k & 1 ? 0x80 : 0) | pool[k]);
            }
            shim_ep1_ready = 1; pump(); corePlay();
            bad += (coreEver & ~seen) || coreStar;
            for (int d = 0; d < 4; d++)       /* 0 may wait for the others */
                retyped += corePresses[d] > made[d];
        }
        for (int k = 0; k < 8; k++)
            if (down >> k & 1) BREAK(pool[k]);
        corePlay();
        bad += core.key || core.shift || core.star;
    }
    CHECK(!bad, "%s: %d wrong or stuck digits in random typing", v, bad);
    CHECK(!retyped, "%s: %d digits typed twice", v, retyped);
}

/* All 8 matrix keys of a row, in the cartridge's column order. */
static void rowEvents(uint8_t row, uint8_t pressed)
{
    for (int col = 0; col < 8; col++)
        ev(pressed | (col * 8 + row));
}

static void testPort1Phantoms(void)
{
    /* VICE: every contact types its own keypad key and nothing else. */
    static const uint8_t kp[5] = { HID_KP_MINUS, HID_KP_PLUS, HID_KP_SLASH,
                                   HID_KP_STAR, HID_KP_ENTER };
    powerOn(0xFF);
    ev(EV_SYNC);
    advanceTicks(SELECT_WINDOW_TICKS + 1);
    for (int r = 0; r < 5; r++) {
        int from = nep1;
        MAKE(JOY1_UP + r); rowEvents(r, EV_PRESSED);
        CHECK(EP1_IS(0, 0, kp[r], 0, 0, 0, 0, 0), "contact %d: no phantoms", r);
        BREAK(JOY1_UP + r); rowEvents(r, 0);
        advanceTicks(ROW_SETTLE_TICKS + 1);
        CHECK(EP1_IS(0, 0, 0, 0, 0, 0, 0, 0), "contact %d released", r);
        CHECK(nep1 == from + 4, "contact %d: one press, one release", r);
    }

    /* Closed between the two scans: the phantoms come first. */
    MAKE(10);                                       /* A, really held */
    advanceTicks(ROW_SETTLE_TICKS + 1);
    MAKE(58); MAKE(2); MAKE(18);                    /* CTRL, CRSR, D  */
    MAKE(JOY1_LEFT);
    CHECK(EP1_IS(0, 0, 0x04, HID_KP_SLASH, 0, 0, 0, 0),
          "early phantoms released, the held A kept");

    /* Other rows type normally; the real A outlives the stick. */
    MAKE(9);                                        /* W: row 1 */
    CHECK(EP1_IS(0, 0, 0x04, HID_KP_SLASH, 0x1A, 0, 0, 0), "W while left held");
    BREAK(9);
    BREAK(JOY1_LEFT); BREAK(2); BREAK(18); BREAK(58);
    advanceTicks(ROW_SETTLE_TICKS + 1);
    CHECK(EP1_IS(0, 0, 0x04, 0, 0, 0, 0, 0), "A still held afterwards");
    BREAK(10);
    CHECK(EP1_IS(0, 0, 0, 0, 0, 0, 0, 0), "A released");

    /* D pressed while the stick hid it: shown once the stick is released. */
    MAKE(JOY1_LEFT); rowEvents(2, EV_PRESSED);
    BREAK(JOY1_LEFT);
    for (int c = 0; c < 8; c++) if (c != 2) BREAK(c * 8 + 2);
    CHECK(EP1_IS(0, 0, 0, 0, 0, 0, 0, 0), "not before the row settles");
    advanceTicks(ROW_SETTLE_TICKS + 1);
    CHECK(EP1_IS(0, 0, 0x07, 0, 0, 0, 0, 0), "then D appears");
    BREAK(18);
    CHECK(EP1_IS(0, 0, 0, 0, 0, 0, 0, 0), "D released");

    /* A cartridge reset mid-press starts clean. */
    MAKE(JOY1_FIRE); rowEvents(4, EV_PRESSED);
    ev(EV_SYNC);
    MAKE(36);
    CHECK(EP1_IS(0, 0, 0x10, 0, 0, 0, 0, 0), "M types after SYNC");
    BREAK(36);

    /* MiSTer: the stick report only, no keyboard report at all. */
    powerOn('M');
    ev(EV_SYNC);
    advanceTicks(SELECT_WINDOW_TICKS + 1);
    int from = nep1;
    MAKE(JOY1_FIRE); rowEvents(4, EV_PRESSED);
    CHECK(EP1_IS(RID_JOY1, 0, 0, 1), "port 1 fire");
    BREAK(JOY1_FIRE); rowEvents(4, 0);
    advanceTicks(ROW_SETTLE_TICKS + 1);
    int kb = 0;
    for (int i = from; i < nep1; i++) kb += ep1[i][0] == RID_KEYBOARD;
    CHECK(EP1_IS(RID_JOY1, 0, 0, 0) && kb == 0, "no keyboard reports");

    /* C128: the extra columns are phantom-pressed too. */
    powerOn(0xFF);
    ev(EV_SYNC128);
    advanceTicks(SELECT_WINDOW_TICKS + 1);
    MAKE(JOY1_UP); rowEvents(0, EV_PRESSED);
    MAKE(64); MAKE(72); MAKE(80);                   /* HELP, ESC, ALT */
    CHECK(EP1_IS(0, 0, HID_KP_MINUS, 0, 0, 0, 0, 0), "C128 extras held back");
}

int main(void)
{
    testViceDefault();
    testSelectMister();
    testSelectBackToVice();
    testSameModeNoop();
    testWindowCloses();
    testC128InMister();
    testMisterDigits(0);
    testMisterDigits(1);
    testPort1Phantoms();
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
