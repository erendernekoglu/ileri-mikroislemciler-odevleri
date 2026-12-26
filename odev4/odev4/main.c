//*****************************************************************************
//
// main.c - Odev 4: UART communication between a Windows PC and the Tiva C
//          LaunchPad (EK-TM4C123GXL), with a 16x2 HD44780 LCD.
//
// UART0 (PA0 = RX, PA1 = TX) is routed to the PC through the on-board
// ICDI debugger as a USB virtual COM port. 115200 baud, 8N1, no handshake.
//
// Line protocol (PC -> Tiva), every command ends with '\n' ('\r' ignored):
//   TIME:HH:MM:SS     set the software clock, e.g. TIME:15:30:45
//   TEXT:<message>    show <message> on LCD row 2 (max 16 characters shown,
//                     longer text is truncated); "TEXT:" alone clears row 2
//
// Replies (Tiva -> PC), each ends with "\r\n":
//   READY ...                 after reset
//   OK TIME HH:MM:SS          clock was set
//   OK TEXT <shown text>      message shown (exactly as on the LCD)
//   OK TEXT TRUNCATED <text>  message was longer than 16 characters
//   ERR BAD_TIME              TIME argument is not a valid HH:MM:SS
//   ERR UNKNOWN_CMD           line did not start with TIME: or TEXT:
//   ERR LINE_TOO_LONG         line longer than RX_LINE_MAX characters
//   ERR RX_OVERFLOW           receive ring buffer overflowed
//   ERR RX_ERROR              UART framing/parity/break/overrun error
//
// LCD layout:
//   Row 1: software clock "    HH:MM:SS    ", redrawn every second
//   Row 2: last received TEXT message
// The clock is never hidden by a message, so there is no mode to switch
// back from. Sending "TEXT:" with an empty message clears row 2.
//
// Interrupt handlers only move data and set flags; all LCD access happens
// in the main loop.
//
//*****************************************************************************

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "inc/hw_memmap.h"
#include "inc/hw_types.h"
#include "inc/hw_ints.h"
#include "driverlib/sysctl.h"
#include "driverlib/gpio.h"
#include "driverlib/pin_map.h"
#include "driverlib/uart.h"
#include "driverlib/timer.h"
#include "driverlib/interrupt.h"
#include "lcd.h"

#define UART_BAUD           115200
#define RX_RING_SIZE        256         // must stay 256: indexes are uint8_t
#define RX_LINE_MAX         64          // longest accepted command line
#define MSG_MAX             LCD_COLS    // characters of TEXT shown on LCD
#define SECONDS_PER_DAY     86400UL

//*****************************************************************************
// Shared between interrupt handlers and the main loop.
//*****************************************************************************
static volatile uint8_t  g_pui8RxRing[RX_RING_SIZE];
static volatile uint8_t  g_ui8RxHead;       // written only by UART0IntHandler
static volatile uint8_t  g_ui8RxTail;       // written only by main loop
static volatile bool     g_bRxOverflow;     // set by ISR, cleared by main
static volatile bool     g_bRxError;        // set by ISR, cleared by main

static volatile uint32_t g_ui32Seconds;     // seconds since 00:00:00
static volatile bool     g_bSecondTick;     // set by ISR, cleared by main

//*****************************************************************************
// Main-loop-only state.
//*****************************************************************************
static uint32_t g_ui32SysClock;
static char     g_pcLine[RX_LINE_MAX + 1];
static uint32_t g_ui32LineLen;
static bool     g_bDiscardLine;             // skip input until next '\n'
static char     g_pcMessage[MSG_MAX + 1];
static bool     g_bMessageDirty;

