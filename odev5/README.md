# Ödev 5 – ADC Sensor Reading, LCD Display and UART Communication

The TM4C123GH6PM's **internal temperature sensor** is read with **ADC0 / sample sequencer 3**. The result is shown on the 16x2 LCD and sent once per second over UART0 to the `Odev5_ADC` Windows Forms application. No extra hardware or wiring is needed.

## 1. Files

```
odev5\
  odev5\                          CCS project (copied from odev4; build output not copied)
    main.c                        ADC0, Timer0A, UART0, command parser, LCD formatting   <- new
    lcd.c / lcd.h                 LCD driver from odev4, unchanged (RS=PB0 E=PB1 D4..D7=PB4..PB7)
    tm4c123gh6pm_startup_ccs.c    vector table: UART0IntHandler (21), Timer0AIntHandler (35)
    tm4c123gh6pm.cmd              linker command file (flash 0x0 256 KB, SRAM 0x20000000 32 KB)
  Odev5_ADC\                      SharpDevelop / .NET 4.0 Client Profile
    Odev5_ADC.sln
    Odev5_ADC\Odev5_ADC.csproj
    Odev5_ADC\MainForm.cs         UI (built in code) + serial port handling
    Odev5_ADC\SensorProtocol.cs   parsing of "ADC:1850,TEMP:32.5" (invariant culture)
    Odev5_ADC\TemperatureChart.cs GDI+ line chart, last 60 values
```

## 2. ADC configuration

| Item | Setting |
|---|---|
| Module / sequencer | ADC0, sample sequencer 3 (1 step, 1-entry FIFO) |
| Trigger | `ADC_TRIGGER_PROCESSOR`. Software starts each conversion with `ADCProcessorTrigger()`. |
| Step 0 | `ADC_CTL_TS \| ADC_CTL_IE \| ADC_CTL_END`: temperature sensor, set the completion flag, last step |
| Reference | `ADC_REF_INT` = internal 3.3 V (VDDA). This is the VREFP in the formula. |
| Completion | The raw flag is polled with `ADCIntStatus(..., false)` and cleared with `ADCIntClear()`. The NVIC interrupt is not used, because one conversion takes about 1 µs. |
| Result | `ADCSequenceDataGet()` reads the FIFO, then `& 0x0FFF` keeps the 12 bits (0–4095). |
| Settling | The first 8 conversions of each measurement are discarded. On the real board, these conversions taken right after the 1-second pause read about 20 codes (≈1.2 °C) too low. |
| Averaging | The next 8 conversions are averaged with rounding. |
| Schedule | Timer0A, periodic, load = 40 000 000 − 1, so it fires once per second. The ISR only sets `g_bMeasureDue`. |
| Where work happens | All ADC reads, LCD writes and UART transmission run in the main loop. |

**Which ADC value is shown:** the LCD `ADC:` field, the UART `ADC:` field and the C# app all show the **average of the 8 settled conversions**, rounded to an integer. The temperature is calculated from this same number, so `TEMP` can always be recalculated from `ADC`. The `RAW` command (or the **Read Raw** button) replies `RAW:<last single>,AVG:<average>,FIRST:<first discarded>`. FIRST shows how far off an unsettled conversion is.

## 3. Temperature conversion

From the TM4C123GH6PM datasheet, *Internal Temperature Sensor* section; TivaWare's `examples/peripherals/adc/temperature_sensor.c` uses the same formula:

```
TEMP = 147.5 − (75 × (VREFP − VREFN) × ADCCODE) / 4096        VREFP = 3.3 V, VREFN = 0 V
     = 147.5 − (247.5 × ADCCODE) / 4096                       [°C]
```

The firmware uses integer arithmetic in tenths of a degree, rounded to the nearest 0.1 °C:

```
TEMP_x10 = 1475 − (2475 × ADCCODE) / 4096
```

I compared this with the floating-point formula for all 4096 codes. The largest difference is 0.05 °C, which is just the rounding to one decimal place.

| Code | °C |
|---|---|
| 1800 | 38.7 |
| 2000 | 26.7 |
| 2442 | −0.1 (negative values are shown correctly) |

**Accuracy limits:**
- The sensor's own accuracy is several °C; the datasheet gives the exact figure. The display has 0.1 °C resolution, but that does not mean 0.1 °C accuracy.
- The formula assumes VDDA is exactly 3.3 V.
- The sensor measures the **silicon die temperature, not room temperature**. The die is usually a few degrees warmer than the air, because the CPU, regulator and USB interface heat the chip. It reacts to touching the chip or blowing on it.

