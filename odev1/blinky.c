
#include <stdint.h>
#include <stdbool.h>
#include "inc/hw_memmap.h"
#include "driverlib/sysctl.h"
#include "driverlib/gpio.h"

// LCD pin tanimlari
#define LCD_PORT GPIO_PORTB_BASE
#define LCD_RS GPIO_PIN_0
#define LCD_E GPIO_PIN_1

#define LCD_DATA (GPIO_PIN_4 | GPIO_PIN_5 | \
                  GPIO_PIN_6 | GPIO_PIN_7)

// Milisaniye bekleme
void bekle_ms(uint32_t ms)
{
    SysCtlDelay((SysCtlClockGet() / 3000) * ms);
}

// LCD'ye 4 bit veri gonderir
void LCD_Yarim(uint8_t veri)
{
    GPIOPinWrite(LCD_PORT, LCD_DATA, veri & 0xF0);

    GPIOPinWrite(LCD_PORT, LCD_E, LCD_E);
    bekle_ms(1);

    GPIOPinWrite(LCD_PORT, LCD_E, 0);
    bekle_ms(1);
}

// LCD'ye komut gonderir
void LCD_Komut(uint8_t komut)
{
    GPIOPinWrite(LCD_PORT, LCD_RS, 0);

    // Once ust 4 bit
    LCD_Yarim(komut & 0xF0);

    // Sonra alt 4 bit
    LCD_Yarim((komut << 4) & 0xF0);

    if (komut == 0x01 || komut == 0x02)
    {
        bekle_ms(2);
    }
}

// LCD'ye bir karakter yazar
void LCD_Karakter(char c)
{
    GPIOPinWrite(LCD_PORT, LCD_RS, LCD_RS);

    LCD_Yarim(((uint8_t)c) & 0xF0);
    LCD_Yarim((((uint8_t)c) << 4) & 0xF0);
}

// LCD'yi baslatir
void LCD_Baslat(void)
{
    GPIOPinWrite(LCD_PORT,
                 LCD_RS | LCD_E | LCD_DATA, 0);

    bekle_ms(40);

    // LCD senkronizasyonu
    LCD_Yarim(0x30);
    bekle_ms(5);

    LCD_Yarim(0x30);
    bekle_ms(5);

    LCD_Yarim(0x30);
    bekle_ms(5);

    // 4-bit moda gec
    LCD_Yarim(0x20);
    bekle_ms(5);

    // 4-bit, 2 satir, 5x8 karakter
    LCD_Komut(0x28);

    // Ekran acik, imlec kapali
    LCD_Komut(0x0C);

    // Yazarken imlec saga ilerler
    LCD_Komut(0x06);

    // Ekrani temizle
    LCD_Komut(0x01);
}

// LCD ekranini temizler
void LCD_Temizle(void)
{
    LCD_Komut(0x01);
}

// Imleci belirtilen konuma goturur
void LCD_Git(uint8_t satir, uint8_t sutun)
{
    if (sutun > 15)
    {
        return;
    }

    if (satir == 1)
    {
        LCD_Komut(0x80 + sutun);
    }
    else if (satir == 2)
    {
        LCD_Komut(0xC0 + sutun);
    }
}

// Metin yazdirir
void LCD_Yazi(const char *s)
{
    while (*s != '\0')
    {
        LCD_Karakter(*s);
        s++;
    }
}

// Metni satirda ortalar
void LCD_Ortala(uint8_t satir, const char *s)
{
    uint8_t uzunluk = 0;
    uint8_t i;

    while (s[uzunluk] != '\0' && uzunluk < 16)
    {
        uzunluk++;
    }

    LCD_Git(satir, (16 - uzunluk) / 2);

    for (i = 0; i < uzunluk; i++)
    {
        LCD_Karakter(s[i]);
    }
}

// Ikinci satirda kayan yazi
void LCD_Kaydir(const char *s)
{
    int uzunluk = 0;
    int baslangic;
    int sutun;
    int indis;

    while (s[uzunluk] != '\0')
    {
        uzunluk++;
    }

    while (1)
    {
        for (baslangic = 16;
             baslangic >= -uzunluk;
             baslangic--)
        {
            LCD_Git(2, 0);

            for (sutun = 0; sutun < 16; sutun++)
            {
                indis = sutun - baslangic;

                if (indis >= 0 && indis < uzunluk)
                {
                    LCD_Karakter(s[indis]);
                }
                else
                {
                    LCD_Karakter(' ');
                }
            }

            bekle_ms(250);
        }
    }
}

int main(void)
{
    // Sistem saatini 40 MHz yap
    SysCtlClockSet(SYSCTL_SYSDIV_5 |
                   SYSCTL_USE_PLL |
                   SYSCTL_XTAL_16MHZ |
                   SYSCTL_OSC_MAIN);

    // GPIO Port B aktif et
    SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOB);

    while (!SysCtlPeripheralReady(SYSCTL_PERIPH_GPIOB))
    {
    }

    // LCD pinlerini cikis olarak ayarla
    GPIOPinTypeGPIOOutput(
        LCD_PORT,
        LCD_RS | LCD_E | LCD_DATA
    );

    // LCD'yi baslat
    LCD_Baslat();

    // Ad soyad ve ogrenci numarasi
    LCD_Ortala(1, "ALI E DERNEKOGLU");
    LCD_Ortala(2, "g200100027");

    // Imleci ac
    LCD_Komut(0x0E);
    bekle_ms(500);

    // Imleci kapat
    LCD_Komut(0x0C);
    bekle_ms(500);

    // Ekrani sola kaydir
    LCD_Komut(0x18);
    bekle_ms(500);

    // Ekrani saga kaydir
    LCD_Komut(0x1C);
    bekle_ms(1500);

    // 3 saniye sonra temizle
    LCD_Temizle();

    // Saga soldan kayan yazi
    LCD_Kaydir("MIKROISLEMCI");

    while (1)
    {
    }
}
