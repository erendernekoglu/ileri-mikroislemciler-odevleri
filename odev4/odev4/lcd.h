//*****************************************************************************
//
// lcd.h - HD44780 16x2 LCD driver, 4-bit mode, write-only (RW tied to GND).
//
// Wiring (unchanged from the previous LCD project):
//   RS -> PB0   E  -> PB1
//   D4 -> PB4   D5 -> PB5   D6 -> PB6   D7 -> PB7
//   RW -> GND
//
// All functions use busy-wait delays. Call them ONLY from the main loop,
// never from an interrupt handler.
//
//*****************************************************************************

#ifndef LCD_H_
#define LCD_H_

#include <stdint.h>

#define LCD_COLS    16
#define LCD_ROWS    2

// Must be called once after the system clock has been configured.
void LCD_Init(uint32_t ui32SysClockHz);

void LCD_Clear(void);
void LCD_SetCursor(uint8_t ui8Row, uint8_t ui8Col);
void LCD_WriteChar(char c);

// Writes exactly 16 characters to the given row. Shorter strings are padded
// with spaces, longer strings are cut at 16 characters. Characters outside
// printable ASCII (0x20..0x7D) are shown as '?'.
void LCD_WriteLine(uint8_t ui8Row, const char *pcText);

#endif // LCD_H_
