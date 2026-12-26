//*****************************************************************************
//
// lcd.c - HD44780 16x2 LCD driver, 4-bit mode, write-only (RW tied to GND).
//
// Because RW is grounded the busy flag cannot be read, so every operation
// waits for the worst-case execution time from the HD44780 datasheet
// (37 us for most commands, 1.52 ms for Clear/Home) with extra margin.
//
//*****************************************************************************

#include <stdint.h>
#include <stdbool.h>
#include "inc/hw_memmap.h"
#include "inc/hw_types.h"
#include "driverlib/sysctl.h"
#include "driverlib/gpio.h"
#include "lcd.h"

#define LCD_PORT_PERIPH     SYSCTL_PERIPH_GPIOB
#define LCD_PORT_BASE       GPIO_PORTB_BASE
#define LCD_RS              GPIO_PIN_0
#define LCD_E               GPIO_PIN_1
#define LCD_DATA            (GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_7)

// HD44780 commands
#define LCD_CMD_CLEAR           0x01
#define LCD_CMD_ENTRY_MODE      0x06    // increment cursor, no display shift
#define LCD_CMD_DISPLAY_OFF     0x08
#define LCD_CMD_DISPLAY_ON      0x0C    // display on, cursor off, blink off
#define LCD_CMD_FUNCTION_SET    0x28    // 4-bit bus, 2 lines, 5x8 font
#define LCD_CMD_SET_DDRAM       0x80

static uint32_t g_ui32LoopsPerUs = 14;  // overwritten by LCD_Init

//*****************************************************************************
// Delays. SysCtlDelay() executes 3 CPU cycles per loop iteration. Flash wait
// states can only make the delay longer, which is safe for the LCD.
//*****************************************************************************
static void DelayUs(uint32_t ui32Us)
{
    SysCtlDelay(ui32Us * g_ui32LoopsPerUs);
}

static void DelayMs(uint32_t ui32Ms)
{
    while(ui32Ms--)
    {
        DelayUs(1000);
    }
}

static void PulseEnable(void)
{
    GPIOPinWrite(LCD_PORT_BASE, LCD_E, LCD_E);
    DelayUs(1);                                 // PW_EH >= 230 ns
    GPIOPinWrite(LCD_PORT_BASE, LCD_E, 0);
    DelayUs(1);
}

static void WriteNibble(uint8_t ui8Nibble)
{
    // Upper nibble of port B carries D4..D7; PB2/PB3 are not touched.
    GPIOPinWrite(LCD_PORT_BASE, LCD_DATA, (uint8_t)((ui8Nibble & 0x0F) << 4));
    PulseEnable();
}

static void WriteByte(uint8_t ui8Value, bool bIsData)
{
    GPIOPinWrite(LCD_PORT_BASE, LCD_RS, bIsData ? LCD_RS : 0);
    WriteNibble((uint8_t)(ui8Value >> 4));
    WriteNibble((uint8_t)(ui8Value & 0x0F));
    DelayUs(50);                                // > 37 us execution time
}

static void WriteCommand(uint8_t ui8Cmd)
{
    WriteByte(ui8Cmd, false);
    if(ui8Cmd == LCD_CMD_CLEAR)
    {
        DelayMs(2);                             // > 1.52 ms
    }
}

void LCD_Init(uint32_t ui32SysClockHz)
{
    g_ui32LoopsPerUs = (ui32SysClockHz / 3000000) + 1;

    SysCtlPeripheralEnable(LCD_PORT_PERIPH);
    while(!SysCtlPeripheralReady(LCD_PORT_PERIPH))
    {
    }

    GPIOPinTypeGPIOOutput(LCD_PORT_BASE, LCD_RS | LCD_E | LCD_DATA);
    GPIOPinWrite(LCD_PORT_BASE, LCD_RS | LCD_E | LCD_DATA, 0);

    // Power-on wait (> 40 ms after Vcc reaches 2.7 V).
    DelayMs(50);

    // Initialization by instruction (HD44780 datasheet, figure 24).
    GPIOPinWrite(LCD_PORT_BASE, LCD_RS, 0);
    WriteNibble(0x03);
    DelayMs(5);
    WriteNibble(0x03);
    DelayUs(200);
    WriteNibble(0x03);
    DelayUs(200);
    WriteNibble(0x02);                          // switch to 4-bit mode
    DelayUs(200);

    WriteCommand(LCD_CMD_FUNCTION_SET);
    WriteCommand(LCD_CMD_DISPLAY_OFF);
    WriteCommand(LCD_CMD_CLEAR);
    WriteCommand(LCD_CMD_ENTRY_MODE);
    WriteCommand(LCD_CMD_DISPLAY_ON);
}

void LCD_Clear(void)
{
    WriteCommand(LCD_CMD_CLEAR);
}

void LCD_SetCursor(uint8_t ui8Row, uint8_t ui8Col)
{
    uint8_t ui8Addr;

    if(ui8Row >= LCD_ROWS)
    {
        ui8Row = LCD_ROWS - 1;
    }
    if(ui8Col >= LCD_COLS)
    {
        ui8Col = LCD_COLS - 1;
    }

    ui8Addr = (uint8_t)((ui8Row == 0 ? 0x00 : 0x40) + ui8Col);
    WriteCommand((uint8_t)(LCD_CMD_SET_DDRAM | ui8Addr));
}

void LCD_WriteChar(char c)
{
    uint8_t ui8Ch = (uint8_t)c;

    // HD44780 ROM code A00 shows 0x5C as a Yen sign and 0x7E/0x7F as arrows,
    // so only plain printable ASCII is passed through.
    if((ui8Ch < 0x20) || (ui8Ch > 0x7D) || (ui8Ch == 0x5C))
    {
        ui8Ch = '?';
    }
    WriteByte(ui8Ch, true);
}

void LCD_WriteLine(uint8_t ui8Row, const char *pcText)
{
    uint8_t ui8Col;

    LCD_SetCursor(ui8Row, 0);
    for(ui8Col = 0; ui8Col < LCD_COLS; ui8Col++)
    {
        if((pcText != 0) && (*pcText != '\0'))
        {
            LCD_WriteChar(*pcText);
            pcText++;
        }
        else
        {
            LCD_WriteChar(' ');
        }
    }
}