//*****************************************************************************
// Interrupt handlers (registered in tm4c123gh6pm_startup_ccs.c).
//*****************************************************************************
void UART0IntHandler(void)
{
    uint32_t ui32Status;
    int32_t  i32Data;
    uint8_t  ui8Next;

    ui32Status = UARTIntStatus(UART0_BASE, true);
    UARTIntClear(UART0_BASE, ui32Status);

    if(ui32Status & (UART_INT_OE | UART_INT_BE | UART_INT_PE | UART_INT_FE))
    {
        g_bRxError = true;
    }

    // Drain the hardware FIFO into the software ring buffer.
    while(UARTCharsAvail(UART0_BASE))
    {
        i32Data = UARTCharGetNonBlocking(UART0_BASE);
        if(i32Data < 0)
        {
            break;
        }

        // Bits 8..11 of UARTDR hold the per-character error flags
        // (framing, parity, break, overrun).
        if(i32Data & 0xF00)
        {
            g_bRxError = true;
            continue;
        }

        ui8Next = (uint8_t)(g_ui8RxHead + 1);   // wraps at 256
        if(ui8Next == g_ui8RxTail)
        {
            g_bRxOverflow = true;               // ring full: drop the byte
        }
        else
        {
            g_pui8RxRing[g_ui8RxHead] = (uint8_t)i32Data;
            g_ui8RxHead = ui8Next;
        }
    }

    UARTRxErrorClear(UART0_BASE);
}

void Timer0AIntHandler(void)
{
    uint32_t ui32Next;

    TimerIntClear(TIMER0_BASE, TIMER_TIMA_TIMEOUT);

    ui32Next = g_ui32Seconds + 1;
    if(ui32Next >= SECONDS_PER_DAY)
    {
        ui32Next = 0;
    }
    g_ui32Seconds = ui32Next;
    g_bSecondTick = true;
}

//*****************************************************************************
// Hardware setup.
//*****************************************************************************
static void UART0_Init(void)
{
    SysCtlPeripheralEnable(SYSCTL_PERIPH_UART0);
    SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOA);
    while(!SysCtlPeripheralReady(SYSCTL_PERIPH_UART0) ||
          !SysCtlPeripheralReady(SYSCTL_PERIPH_GPIOA))
    {
    }

    GPIOPinConfigure(GPIO_PA0_U0RX);
    GPIOPinConfigure(GPIO_PA1_U0TX);
    GPIOPinTypeUART(GPIO_PORTA_BASE, GPIO_PIN_0 | GPIO_PIN_1);

    UARTClockSourceSet(UART0_BASE, UART_CLOCK_SYSTEM);
    UARTConfigSetExpClk(UART0_BASE, g_ui32SysClock, UART_BAUD,
                        UART_CONFIG_WLEN_8 | UART_CONFIG_STOP_ONE |
                        UART_CONFIG_PAR_NONE);          // also enables FIFOs
    UARTFIFOLevelSet(UART0_BASE, UART_FIFO_TX4_8, UART_FIFO_RX4_8);

    // RX = FIFO reached its level, RT = receive timeout (fewer bytes waiting
    // than the FIFO level and the line went idle).
    UARTIntClear(UART0_BASE, 0xFFFFFFFF);
    UARTIntEnable(UART0_BASE, UART_INT_RX | UART_INT_RT | UART_INT_OE |
                              UART_INT_BE | UART_INT_PE | UART_INT_FE);
    IntEnable(INT_UART0);
}

static void Timer0A_Init(void)
{
    SysCtlPeripheralEnable(SYSCTL_PERIPH_TIMER0);
    while(!SysCtlPeripheralReady(SYSCTL_PERIPH_TIMER0))
    {
    }

    TimerConfigure(TIMER0_BASE, TIMER_CFG_PERIODIC);
    TimerLoadSet(TIMER0_BASE, TIMER_A, g_ui32SysClock - 1);   // 1 s period
    TimerIntEnable(TIMER0_BASE, TIMER_TIMA_TIMEOUT);
    IntEnable(INT_TIMER0A);
    TimerEnable(TIMER0_BASE, TIMER_A);
}

//*****************************************************************************
// UART transmit helpers (main loop only; may block for ~1 ms per reply).
//*****************************************************************************
static void UARTSend(const char *pcText)
{
    while(*pcText != '\0')
    {
        UARTCharPut(UART0_BASE, *pcText);
        pcText++;
    }
}

static void UARTSendLine(const char *pcText)
{
    UARTSend(pcText);
    UARTSend("\r\n");
}

