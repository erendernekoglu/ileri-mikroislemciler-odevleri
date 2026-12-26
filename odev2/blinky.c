
#include <stdint.h>
#include <stdbool.h>
#include "inc/hw_memmap.h"
#include "inc/hw_types.h"
#include "inc/hw_gpio.h"
#include "driverlib/sysctl.h"
#include "driverlib/gpio.h"

// Donanim pinleri
#define KIRMIZI_LED GPIO_PIN_1
#define SW1 GPIO_PIN_4
#define SW2 GPIO_PIN_0

// Sure ayarlari
#define ADIM_MS 100
#define MIN_MS 100
#define MAX_MS 2000

volatile uint32_t sure_ms = 500;

// Butonlarin son ve kararli durumlari
// 1 = birakilmis, 0 = basili
static uint8_t sw1_son = 1;
static uint8_t sw2_son = 1;

static uint8_t sw1_kararli = 1;
static uint8_t sw2_kararli = 1;

static uint8_t sw1_sayac = 0;
static uint8_t sw2_sayac = 0;

// Milisaniye cinsinden bekleme
void bekle_ms(uint32_t ms)
{
    SysCtlDelay((SysCtlClockGet() / 3000) * ms);
}

// Butonlari oku ve titresimi (bounce) engelle
void Butonlari_Kontrol_Et(void)
{
    uint32_t deger;
    uint8_t durum1;
    uint8_t durum2;

    deger = GPIOPinRead(GPIO_PORTF_BASE, SW1 | SW2);

    durum1 = (deger & SW1) ? 1 : 0;
    durum2 = (deger & SW2) ? 1 : 0;

    // SW1: sureyi artir
    if (durum1 != sw1_son)
    {
        sw1_son = durum1;
        sw1_sayac = 0;
    }
    else if (sw1_sayac < 2)
    {
        sw1_sayac++;
    }

    if (sw1_sayac >= 2 && durum1 != sw1_kararli)
    {
        sw1_kararli = durum1;

        if (durum1 == 0 && sure_ms < MAX_MS)
        {
            sure_ms += ADIM_MS;
        }
    }

    // SW2: sureyi azalt
    if (durum2 != sw2_son)
    {
        sw2_son = durum2;
        sw2_sayac = 0;
    }
    else if (sw2_sayac < 2)
    {
        sw2_sayac++;
    }

    if (sw2_sayac >= 2 && durum2 != sw2_kararli)
    {
        sw2_kararli = durum2;

        if (durum2 == 0 && sure_ms > MIN_MS)
        {
            sure_ms -= ADIM_MS;
        }
    }
}

// Bekleme sirasinda butonlari kontrol et
void Bekle_ve_Dinle(uint32_t ms)
{
    uint32_t gecen = 0;

    while (gecen < ms)
    {
        bekle_ms(10);
        Butonlari_Kontrol_Et();
        gecen += 10;
    }
}

int main(void)
{
    // Sistem saati: 40 MHz
    SysCtlClockSet(SYSCTL_SYSDIV_5 |
                   SYSCTL_USE_PLL |
                   SYSCTL_XTAL_16MHZ |
                   SYSCTL_OSC_MAIN);

    // GPIOF portunu etkinlestir
    SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOF);

    while (!SysCtlPeripheralReady(SYSCTL_PERIPH_GPIOF))
    {
    }

    // PF0 kilidini ac (SW2)
    HWREG(GPIO_PORTF_BASE + GPIO_O_LOCK) =
        GPIO_LOCK_KEY;

    HWREG(GPIO_PORTF_BASE + GPIO_O_CR) |= SW2;

    HWREG(GPIO_PORTF_BASE + GPIO_O_LOCK) = 0;

    // Kirmizi LED cikis
    GPIOPinTypeGPIOOutput(
        GPIO_PORTF_BASE, KIRMIZI_LED);

    // Butonlar giris
    GPIOPinTypeGPIOInput(
        GPIO_PORTF_BASE, SW1 | SW2);

    // Dahili pull-up direnclerini ac
    GPIOPadConfigSet(
        GPIO_PORTF_BASE,
        SW1 | SW2,
        GPIO_STRENGTH_2MA,
        GPIO_PIN_TYPE_STD_WPU);

    while (1)
    {
        // LED'i yak
        GPIOPinWrite(
            GPIO_PORTF_BASE,
            KIRMIZI_LED,
            KIRMIZI_LED);

        Bekle_ve_Dinle(sure_ms);

        // LED'i sondur
        GPIOPinWrite(
            GPIO_PORTF_BASE,
            KIRMIZI_LED,
            0);

        Bekle_ve_Dinle(sure_ms);
    }
}