## 4. UART protocol (115200, 8N1, no flow control)

Board → PC, once per second while streaming (streaming is **on after reset**):

```
ADC:1850,TEMP:32.5\r\n
```

PC → board. Each command ends with `\n`; `\r` is ignored, letter case doesn't matter and surrounding spaces are trimmed.

| Command | Reply |
|---|---|
| `START` | `OK START`, and automatic transmission is on |
| `STOP` | `OK STOP`, and automatic transmission is off. The LCD keeps updating every second. |
| `READ` | A new measurement is taken at once and sent as `ADC:...,TEMP:...` (works when stopped too) |
| `RAW` | `RAW:<last single>,AVG:<averaged value>,FIRST:<first discarded conversion>` |
| anything else | `ERR UNKNOWN_CMD` |
| line > 32 characters | `ERR LINE_TOO_LONG` |
| receive buffer overflow / framing error | `ERR RX_OVERFLOW` / `ERR RX_ERROR` |

After reset the board sends `READY Odev5 ADC - commands: START | STOP | READ | RAW`. If a conversion ever times out, the board sends `ERR ADC_TIMEOUT` and the LCD shows `ADC: HATA`.

## 5. LCD

```
+----------------+
|ADC: 1850       |    averaged 12-bit code
|TEMP: 35.7 C    |    die temperature, one decimal, negative values with '-'
+----------------+
```

- **No flicker:** each row is built as a full 16-character string and written only when it differs from what is already shown. The LCD is never cleared.
- **Old digits:** trailing spaces overwrite them when the number of digits changes.
- **At reset:** the LCD briefly shows `Odev5 ADC / Olcum basliyor` until the first measurement.

## 6. Build

**Firmware (CCS 21.0.1):** in CCS choose File → Import → *Code Composer Studio Projects* and select the `odev5\odev5` folder of this repository. Then right-click `odev5` → **Rebuild Project**. Expected result: `odev5\Debug\odev5.out` with 0 errors and 0 warnings. Settings carried over from odev4:
- TI ARM 20.2.7.LTS
- `PART_TM4C123GH6PM` and `TARGET_IS_TM4C123_RB1`
- TivaWare include path and `driverlib\ccs\Debug\driverlib.lib`
- no post-build `tiobj2bin` step

**C# (SharpDevelop 5.1):** open `Odev5_ADC\Odev5_ADC.sln` → Build (F8). Output: `Odev5_ADC\Odev5_ADC\bin\Debug\Odev5_ADC.exe`. A Release build is in `bin\Release\`.

## 7. Flashing and hardware test

1. Close `Odev4_UART` and any terminal program, so COM4 is free.
2. Set the LaunchPad power switch to DEBUG and plug in the DEBUG USB cable. In CCS select `odev5` → **Debug** (F5) → **Resume** (F8). Or end the debug session and press RESET.
3. **LCD:** shows `ADC: ~1800–2100` and `TEMP: ~25–45 C`. Both values change slightly about once per second.
4. **Start `Odev5_ADC.exe` → COM4 → Connect.** About once per second the log shows `RX: ADC:....,TEMP:..`. The large ADC and temperature values update, the chart gains one point per second, and the status reads "Receiving data".
5. **Check the values match:** the numbers in the app should equal the numbers on the LCD.
6. **Stop Streaming** → `RX: OK STOP`. The app gets no more lines and shows "No new data for N s" after 3 s, while the LCD **keeps updating**.
7. **Read Once** (while stopped) → exactly one measurement line, and the chart gets one point.
8. **Read Raw** → `RAW:x,AVG:y,FIRST:z`. x and y should differ only by noise, a few codes. z (unsettled) can be noticeably lower.
9. **Start Streaming** → `RX: OK START`, and the lines start arriving again.
10. **Invalid command check:** use PuTTY (COM4, 115200, Flow control None) and type `HELLO` then Ctrl+J. The reply is `ERR UNKNOWN_CMD`.
11. **Heat test:** put a finger on the TM4C123 chip (the large square IC in the middle) for 10–20 s. The temperature rises, the ADC code falls, and the chart shows it.
12. **Unplug test:** pull the USB cable while connected. The log shows `CONNECTION LOST`, the status turns red and the app keeps running. Reconnect, then Refresh → Connect.
13. **Long run:** leave it running for 10+ minutes. Measurements keep coming, the chart stays at 60 points and the log stays bounded.
