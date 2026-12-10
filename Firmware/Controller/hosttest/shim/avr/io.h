/* Host stand-in for <avr/io.h>: just the registers the controller touches. */
#ifndef SHIM_AVR_IO_H
#define SHIM_AVR_IO_H
#include <stdint.h>
extern volatile uint8_t PINB, PINC, PIND, PORTB, PORTC, PORTD, DDRB, DDRC, DDRD;
extern volatile uint8_t TCCR0A, TCCR0B, OCR0A, TIFR0, MCUSR;
#define PD4 4
#define PD5 5
#define WGM01 1
#define CS02 2
#define OCF0A 1
#endif
