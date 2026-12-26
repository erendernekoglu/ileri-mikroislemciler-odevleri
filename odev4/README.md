# Ödev 4 – UART Communication Between Windows PC and Tiva C

## 1. Files

```
Odev4_UART\                         C# Windows Forms (SharpDevelop 5.1, .NET 4.0 Client Profile)
  Odev4_UART.sln
  Odev4_UART\Odev4_UART.csproj
  Odev4_UART\Program.cs             entry point
  Odev4_UART\MainForm.cs            whole UI (built in code, no Designer file) + serial logic
  Odev4_UART\Properties\AssemblyInfo.cs
  Odev4_UART\app.config

odev4\                              Firmware (CCS 21.0.1, TI ARM 20.2.7.LTS, TivaWare 2.2.0.295)
  main.c                            clock, UART0, Timer0A, ring buffer, command parser, display
  lcd.c / lcd.h                     HD44780 4-bit driver (RS=PB0, E=PB1, D4..D7=PB4..PB7, RW=GND)
  tm4c123gh6pm_startup_ccs.c        CCS startup file with UART0IntHandler and Timer0AIntHandler in the vector table
  tm4c123gh6pm.cmd                  linker command file (CCS default for TM4C123GH6PM)
```

## 2. Protocol

PC → Tiva, one command per line, terminated with `\n` (`\r` is ignored):

| Command | Effect |
|---|---|
| `TIME:HH:MM:SS` | Sets the software clock (00:00:00 to 23:59:59). The 1-second period restarts at that moment. |
| `TEXT:<message>` | Shows the message on LCD row 2. |
| `TEXT:` | Clears LCD row 2. |

