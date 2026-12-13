# Lab 4 – UART Communication with the PC

In this lab the microcontroller talks to a PC over a serial **UART** connection. First a single character is sent to a terminal program, then different baud rates and frame formats are tested, then the board reads complete text lines from the keyboard, and finally it interprets them as commands that switch LEDs on and off.

Board: TI TM4C1294NCPDT (ARM Cortex-M4F) at 16 MHz, bare-metal C with direct register access in Code Composer Studio. Terminal program: PuTTY.

![UART setup: TM4C1294 board, RS-232 level converter and oscilloscope probes on TD and RD](assets/uart_setup.jpg)

---

## Tasks

| Task | What it does | Folder |
|---|---|---|
| 1 | Send `'H'` continuously at 115200 bit/s 8N1, then test 3 other baud rates and formats | [`task1_uart_test`](task1_uart_test) |
| 2 | Show a prompt, read a line from the PC into a `char` array, print it with `printf()` | [`task2_receive_string`](task2_receive_string) |
| 3 | Decode `led <+\|-><0..3>` and switch the LEDs on Port M | [`task3_led_commands`](task3_led_commands) |

---

## Hardware

| Signal | Pin | Function |
|---|---|---|
| U6Tx | PP1 | data from the microcontroller to the PC |
| U6Rx | PP0 | data from the PC to the microcontroller |
| LEDs | PM0–PM3 | switched by the commands of task 3 |

The microcontroller works with **3.3 V logic levels** (TTL/CMOS). A PC COM port uses **RS-232 levels** (about ±12 V, inverted logic). The green adapter board in the photo contains an RS-232 driver/receiver that converts between the two. It connects to the PC through a null-modem cable, which crosses TX and RX so that the transmitter of one side reaches the receiver of the other.

The oscilloscope probes sit on TD and RD of the adapter, so every character can be seen as a bit pattern on the screen.

---

## How a UART frame looks

UART is **asynchronous**: there is no clock line. Both sides agree on the baud rate and the frame format beforehand. The line idles HIGH, a frame starts with a LOW start bit, the data bits follow **LSB first**, then an optional parity bit and the stop bit(s).

Example: `'H'` = `0x48` = `0100 1000`, 8N1, 115200 bit/s (one bit = 8.68 µs):

```text
bit:    idle | start | D0 D1 D2 D3 D4 D5 D6 D7 | stop | idle
level:   1   |   0   |  0  0  0  1  0  0  1  0 |  1   |  1
```

10 bits per character → 115200 / 10 = 11 520 characters per second at most.

---

## UART registers

| Register | Datasheet | Function | Used value |
|---|---|---|---|
| `SYSCTL_RCGCUART_R` | p. 388 | clock gating per UART | bit 6 → UART6 |
| `UARTx_CTL_R` | p. 1188 | UARTEN (bit 0), TXE (bit 8), RXE (bit 9) | `0x0301` |
| `UARTx_IBRD_R` | p. 1184 | integer part of the baud-rate divisor | e.g. `8` |
| `UARTx_FBRD_R` | p. 1185 | fractional part (6 bits) | e.g. `44` |
| `UARTx_LCRH_R` | p. 1186 | word length, parity, stop bits, FIFO | e.g. `0x60` |
| `UARTx_FR_R` | p. 1180 | flags: TXFF (bit 5), RXFE (bit 4) | polled |
| `UARTx_DR_R` | p. 1175 | data register (write = send, read = receive) | |
| `GPIO_PORTx_AFSEL_R` | p. 770 | switch the pin to its alternate function | PP0, PP1 |
| `GPIO_PORTx_PCTL_R` | p. 770 | select which alternate function | `0x11` → U6Rx, U6Tx |

Configuration order matters: switch on the clock, **disable the UART** (`UARTEN = 0`), write IBRD and FBRD, then LCRH (writing LCRH latches the divisor), then enable again.

### Baud-rate divisor