//*****************************************************************************
// Clock helpers.
//*****************************************************************************
static void FormatTime(uint32_t ui32Seconds, char *pcOut)
{
    uint32_t ui32H = ui32Seconds / 3600;
    uint32_t ui32M = (ui32Seconds / 60) % 60;
    uint32_t ui32S = ui32Seconds % 60;

    pcOut[0] = (char)('0' + ui32H / 10);
    pcOut[1] = (char)('0' + ui32H % 10);
    pcOut[2] = ':';
    pcOut[3] = (char)('0' + ui32M / 10);
    pcOut[4] = (char)('0' + ui32M % 10);
    pcOut[5] = ':';
    pcOut[6] = (char)('0' + ui32S / 10);
    pcOut[7] = (char)('0' + ui32S % 10);
    pcOut[8] = '\0';
}

static void SetClock(uint32_t ui32Seconds)
{
    // Stop the tick interrupt while the clock is changed, and restart the
    // 1 s period so the first increment comes a full second after the set.
    IntDisable(INT_TIMER0A);
    TimerLoadSet(TIMER0_BASE, TIMER_A, g_ui32SysClock - 1);
    TimerIntClear(TIMER0_BASE, TIMER_TIMA_TIMEOUT);
    IntPendClear(INT_TIMER0A);
    g_ui32Seconds = ui32Seconds;
    g_bSecondTick = true;                       // force an immediate redraw
    IntEnable(INT_TIMER0A);
}

static bool IsDigit(char c)
{
    return (c >= '0') && (c <= '9');
}

//*****************************************************************************
// Command handlers.
//*****************************************************************************
static void HandleTime(const char *pcArg)
{
    uint32_t ui32H, ui32M, ui32S;
    char pcReply[24];

    // Exact format HH:MM:SS, nothing before or after.
    if((strlen(pcArg) != 8) ||
       !IsDigit(pcArg[0]) || !IsDigit(pcArg[1]) || (pcArg[2] != ':') ||
       !IsDigit(pcArg[3]) || !IsDigit(pcArg[4]) || (pcArg[5] != ':') ||
       !IsDigit(pcArg[6]) || !IsDigit(pcArg[7]))
    {
        UARTSendLine("ERR BAD_TIME");
        return;
    }

    ui32H = (uint32_t)((pcArg[0] - '0') * 10 + (pcArg[1] - '0'));
    ui32M = (uint32_t)((pcArg[3] - '0') * 10 + (pcArg[4] - '0'));
    ui32S = (uint32_t)((pcArg[6] - '0') * 10 + (pcArg[7] - '0'));

    if((ui32H > 23) || (ui32M > 59) || (ui32S > 59))
    {
        UARTSendLine("ERR BAD_TIME");
        return;
    }

    SetClock(ui32H * 3600 + ui32M * 60 + ui32S);

    strcpy(pcReply, "OK TIME ");
    FormatTime(ui32H * 3600 + ui32M * 60 + ui32S, pcReply + 8);
    UARTSendLine(pcReply);
}

static void HandleText(const char *pcArg)
{
    uint32_t ui32Len;
    uint32_t ui32Idx;
    bool     bTruncated;
    char     c;

    ui32Len = strlen(pcArg);
    bTruncated = (ui32Len > MSG_MAX);
    if(bTruncated)
    {
        ui32Len = MSG_MAX;
    }

    // Keep only characters the HD44780 (ROM A00) shows correctly. The PC
    // application already converts Turkish letters to ASCII; anything that
    // still arrives outside the safe range is replaced with '?'.
    for(ui32Idx = 0; ui32Idx < ui32Len; ui32Idx++)
    {
        c = pcArg[ui32Idx];
        if(((uint8_t)c < 0x20) || ((uint8_t)c > 0x7D) || (c == '\\'))
        {
            c = '?';
        }
        g_pcMessage[ui32Idx] = c;
    }
    g_pcMessage[ui32Len] = '\0';
    g_bMessageDirty = true;

    UARTSend(bTruncated ? "OK TEXT TRUNCATED " : "OK TEXT ");
    UARTSendLine(g_pcMessage);
}

