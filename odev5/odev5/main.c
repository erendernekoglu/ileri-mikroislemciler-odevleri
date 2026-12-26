//*****************************************************************************
//
// main.c - Odev 5: ADC sensor reading, LCD display and UART transmission
//          on the Tiva C LaunchPad (EK-TM4C123GXL, TM4C123GH6PM).
//
// Sensor: internal die temperature sensor, ADC0, sample sequencer 3,
//         processor trigger, one step (ADC_CTL_TS | ADC_CTL_IE | ADC_CTL_END).
//
// Every second (Timer0A) the main loop takes ADC_SETTLE_SAMPLES conversions
// that are discarded (sensor/ADC settling), then ADC_AVG_SAMPLES conversions,
// averages them, converts the average to Celsius and
//   - shows it on the LCD:   row 1 "ADC: 1850"   row 2 "TEMP: 32.5 C"
//   - sends it over UART0:   "ADC:1850,TEMP:32.5\r\n"   (when streaming)
//
// ADC value used: the AVERAGE of ADC_AVG_SAMPLES raw 12-bit results, rounded
// to an integer (0..4095). The LCD, the UART line and the temperature all use
// this same averaged value, so TEMP can be recomputed from the ADC field.
// The last single raw conversion is kept separately in g_ui32AdcRaw.
//
// Temperature (TM4C123GH6PM datasheet, "Internal Temperature Sensor",
// with VREFP = 3.3 V internal reference and VREFN = 0 V):
//   TEMP = 147.5 - (75 * (VREFP - VREFN) * ADCCODE) / 4096
//        = 147.5 - (247.5 * ADCCODE) / 4096                [deg C]
// Integer form in tenths of a degree:
//   TEMP_x10 = 1475 - (2475 * ADCCODE) / 4096   (rounded to nearest)
//
// UART0 (PA0 RX, PA1 TX) 115200 8N1 over the ICDI virtual COM port.
// Commands from the PC (one per line, '\n' terminated, '\r' ignored,
// case-insensitive):
//   START  -> "OK START"  automatic transmission on (default after reset)
//   STOP   -> "OK STOP"   automatic transmission off, LCD keeps updating
//   READ   -> one measurement line, measured immediately
//   RAW    -> "RAW:<last single>,AVG:<averaged>,FIRST:<first, discarded>"
//   other  -> "ERR UNKNOWN_CMD"
// Receive errors: "ERR LINE_TOO_LONG", "ERR RX_OVERFLOW", "ERR RX_ERROR".
//
// Interrupt handlers only buffer bytes / set a flag. ADC, LCD and UART
// transmit work runs in the main loop.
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
#include "driverlib/adc.h"
#include "driverlib/interrupt.h"
#include "lcd.h"

#define UART_BAUD           115200
#define RX_RING_SIZE        256         // must stay 256: indexes are uint8_t
#define RX_LINE_MAX         32          // longest accepted command line
#define ADC_SEQ             3           // sample sequencer 3 (1 step, FIFO 1)
#define ADC_SETTLE_SAMPLES  8           // conversions discarded before averaging
#define ADC_AVG_SAMPLES     8           // conversions averaged per measurement
#define ADC_TIMEOUT_LOOPS   100000      // guard for a conversion that never ends

//*****************************************************************************
// Shared between interrupt handlers and the main loop.
//*****************************************************************************
static volatile uint8_t  g_pui8RxRing[RX_RING_SIZE];
static volatile uint8_t  g_ui8RxHead;       // written only by UART0IntHandler
static volatile uint8_t  g_ui8RxTail;       // written only by main loop
static volatile bool     g_bRxOverflow;     // set by ISR, cleared by main
static volatile bool     g_bRxError;        // set by ISR, cleared by main
static volatile bool     g_bMeasureDue;     // set by Timer0A ISR, cleared by main

//*****************************************************************************
// Main-loop-only state.
//*****************************************************************************
static uint32_t g_ui32SysClock;
static char     g_pcLine[RX_LINE_MAX + 1];
static uint32_t g_ui32LineLen;
static bool     g_bDiscardLine;             // skip input until next '\n'
static bool     g_bStreaming = true;        // automatic UART transmission

