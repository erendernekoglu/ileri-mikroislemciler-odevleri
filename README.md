# İleri Mikroişlemciler Ödevleri

**Ad Soyad:** Ali Eren Dernekoğlu  
**Öğrenci No:** G200100027

Ödevler Tiva C LaunchPad (EK-TM4C123GXL, TM4C123GH6PM) kartı için Code Composer Studio ve TivaWare ile yazılmıştır. 4. ve 5. ödevlerin ayrıca C# Windows Forms ile yazılmış bilgisayar programları vardır.

## Ödevler

| Ödev | Konu | Kaynak kod |
|---|---|---|
| [Ödev 1](odev1) | 16x2 LCD: ad soyad ve öğrenci numarası, imleç ve ekran kaydırma komutları, kayan yazı | [blinky.c](odev1/blinky.c) |
| [Ödev 2](odev2) | LED yakıp söndürme; süre SW1 ile artar, SW2 ile azalır (100–2000 ms) | [blinky.c](odev2/blinky.c) |
| [Ödev 3](odev3) | Timer0A kesmesi ile LCD'de dijital saat | [blinky.c](odev3/blinky.c) |
| [Ödev 4](odev4) | Bilgisayardan UART ile saat ve mesaj gönderme, LCD'de gösterme | [Kart: main.c](odev4/odev4/main.c), [PC: MainForm.cs](odev4/Odev4_UART/Odev4_UART/MainForm.cs) |
| [Ödev 5](odev5) | ADC ile dahili sıcaklık sensörünü okuma, LCD'de ve bilgisayarda grafikle gösterme | [Kart: main.c](odev5/odev5/main.c), [PC: MainForm.cs](odev5/Odev5_ADC/Odev5_ADC/MainForm.cs) |
| [Bonus](bonus) | Ödev 2'deki sürenin LCD'de gösterilmesi | [blinky.c](bonus/blinky.c) |

Ödev 4 ve 5'in protokol, kurulum ve test ayrıntıları kendi klasörlerindeki README dosyalarındadır.

## Donanım bağlantıları

| LCD (HD44780, 4 bit) | Tiva C |
|---|---|
| RS | PB0 |
| E | PB1 |
| D4, D5, D6, D7 | PB4, PB5, PB6, PB7 |
| RW | GND |

- Ödev 2 ve bonus, kart üzerindeki kırmızı LED'i (PF1) ve SW1 (PF4), SW2 (PF0) butonlarını kullanır.
- Ödev 4 ve 5, kartın DEBUG USB portu üzerinden haberleşir: UART0, 115200 baud, 8N1.

## Derleme ve çalıştırma

Gerekenler:
- Code Composer Studio 21.0.1, TI ARM Compiler 20.2.7.LTS
- TivaWare 2.2.0.295
- C# programları için SharpDevelop 5.1 veya .NET Framework 4.x MSBuild

Kart projeleri:
1. CCS'de File → Import → Code Composer Studio Projects ile proje klasörünü seçin: `odev1`, `odev2`, `odev3`, `odev4/odev4`, `odev5/odev5` veya `bonus`.
2. Rebuild Project ile derleyin.
3. Debug ile karta yükleyin, Resume ile çalıştırın.

Bilgisayar programları: `Odev4_UART.sln` veya `Odev5_ADC.sln` dosyasını açıp derleyin. Programda "Stellaris Virtual Serial Port" COM portunu seçip Connect'e basın.

## Hazır derlenmiş dosyalar

[hazir-dosyalar](hazir-dosyalar) klasöründe karta yüklenebilecek `.out` dosyaları ve bilgisayar programlarının `.exe` dosyaları vardır.
