
#include <stdint.h>
#include <stdbool.h>

#include "inc/hw_memmap.h"
#include "inc/hw_types.h"
#include "inc/hw_gpio.h"

#include "driverlib/sysctl.h"
#include "driverlib/gpio.h"

// LCD pinleri
#define LCD_PORT GPIO_PORTB_BASE
#define LCD_RS GPIO_PIN_0
#define LCD_E GPIO_PIN_1

#define LCD_DATA (GPIO_PIN_4 | GPIO_PIN_5 | \
                  GPIO_PIN_6 | GPIO_PIN_7)

// LED ve butonlar
#define KIRMIZI_LED GPIO_PIN_1
#define SW1 GPIO_PIN_4
#define SW2 GPIO_PIN_0

#define ADIM_MS 100
#define MIN_MS 100
#define MAX_MS 2000

volatile uint32_t sure_ms = 500;

// Buton durumlari
// 1 = birakilmis, 0 = basili
static uint8_t sw1_son = 1;
static uint8_t sw2_son = 1;

static uint8_t sw1_kararli = 1;
static uint8_t sw2_kararli = 1;

static uint8_t sw1_sayac = 0;
static uint8_t sw2_sayac = 0;

// Gecikme fonksiyonu
void bekle_ms(uint32_t ms)
{
    SysCtlDelay((SysCtlClockGet() / 3000) * ms);
}

// LCD'ye 4 bit gonder
void LCD_Yarim(uint8_t veri)
{
    GPIOPinWrite(LCD_PORT, LCD_DATA, veri & 0xF0);

    GPIOPinWrite(LCD_PORT, LCD_E, LCD_E);
    bekle_ms(1);

    GPIOPinWrite(LCD_PORT, LCD_E, 0);
    bekle_ms(1);
}

// LCD komutu
void LCD_Komut(uint8_t komut)
{
    GPIOPinWrite(LCD_PORT, LCD_RS, 0);

    LCD_Yarim(komut & 0xF0);
    LCD_Yarim((komut << 4) & 0xF0);

    if (komut == 0x01 || komut == 0x02)
    {
        bekle_ms(2);
    }
}

// LCD karakter yaz
void LCD_Karakter(char c)
{
    GPIOPinWrite(LCD_PORT, LCD_RS, LCD_RS);

    LCD_Yarim(((uint8_t)c) & 0xF0);
    LCD_Yarim((((uint8_t)c) << 4) & 0xF0);
}

// LCD baslat
void LCD_Baslat(void)
{
    GPIOPinWrite(
        LCD_PORT,
        LCD_RS | LCD_E | LCD_DATA,
        0
    );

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

// LCD konum belirleme
void LCD_Git(uint8_t satir, uint8_t sutun)
{
    if (satir == 1)
    {
        LCD_Komut(0x80 + sutun);
    }
    else if (satir == 2)
    {
        LCD_Komut(0xC0 + sutun);
    }
}

// LCD metin yazma
void LCD_Yazi(const char *s)
{
    while (*s != '\0')
    {
        LCD_Karakter(*s);
        s++;
    }
}

// Sayiyi LCD'de karakter olarak yaz
// Ornek: 500 -> '5', '0', '0'
uint8_t LCD_SayiYaz(uint32_t sayi)
{
    char rakamlar[10];
    uint8_t adet = 0;
    uint8_t i;

    do
    {
        rakamlar[adet] = '0' + (sayi % 10);
        sayi = sayi / 10;
        adet++;
    }
    while (sayi > 0);

    i = adet;

    while (i > 0)
    {
        i--;
        LCD_Karakter(rakamlar[i]);
    }

    return adet;
}

// LCD'deki sureyi guncelle
void LCD_SureGuncelle(void)
{
    uint8_t yazilan;

    LCD_Git(2, 0);

    yazilan = LCD_SayiYaz(sure_ms);

    LCD_Yazi(" ms");
    yazilan += 3;

    // Onceki uzun sayidan kalan karakterleri sil
    while (yazilan < 16)
    {
        LCD_Karakter(' ');
        yazilan++;
    }
}

// Butonlari kontrol et
void Butonlari_Kontrol_Et(void)
{
    uint32_t deger;
    uint8_t durum1;
    uint8_t durum2;

    deger = GPIOPinRead(GPIO_PORTF_BASE, SW1 | SW2);

    durum1 = (deger & SW1) ? 1 : 0;
    durum2 = (deger & SW2) ? 1 : 0;

    // SW1 kontrolu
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
            LCD_SureGuncelle();
        }
    }

    // SW2 kontrolu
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
            LCD_SureGuncelle();
        }
    }
}

// LED beklerken butonlari dinle
void Bekle_ve_Dinle(void)
{
    uint32_t gecen = 0;

    while (gecen < sure_ms)
    {
        bekle_ms(10);
        gecen += 10;

        Butonlari_Kontrol_Et();
    }
}

// Ana program
int main(void)
{
    // Sistem saati 40 MHz
    SysCtlClockSet(
        SYSCTL_SYSDIV_5 |
        SYSCTL_USE_PLL |
        SYSCTL_XTAL_16MHZ |
        SYSCTL_OSC_MAIN
    );

    // GPIO B ve F aktif et
    SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOB);
    SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOF);

    while (!SysCtlPeripheralReady(SYSCTL_PERIPH_GPIOB))
    {
    }

    while (!SysCtlPeripheralReady(SYSCTL_PERIPH_GPIOF))
    {
    }

    // PF0 kilidini ac
    HWREG(GPIO_PORTF_BASE + GPIO_O_LOCK) =
        GPIO_LOCK_KEY;

    HWREG(GPIO_PORTF_BASE + GPIO_O_CR) |= SW2;

    HWREG(GPIO_PORTF_BASE + GPIO_O_LOCK) = 0;

    // LCD pinlerini cikis yap
    GPIOPinTypeGPIOOutput(
        LCD_PORT,
        LCD_RS | LCD_E | LCD_DATA
    );

    // LED cikis
    GPIOPinTypeGPIOOutput(
        GPIO_PORTF_BASE,
        KIRMIZI_LED
    );

    // Butonlar giris
    GPIOPinTypeGPIOInput(
        GPIO_PORTF_BASE,
        SW1 | SW2
    );

    // Butonlarin pull-up direnclerini etkinlestir
    GPIOPadConfigSet(
        GPIO_PORTF_BASE,
        SW1 | SW2,
        GPIO_STRENGTH_2MA,
        GPIO_PIN_TYPE_STD_WPU
    );

    // LCD'yi baslat
    LCD_Baslat();

    // LCD birinci satir
    LCD_Git(1, 0);
    LCD_Yazi("SURE:");

    // LCD ikinci satir
    LCD_SureGuncelle();

    while (1)
    {
        // Kirmizi LED yak
        GPIOPinWrite(
            GPIO_PORTF_BASE,
            KIRMIZI_LED,
            KIRMIZI_LED
        );

        Bekle_ve_Dinle();

        // Kirmizi LED sondur
        GPIOPinWrite(
            GPIO_PORTF_BASE,
            KIRMIZI_LED,
            0
        );

        Bekle_ve_Dinle();
    }
}