static bool     g_bHaveMeasurement;
static uint32_t g_ui32AdcFirst;             // first conversion (unsettled)
static uint32_t g_ui32AdcRaw;               // last single raw conversion
static uint32_t g_ui32AdcAvg;               // averaged value (displayed/sent)
static int32_t  g_i32TempX10;               // temperature in 0.1 deg C
static bool     g_bAdcFault;                // conversion timed out

static char     g_pcLcdRow0[LCD_COLS + 1];  // what is currently on the LCD
static char     g_pcLcdRow1[LCD_COLS + 1];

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

    while(UARTCharsAvail(UART0_BASE))
    {
        i32Data = UARTCharGetNonBlocking(UART0_BASE);
        if(i32Data < 0)
        {
            break;
        }

        // Bits 8..11 of UARTDR: framing, parity, break, overrun errors.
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
    TimerIntClear(TIMER0_BASE, TIMER_TIMA_TIMEOUT);
    g_bMeasureDue = true;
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

static void ADC0_Init(void)
{
    SysCtlPeripheralEnable(SYSCTL_PERIPH_ADC0);
    while(!SysCtlPeripheralReady(SYSCTL_PERIPH_ADC0))
    {
    }

    // Internal 3.3 V reference (VDDA). This is the VREFP the conversion
    // formula assumes.
    ADCReferenceSet(ADC0_BASE, ADC_REF_INT);

    // Sequencer 3: one step, started by software (ADCProcessorTrigger).
    // The step samples the temperature sensor, sets the sequencer's raw
    // interrupt flag when done (polled, NVIC interrupt not enabled) and is
    // the last step of the sequence.
    ADCSequenceDisable(ADC0_BASE, ADC_SEQ);
    ADCSequenceConfigure(ADC0_BASE, ADC_SEQ, ADC_TRIGGER_PROCESSOR, 0);
    ADCSequenceStepConfigure(ADC0_BASE, ADC_SEQ, 0,
                             ADC_CTL_TS | ADC_CTL_IE | ADC_CTL_END);
    ADCSequenceEnable(ADC0_BASE, ADC_SEQ);
    ADCIntClear(ADC0_BASE, ADC_SEQ);
}

//*****************************************************************************
// ADC measurement.
//*****************************************************************************

// One conversion of the temperature sensor. Returns false on timeout.
// A conversion takes about 1 us at 1 Msps, so the wait is very short.
static bool ADC_ReadOnce(uint32_t *pui32Value)
{
    uint32_t ui32Loops = 0;
    uint32_t pui32Fifo[1];                  // SS3 FIFO depth is 1

    ADCIntClear(ADC0_BASE, ADC_SEQ);
    ADCProcessorTrigger(ADC0_BASE, ADC_SEQ);

    while(!ADCIntStatus(ADC0_BASE, ADC_SEQ, false))
    {
        if(++ui32Loops > ADC_TIMEOUT_LOOPS)
        {
            return false;
        }
    }

    ADCIntClear(ADC0_BASE, ADC_SEQ);
    ADCSequenceDataGet(ADC0_BASE, ADC_SEQ, pui32Fifo);
    *pui32Value = pui32Fifo[0] & 0x0FFF;    // 12-bit result
    return true;
}

// TEMP_x10 = 1475 - 2475 * code / 4096, rounded to the nearest 0.1 deg C.
static int32_t ADC_ToTempX10(uint32_t ui32Code)
{
    int32_t i32Num = (1475 * 4096) - (2475 * (int32_t)ui32Code);

    if(i32Num >= 0)
    {
        return (i32Num + 2048) / 4096;
    }
    return -((-i32Num + 2048) / 4096);
}

// Hardware test showed that after the 1 s pause the first back-to-back
// conversions of the temperature sensor read lower than the following ones
// (last sample ~20 codes above the average of the first 8). The first
// ADC_SETTLE_SAMPLES conversions are therefore taken and thrown away; only
// the settled conversions after them are averaged.
static void Measure(void)
{
    uint32_t ui32Sum = 0;
    uint32_t ui32Value = 0;
    uint32_t ui32Idx;

    for(ui32Idx = 0; ui32Idx < ADC_SETTLE_SAMPLES; ui32Idx++)
    {
        if(!ADC_ReadOnce(&ui32Value))
        {
            g_bAdcFault = true;
            return;                         // keep the previous measurement
        }
        if(ui32Idx == 0)
        {
            g_ui32AdcFirst = ui32Value;
        }
    }

    for(ui32Idx = 0; ui32Idx < ADC_AVG_SAMPLES; ui32Idx++)
    {
        if(!ADC_ReadOnce(&ui32Value))
        {
            g_bAdcFault = true;
            return;                         // keep the previous measurement
        }
        ui32Sum += ui32Value;
    }

    g_bAdcFault = false;
    g_ui32AdcRaw = ui32Value;
    g_ui32AdcAvg = (ui32Sum + (ADC_AVG_SAMPLES / 2)) / ADC_AVG_SAMPLES;
    g_i32TempX10 = ADC_ToTempX10(g_ui32AdcAvg);
    g_bHaveMeasurement = true;
}

//*****************************************************************************
// Number formatting (no printf: small, predictable stack use).
//*****************************************************************************

// Appends the decimal digits of ui32Value to pcOut, returns chars written.
static uint32_t FormatUInt(char *pcOut, uint32_t ui32Value)
{
    char pcTmp[10];
    uint32_t ui32Len = 0;
    uint32_t ui32Idx;

    do
    {
        pcTmp[ui32Len++] = (char)('0' + (ui32Value % 10));
        ui32Value /= 10;
    } while(ui32Value != 0);

    for(ui32Idx = 0; ui32Idx < ui32Len; ui32Idx++)
    {
        pcOut[ui32Idx] = pcTmp[ui32Len - 1 - ui32Idx];
    }
    return ui32Len;
}

// Formats tenths of a degree as "-12.3" / "32.5" / "0.0", returns length.
static uint32_t FormatTempX10(char *pcOut, int32_t i32TempX10)
{
    uint32_t ui32Len = 0;
    uint32_t ui32Abs;

    if(i32TempX10 < 0)
    {
        pcOut[ui32Len++] = '-';
        ui32Abs = (uint32_t)(-i32TempX10);
    }
    else
    {
        ui32Abs = (uint32_t)i32TempX10;
    }

    ui32Len += FormatUInt(pcOut + ui32Len, ui32Abs / 10);
    pcOut[ui32Len++] = '.';
    pcOut[ui32Len++] = (char)('0' + (ui32Abs % 10));
    return ui32Len;
}

//*****************************************************************************
// UART transmit helpers (main loop only).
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

// "RAW:1848,AVG:1850,FIRST:1830" - last raw conversion, averaged value and
// the first (discarded, unsettled) conversion of the same measurement.
static void SendRaw(void)
{
    char pcMsg[32];
    uint32_t ui32Len;

    if(g_bAdcFault)
    {
        UARTSendLine("ERR ADC_TIMEOUT");
        return;
    }
    if(!g_bHaveMeasurement)
    {
        UARTSendLine("ERR NO_DATA");
        return;
    }

    strcpy(pcMsg, "RAW:");
    ui32Len = 4;
    ui32Len += FormatUInt(pcMsg + ui32Len, g_ui32AdcRaw);
    strcpy(pcMsg + ui32Len, ",AVG:");
    ui32Len += 5;
    ui32Len += FormatUInt(pcMsg + ui32Len, g_ui32AdcAvg);
    strcpy(pcMsg + ui32Len, ",FIRST:");
    ui32Len += 7;
    ui32Len += FormatUInt(pcMsg + ui32Len, g_ui32AdcFirst);
    pcMsg[ui32Len] = '\0';

    UARTSendLine(pcMsg);
}

// "ADC:1850,TEMP:32.5"
static void SendMeasurement(void)
{
    char pcMsg[32];
    uint32_t ui32Len;

    if(g_bAdcFault)
    {
        UARTSendLine("ERR ADC_TIMEOUT");
        return;
    }
    if(!g_bHaveMeasurement)
    {
        UARTSendLine("ERR NO_DATA");
        return;
    }

    strcpy(pcMsg, "ADC:");
    ui32Len = 4;
    ui32Len += FormatUInt(pcMsg + ui32Len, g_ui32AdcAvg);
    strcpy(pcMsg + ui32Len, ",TEMP:");
    ui32Len += 6;
    ui32Len += FormatTempX10(pcMsg + ui32Len, g_i32TempX10);
    pcMsg[ui32Len] = '\0';

    UARTSendLine(pcMsg);
}

//*****************************************************************************
// LCD: rows are rebuilt as full 16-character strings and only written when
// they differ from what is already shown, so nothing flickers and stale
// characters are always overwritten by padding.
//*****************************************************************************
static void ShowRow(uint8_t ui8Row, char *pcShown, const char *pcNew)
{
    if(strcmp(pcShown, pcNew) != 0)
    {
        LCD_WriteLine(ui8Row, pcNew);
        strcpy(pcShown, pcNew);
    }
}

static void PadRow(char *pcRow, uint32_t ui32Len)
{
    while(ui32Len < LCD_COLS)
    {
        pcRow[ui32Len++] = ' ';
    }
    pcRow[LCD_COLS] = '\0';
}

static void UpdateDisplay(void)
{
    char pcRow[LCD_COLS + 1];
    uint32_t ui32Len;

    if(g_bAdcFault)
    {
        strcpy(pcRow, "ADC: HATA");
        PadRow(pcRow, strlen(pcRow));
        ShowRow(0, g_pcLcdRow0, pcRow);
        strcpy(pcRow, "TEMP: ---");
        PadRow(pcRow, strlen(pcRow));
        ShowRow(1, g_pcLcdRow1, pcRow);
        return;
    }

    strcpy(pcRow, "ADC: ");
    ui32Len = 5 + FormatUInt(pcRow + 5, g_ui32AdcAvg);
    PadRow(pcRow, ui32Len);
    ShowRow(0, g_pcLcdRow0, pcRow);

    strcpy(pcRow, "TEMP: ");
    ui32Len = 6 + FormatTempX10(pcRow + 6, g_i32TempX10);
    pcRow[ui32Len++] = ' ';
    pcRow[ui32Len++] = 'C';
    PadRow(pcRow, ui32Len);
    ShowRow(1, g_pcLcdRow1, pcRow);
}

//*****************************************************************************
// Receive path: ring buffer -> line buffer -> command.
//*****************************************************************************
static void ProcessLine(char *pcLine)
{
    char *pcStart = pcLine;
    char *pcEnd;
    char *pcChar;

    // Trim spaces/tabs and convert to upper case.
    while((*pcStart == ' ') || (*pcStart == '\t'))
    {
        pcStart++;
    }
    pcEnd = pcStart + strlen(pcStart);
    while((pcEnd > pcStart) && ((pcEnd[-1] == ' ') || (pcEnd[-1] == '\t')))
    {
        pcEnd--;
    }
    *pcEnd = '\0';
    for(pcChar = pcStart; *pcChar != '\0'; pcChar++)
    {
        if((*pcChar >= 'a') && (*pcChar <= 'z'))
        {
            *pcChar = (char)(*pcChar - 'a' + 'A');
        }
    }

    if(*pcStart == '\0')
    {
        return;                                 // ignore empty lines
    }

    if(strcmp(pcStart, "START") == 0)
    {
        g_bStreaming = true;
        UARTSendLine("OK START");
    }
    else if(strcmp(pcStart, "STOP") == 0)
    {
        g_bStreaming = false;
        UARTSendLine("OK STOP");
    }
    else if(strcmp(pcStart, "READ") == 0)
    {
        Measure();
        UpdateDisplay();
        SendMeasurement();
    }
    else if(strcmp(pcStart, "RAW") == 0)
    {
        SendRaw();
    }
    else
    {
        UARTSendLine("ERR UNKNOWN_CMD");
    }
}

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

    // Drop everything pending and resynchronise at the next '\n'.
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
    LCD_WriteLine(0, "Odev5 ADC");
    LCD_WriteLine(1, "Olcum basliyor");

    ADC0_Init();
    UART0_Init();
    Timer0A_Init();

    IntMasterEnable();

    UARTSendLine("READY Odev5 ADC - commands: START | STOP | READ | RAW");

    g_bMeasureDue = true;                       // first measurement at once

    while(1)
    {
        ServiceReceive();

        if(g_bMeasureDue)
        {
            g_bMeasureDue = false;
            Measure();
            UpdateDisplay();
            if(g_bStreaming)
            {
                SendMeasurement();
            }
        }
    }
}