```text
BRD  = f_clk / (16 · baud)          (the UART samples every bit 16 times)
IBRD = integer part of BRD
FBRD = round(fraction · 64)
```

115200 bit/s: BRD = 16 000 000 / (16 · 115200) = 8.6806 → IBRD = 8, FBRD = round(0.6806 · 64) = 44.

### Line control `UARTLCRH`

| Bits | Name | Meaning |
|---|---|---|
| 6:5 | WLEN | 00 = 5, 01 = 6, 10 = 7, 11 = 8 data bits |
| 4 | FEN | FIFO on/off |
| 3 | STP2 | 1 = two stop bits |
| 2 | EPS | 1 = even parity, 0 = odd parity |
| 1 | PEN | 1 = parity enabled |

---

## Task 1 – Testing the connection and different formats

The program from the lab sheet sends `'H'` in an endless loop. Once `HHHHH…` appears in PuTTY, transmitter, pin muxing, baud rate and cable are all correct.

For task 1.3 the same program is used with different settings. They are selected with `#define UART_CONFIG` in [`task1_uart_test/main.c`](task1_uart_test/main.c). The PuTTY settings (speed, data bits, parity, stop bits) must be changed to match each time.

| | Data | Baud | Format | BRD | IBRD | FBRD | LCRH |
|---|---|---|---|---|---|---|---|
| Listing 1 | `'H'` | 115200 | 8N1 | 8.6806 | 8 | 44 | `0x60` = WLEN 11 |
| a) | `'X'` | 9600 | 7E1 | 104.1667 | 104 | 11 | `0x46` = WLEN 10 + EPS + PEN |
| b) | `'a'` | 38400 | 8O1 | 26.0417 | 26 | 3 | `0x62` = WLEN 11 + PEN |
| c) | `0x3B` | 4800 | 7N2 | 208.3333 | 208 | 21 | `0x48` = WLEN 10 + STP2 |

Parity bit for each case (the parity bit makes the total number of 1s even or odd):

- a) `'X'` = `0x58` → 7 bits `101 1000`, three 1s → even parity bit = **1**
- b) `'a'` = `0x61` → `0110 0001`, three 1s → odd parity bit = **0**
- c) `0x3B` = `011 1011` fits into 7 data bits; no parity, but two stop bits. In the terminal it appears as `;`.

If the terminal and the microcontroller do not use the same settings, the terminal shows wrong characters or nothing at all – a quick way to see that the format really changed.

---

## Task 2 – Receiving a string

Program flow ([`task2_receive_string/main.c`](task2_receive_string/main.c)):

```text
┌──► send "\r\n>"                  (CR, LF, prompt)
│      │
│      ▼
│    wait until RXFE = 0           (a character arrived)
│    read UART6_DR_R, echo it back
│      │
│      ├── '\r' received?           ──► buffer[i] = '\0'
│      ├── MAXSIZE-1 chars stored?  ──► buffer[i] = '\0'
│      └── otherwise store, i++ and read the next character
│      │
│      ▼
│    printf("Received: %s\n", buffer)
└──────┘
```

Requirements and where they are met:

| # | Requirement | Implementation |
|---|---|---|
| 1 | Prompt `\r`, `\n`, `>` on every new line | `uart_out_string("\r\n>")` |
| 2 | Poll UART6 Rx continuously | `while (UART6_FR_R & 0x10)` in `uart_in_char()` |
| 3 | Store the characters in a `char` array | `char buffer[MAXSIZE]` |
| 4 | Array size as a macro, 10–50 | `#define MAXSIZE 32` |
| 5 | End with `\0` at `\r` or after MAXSIZE−1 chars | `read_line()` |
| 6 | Output with `printf()` | in `main` |
| 7 | Start again with a new prompt | `while (1)` loop |

Three details:

- **Echo:** PuTTY does not show typed characters by itself, so every received character is sent straight back.
- **Where does `printf()` go?** In CCS, `printf()` writes to the CCS console through the debug connection, not over UART6. So the terminal shows what was typed, and the CCS console shows what the microcontroller actually stored – a direct check that the buffer and the `'\0'` are correct.
- The last array element is always kept free for `'\0'`. Without the terminator, `printf("%s")` would keep reading past the end of the array.

