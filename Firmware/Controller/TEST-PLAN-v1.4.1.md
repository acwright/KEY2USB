# KEY2USB controller v1.4.1 — hardware test plan

v1.4.1 changes only how MiSTer mode sends 6, 7, 8, 9 and 0. VICE mode must behave
exactly as in v1.4.0; the full plan for everything else is
[TEST-PLAN-v1.4.0.md](TEST-PLAN-v1.4.0.md).

**Status: released before any hardware test.** Nothing in sections 1 and 2 has been
run yet. v1.4.0 is the last version tested on hardware.

## Done without hardware (2026-12-28)

| Check | Result |
|-------|--------|
| `make -C Firmware/Controller/hosttest` | `274 checks, 0 failures` |
| The same tests with v1.4.0's digit mapping | Fail as expected: 6–0 never reach the current core |
| VICE mode, v1.4.0 and v1.4.1 sources given the same 3 million steps of random C64 and C128 input | 620,051 USB reports, identical |
| `pio run -e atmega328 -e atmega328p` | Both build |

## 1. On the Mac

| # | Step | Expected | ✓ |
|---|------|----------|---|
| 1.1 | Flash: `cd Firmware/Controller && pio run -t upload` (add `-e atmega328p` for a 328P) | No errors. The chip starts in VICE mode. | ☐ |
| 1.2 | `sudo Software/key2usbmon --check --joy` | `bcdDevice 1.41`, `VICE mode`, `ALL 75 KEYS PASS` | ☐ |
| 1.3 | VICE (`x64sc`): port-1 stick on Keyset A, fire set by pushing the fire button | The keyset shows `KP_Enter`; fire works; RETURN enters a line | ☐ |
| 1.4 | Same, with Keyset A fire set to `Return` | The known misconfiguration: port-1 fire dead, RETURN prints a space | ☐ |
| 1.5 | If a Windows PC is available: 1.3 in VICE 3.10 or later | As 1.3 | ☐ |
| 1.6 | Power on holding **M**, then `sudo Software/key2usbmon --check --joy` | `MiSTer mode`, `ALL 75 KEYS PASS` | ☐ |
| 1.7 | Monitor mode, still in MiSTer mode: 6, 7, 8, 9, 0 | Usages `23` `24` `25` `26` `27` | ☐ |
| 1.8 | SHIFT + 6, 7, 8, 9, 0 | Usages `24` `23` `26` `27`, then `27` with SHIFT released; key names as pressed | ☐ |
| 1.9 | Hold SHIFT+6, let go of SHIFT first | The 6 is released in its own report, then SHIFT. No other digit appears. | ☐ |

## 2. On a MiSTer

| # | Step | Expected | ✓ |
|---|------|----------|---|
| 2.1 | MiSTer mode, at the BASIC prompt: type `1234567890` | `1234567890` | ☐ |
| 2.2 | Hold SHIFT and type `1234567890` | `!"#$%&'()0` | ☐ |
| 2.3 | Type `PRINT 6*(7+8)-90` and RETURN | ` 0` | ☐ |
| 2.4 | RUN/STOP + RESTORE | Back to READY., as with v1.4.0 | ☐ |
| 2.5 | Both joysticks | As with v1.4.0 | ☐ |