static void ProcessLine(const char *pcLine)
{
    if(pcLine[0] == '\0')
    {
        return;                                 // ignore empty lines
    }

    if(strncmp(pcLine, "TIME:", 5) == 0)
    {
        HandleTime(pcLine + 5);
    }
    else if(strncmp(pcLine, "TEXT:", 5) == 0)
    {
        HandleText(pcLine + 5);
    }
    else
    {
        UARTSendLine("ERR UNKNOWN_CMD");
    }
}

//*****************************************************************************
// Receive path: ring buffer -> line buffer -> command.
//*****************************************************************************
static void HandleReceiveErrors(void)
{
    bool bOverflow = g_bRxOverflow;
    bool bError = g_bRxError;

    if(!bOverflow && !bError)
    {
        return;
    }

    g_bRxOverflow = false;
    g_bRxError = false;

    // Data in the buffer can no longer be trusted. Drop everything pending,
    // including the partial line, and resynchronise at the next '\n'.
    g_ui8RxTail = g_ui8RxHead;
    g_ui32LineLen = 0;
    g_bDiscardLine = true;

    UARTSendLine(bOverflow ? "ERR RX_OVERFLOW" : "ERR RX_ERROR");
}

static void ServiceReceive(void)
{
    uint8_t ui8Ch;

    HandleReceiveErrors();

    while(g_ui8RxTail != g_ui8RxHead)
    {
        ui8Ch = g_pui8RxRing[g_ui8RxTail];
        g_ui8RxTail = (uint8_t)(g_ui8RxTail + 1);

        if(ui8Ch == '\r')
        {
            continue;
        }

        if(ui8Ch == '\n')
        {
            if(!g_bDiscardLine)
            {
                g_pcLine[g_ui32LineLen] = '\0';
                ProcessLine(g_pcLine);
            }
            g_ui32LineLen = 0;
            g_bDiscardLine = false;
            continue;
        }

        if(g_bDiscardLine)
        {
            continue;
        }

        if(g_ui32LineLen >= RX_LINE_MAX)
        {
            g_bDiscardLine = true;
            g_ui32LineLen = 0;
            UARTSendLine("ERR LINE_TOO_LONG");
            continue;
        }

        g_pcLine[g_ui32LineLen++] = (char)ui8Ch;
    }
}

//*****************************************************************************
// Display.
//*****************************************************************************
static void DrawClock(void)
{
    char pcRow[LCD_COLS + 1];

    memset(pcRow, ' ', LCD_COLS);
    pcRow[LCD_COLS] = '\0';
    FormatTime(g_ui32Seconds, pcRow + 4);       // centred: 4 + 8 + 4
    pcRow[12] = ' ';                            // overwrite FormatTime's '\0'

    LCD_WriteLine(0, pcRow);
}

static void ServiceDisplay(void)
{
    if(g_bSecondTick)
    {
        g_bSecondTick = false;
        DrawClock();
    }

    if(g_bMessageDirty)
    {
        g_bMessageDirty = false;
        LCD_WriteLine(1, g_pcMessage);
    }
}

//*****************************************************************************
// Entry point.
//*****************************************************************************
int main(void)
{
    // 40 MHz: 400 MHz PLL / 2 / 5, 16 MHz crystal on the LaunchPad.
    SysCtlClockSet(SYSCTL_SYSDIV_5 | SYSCTL_USE_PLL | SYSCTL_XTAL_16MHZ |
                   SYSCTL_OSC_MAIN);
    g_ui32SysClock = SysCtlClockGet();

    IntMasterDisable();

    LCD_Init(g_ui32SysClock);
    strcpy(g_pcMessage, "Odev4 UART Hazir");
    g_bMessageDirty = true;
    g_bSecondTick = true;

    UART0_Init();
    Timer0A_Init();

    IntMasterEnable();

    UARTSendLine("READY Odev4 UART - TIME:HH:MM:SS | TEXT:message");

    while(1)
    {
        ServiceReceive();
        ServiceDisplay();
    }
}