Tiva → PC replies (shown as `RX:` lines in the program's log):
`READY ...` (after reset), `OK TIME 15:30:45`, `OK TEXT MERHABA`, `OK TEXT TRUNCATED <first 16>`,
`ERR BAD_TIME`, `ERR UNKNOWN_CMD`, `ERR LINE_TOO_LONG` (line longer than 64 characters),
`ERR RX_OVERFLOW` (256-byte receive buffer full), `ERR RX_ERROR` (framing/parity/break/overrun error).
After any RX error the firmware throws away the pending data and starts listening again at the next `\n`.

**Long messages:** the PC text box accepts at most 16 characters. If a longer `TEXT:` still arrives (for example from a terminal program), the firmware shows the first 16 characters and replies `OK TEXT TRUNCATED ...`.

**Turkish characters:** the HD44780 character ROM has no Turkish letters. The PC converts
ç→c, ğ→g, ı→i, İ→I, ö→o, ş→s, ü→u (and their capitals) before sending, and logs the conversion. Any other non-ASCII character becomes `?`. `\` and `~` also become `?`, because the LCD shows them as ¥ and →. The firmware applies the same filter as a safety net.

## 3. LCD layout: time and text

```
+----------------+
|    15:30:45    |   row 1: software clock, redrawn every second
|MERHABA         |   row 2: last TEXT message
+----------------+
```

The clock and the message are on separate rows, so a message never hides the clock. There is no mode to switch out of: row 1 always shows the time and keeps counting. `TEXT:` (the **Clear LCD Message** button) blanks row 2 and leaves only the clock. After reset the clock starts at `00:00:00` and row 2 shows `Odev4 UART Hazir` until a `TIME` or `TEXT` command arrives.

## 4. Build the Windows application (SharpDevelop 5.1)

1. File → Open → Project/Solution → `Odev4_UART\Odev4_UART.sln`.
2. Build → Build Solution (F8). Output: `Odev4_UART\Odev4_UART\bin\Debug\Odev4_UART.exe`.
3. Run with F5.

Don't add a `MainForm.Designer.cs`. The form is built in code by `BuildUi()`, so the project has no `InitializeComponent` method that could be duplicated. Edit the layout in `MainForm.cs`.

## 5. Build the firmware (Code Composer Studio 21)

1. In CCS choose File → Import → *Code Composer Studio Projects* and select the `odev4\odev4` folder of this repository.
2. Right-click `odev4` → **Rebuild Project**. It should finish with no errors.

The project settings already contain the TivaWare 2.2.0.295 include path and library, and the `PART_TM4C123GH6PM` symbol. TivaWare must be installed and known to CCS.

Make sure only one startup file and one `main()` are in the project. A second startup file causes "duplicate symbol g_pfnVectors".

## 6. Flash the board

1. Set the LaunchPad power switch to **DEBUG** and plug the USB cable into the **DEBUG** micro-USB port (next to the switch).
2. In CCS, press **Debug** (F11). CCS erases and programs the flash, then stops at `main`.
3. Press **Resume** (F8) to run. Or end the debug session and press the board's **RESET** button. The program stays in flash and runs at every power-up.

## 7. Find the COM port

Device Manager (Win+X → Device Manager) → **Ports (COM & LPT)** → **Stellaris Virtual Serial Port (COMn)**. Use that `COMn`.
If the board appears under *Other devices* with a yellow warning sign, the ICDI driver is missing. Install it from the CCS installation (`C:\ti\ccs2101\ccs\ccs_base\emulation\windows\icdi_drivers`, or TI's "Stellaris ICDI Drivers" package) and choose *Update driver → Browse my computer*.

## 8. End-to-end test

1. Flash the firmware. The LCD shows `00:00:00` (counting) and `Odev4 UART Hazir`.
2. Start `Odev4_UART.exe` → **Refresh** → choose the Stellaris COMn → **Connect**. The status turns green. (The `READY` line is only seen if the board resets while connected. Press RESET to check it.)
3. Type `15:30:45` → **Send Time**. Log: `TX: TIME:15:30:45`, `RX: OK TIME 15:30:45`. LCD row 1: `15:30:45`, then 15:30:46, 15:30:47, ...
4. Type `MERHABA` → **Send Message**. Log: `RX: OK TEXT MERHABA`. Row 2: `MERHABA`, and the clock keeps running on row 1.
5. **Send PC Time**: row 1 jumps to the PC's current time.
6. Type `Günaydın Çağrı` → Send. The log shows the conversion. LCD: `Gunaydin Cagri`.
7. **Clear LCD Message**: row 2 goes blank and the clock keeps running.
8. Type `25:00:00` → Send Time. The program rejects it and nothing is sent.
9. Click Send Message quickly ~20 times. Every command gets an `OK` reply, and the LCD stays clean.
10. Pull the USB cable while connected. Within ~1 s the log shows `CONNECTION LOST` and the status turns red, with no crash. Plug it back in, wait a few seconds, then **Refresh** → **Connect**.
11. Close the program while connected. The port is released, so a terminal program (PuTTY) can open it right afterwards.

Optional firmware-only checks with PuTTY (Serial, COMn, 115200, Flow control: None). Type the line and press **Ctrl+J** to send `\n`:
`TIME:99:00:00` → `ERR BAD_TIME`, `HELLO` → `ERR UNKNOWN_CMD`, `TEXT:12345678901234567890` → `OK TEXT TRUNCATED 1234567890123456`.

## 9. Notes and troubleshooting

- **Pin conflicts:** none. UART0 uses PA0/PA1, and the LCD uses port B as before. On the LaunchPad, PB6/PB7 are also connected to PD0/PD1 through 0 Ω resistors R9/R10. The firmware never configures port D, so those pins stay as inputs and don't interfere.
- **"Port in use" error:** close the CCS terminal, PuTTY or any other program using the COM port.
- **LCD shows black boxes or nothing:** adjust the contrast potentiometer, and check 5 V/GND and the wiring. The firmware waits 50 ms at power-up before initialising the LCD.
- **Clock accuracy:** it follows the LaunchPad's 16 MHz crystal (40 MHz PLL), so expect a few seconds of drift per day at most.
- Interrupt handlers only copy bytes into a 256-byte ring buffer or increment the clock. All LCD writes happen in the main loop.