---

## Task 3 – Decoding LED commands

Syntax: `led <+|-><0|1|2|3>`

| Command | Effect |
|---|---|
| `led+0` … `led+3` | switch LED PM0 … PM3 **on** |
| `led-0` … `led-3` | switch LED PM0 … PM3 **off** |

> The table on the lab sheet mixes up "on" and "off" in some rows (e.g. `led+2` → "turn off"). I followed the rule from the syntax definition: `+` always switches on, `-` always switches off.

The syntax line on the sheet has a space after `led`, while the command table has none, so the decoder accepts **both** `led+2` and `led +2`.

`decode_command()` ([`task3_led_commands/main.c`](task3_led_commands/main.c)) checks the string character by character and stops at the first error:

```text
"led"  →  optional ' '  →  '+' or '-'  →  '0'..'3'  →  '\0'
  │            │              │               │          │
 else       (skip)          else            else       else
ignore                     ignore          ignore     ignore
```

Only a completely valid command changes the LEDs. Invalid input such as `led+4`, `led*1`, `led+12` or `LED+1` is ignored. The pin is changed with a mask, so the other LEDs keep their state:

```c
uint32_t mask = 1u << (digit - '0');     // '2' -> 0b0100 -> PM2
GPIO_PORTM_DATA_R |=  mask;              // on
GPIO_PORTM_DATA_R &= ~mask;              // off
```

Every line is still printed with `printf()`, together with the result:

```text
Received: "led+2" -> executed
Received: "led 5" -> ignored (invalid syntax)
```

---

## Debugging notes

| Symptom | Likely cause |
|---|---|
| Nothing in PuTTY, prompt missing | Tx not configured: TXE, AFSEL or PCTL of PP1 wrong, or wrong COM port |
| Program stuck in `FaultISR()` | a register was written before its peripheral clock was ready |
| Strange characters in PuTTY | baud rate or frame format do not match the terminal settings |
| Array is never filled | Rx not enabled (RXE), PP0 not connected, or wrong flag checked in `UART6_FR_R` |
| `printf()` shows garbage after the text | string not terminated with `'\0'` |

The oscilloscope on TD/RD helps here: if the bits are on the wire but PuTTY shows nothing, the problem is on the PC side; if the line stays idle, the problem is in the microcontroller configuration.

---

## Files

```text
Lab 4 UART communication/
├── README.md
├── task1_uart_test/main.c          'H' test + 3 baud rate / format settings
├── task2_receive_string/main.c     prompt, receive a line, printf
├── task3_led_commands/main.c       command decoder for the LEDs
├── tm4c1294ncpdt_startup_ccs.c     default startup file (no interrupts used)
├── tm4c1294ncpdt.cmd               linker command file
├── targetConfigs/                  debugger target configuration
└── assets/                         photo of the setup
```

## How to run

1. Create a CCS project for the TM4C1294NCPDT and copy the `main.c` of one task into it.
2. Connect PP1 → TD and PP0 → RD of the RS-232 adapter, and the adapter to the PC.
3. Open PuTTY: connection type *Serial*, the COM port from the Device Manager, 115200 bit/s, 8 data bits, no parity, 1 stop bit, no flow control.
4. Build and flash, then type into PuTTY and watch the CCS console.

---

## What I learned

- How an asynchronous serial frame is built and why both sides need the same settings
- Calculating the integer and fractional baud-rate divisor
- Configuring frame formats with `UARTLCRH` (data bits, parity, stop bits)
- Routing a peripheral to a pin with `AFSEL` and `PCTL`
- Polling the `UARTFR` flags for sending and receiving
- Building and terminating C strings safely, and parsing them as commands
- The difference between TTL and RS-232 signal levels

---

**Author:** Nooshin Pourkamali
