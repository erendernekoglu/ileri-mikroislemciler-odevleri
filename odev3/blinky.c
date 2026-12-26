
#include <stdint.h>
#include <stdbool.h>

#include "inc/hw_memmap.h"
#include "driverlib/sysctl.h"
#include "driverlib/gpio.h"
#include "driverlib/timer.h"
#include "driverlib/interrupt.h"

#define LCD_PORT GPIO_PORTB_BASE
#define LCD_RS GPIO_PIN_0
#define LCD_E GPIO_PIN_1
#define LCD_DATA (GPIO_PIN_4 | GPIO_PIN_5 | \
                  GPIO_PIN_6 | GPIO_PIN_7)

// Saat baslangici
volatile uint32_t saat = 12;
volatile uint32_t dakika = 0;
volatile uint32_t saniye = 0;
volatile uint8_t guncelle = 1;

void bekle_ms(uint32_t ms)
{
    SysCtlDelay((SysCtlClockGet() / 3000) * ms);
}

// LCD'ye 4 bit veri gonder
void LCD_Yarim(uint8_t veri)
{
    GPIOPinWrite(LCD_PORT, LCD_DATA, veri & 0xF0);
    GPIOPinWrite(LCD_PORT, LCD_E, LCD_E);
    bekle_ms(1);
    GPIOPinWrite(LCD_PORT, LCD_E, 0);
    bekle_ms(1);
}

void LCD_Komut(uint8_t komut)
{
    GPIOPinWrite(LCD_PORT, LCD_RS, 0);

    LCD_Yarim(komut & 0xF0);
    LCD_Yarim((komut << 4) & 0xF0);

    if (komut == 0x01 || komut == 0x02)
        bekle_ms(2);
}

void LCD_Karakter(char c)
{
    GPIOPinWrite(LCD_PORT, LCD_RS, LCD_RS);

    LCD_Yarim(((uint8_t)c) & 0xF0);
    LCD_Yarim((((uint8_t)c) << 4) & 0xF0);
}

void LCD_Yazi(const char *s)
{
    while (*s != '\0')
    {
        LCD_Karakter(*s);
        s++;
    }
}

void LCD_Git(uint8_t satir, uint8_t sutun)
{
    if (satir == 1)
        LCD_Komut(0x80 + sutun);
    else
        LCD_Komut(0xC0 + sutun);
}

void LCD_Baslat(void)
{
    GPIOPinWrite(LCD_PORT,
        LCD_RS | LCD_E | LCD_DATA, 0);

    bekle_ms(40);

    LCD_Yarim(0x30);
    bekle_ms(5);
    LCD_Yarim(0x30);
    bekle_ms(5);
    LCD_Yarim(0x30);
    bekle_ms(5);
    LCD_Yarim(0x20);
    bekle_ms(5);

    LCD_Komut(0x28);
    LCD_Komut(0x0C);
    LCD_Komut(0x06);
    LCD_Komut(0x01);
}

// Iki basamakli sayi yaz
void IkiHane(uint32_t sayi)
{
    LCD_Karakter('0' + (sayi / 10));
    LCD_Karakter('0' + (sayi % 10));
}

// Saat bilgisini LCD'ye yaz
void Saati_Goster(void)
{
    uint32_t s, d, sn;

    // Tutarlı saat kopyasi al
    IntMasterDisable();
    s = saat;
    d = dakika;
    sn = saniye;
    guncelle = 0;
    IntMasterEnable();

    LCD_Git(2, 4);

    IkiHane(s);
    LCD_Karakter(':');

    IkiHane(d);
    LCD_Karakter(':');

    IkiHane(sn);
}

// Her 1 saniyede calisan kesme
void Timer0A_Kesme(void)
{
    TimerIntClear(TIMER0_BASE, TIMER_TIMA_TIMEOUT);

    saniye++;

    if (saniye >= 60)
    {
        saniye = 0;
        dakika++;
    }

    if (dakika >= 60)
    {
        dakika = 0;
        saat++;
    }

    if (saat >= 24)
    {
        saat = 0;
    }

    guncelle = 1;
}

void Timer_Baslat(void)
{
    SysCtlPeripheralEnable(SYSCTL_PERIPH_TIMER0);

    while (!SysCtlPeripheralReady(SYSCTL_PERIPH_TIMER0))
    {
    }

    TimerConfigure(TIMER0_BASE,
                   TIMER_CFG_PERIODIC);

    // 40 MHz saat icin 1 saniyelik periyot
    TimerLoadSet(TIMER0_BASE, TIMER_A,
                 SysCtlClockGet() - 1);

    // Kesme fonksiyonunu kaydet
    TimerIntRegister(TIMER0_BASE, TIMER_A,
                     Timer0A_Kesme);

    TimerIntClear(TIMER0_BASE,
                  TIMER_TIMA_TIMEOUT);

    TimerIntEnable(TIMER0_BASE,
                   TIMER_TIMA_TIMEOUT);

    TimerEnable(TIMER0_BASE, TIMER_A);
}

int main(void)
{
    // 40 MHz sistem saati
    SysCtlClockSet(
        SYSCTL_SYSDIV_5 |
        SYSCTL_USE_PLL |
        SYSCTL_XTAL_16MHZ |
        SYSCTL_OSC_MAIN
    );

    SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOB);

    while (!SysCtlPeripheralReady(SYSCTL_PERIPH_GPIOB))
    {
    }

    GPIOPinTypeGPIOOutput(
        LCD_PORT,
        LCD_RS | LCD_E | LCD_DATA
    );

    LCD_Baslat();

    LCD_Git(1, 2);
    LCD_Yazi("DIJITAL SAAT");

    Saati_Goster();

    // Kesme sistemini baslat
    Timer_Baslat();
    IntMasterEnable();

    while (1)
    {
        if (guncelle)
        {
            Saati_Goster();
        }
    }
}
