# Lab 3 – Interrupt-Based Distance Measurement (NVIC)

In Lab 2 the ultrasonic distance measurement worked, but the CPU spent almost all of its time waiting: waiting for the timer flag, waiting for the echo to go HIGH, waiting for it to go LOW again. In this lab the same system is rebuilt so that **the CPU never waits**. Timers and GPIO edges raise interrupts, the **Nested Vectored Interrupt Controller (NVIC)** calls the matching interrupt service routine (ISR), and the main loop stays free.

Board: TI TM4C1294NCPDT (ARM Cortex-M4F) at 16 MHz, programmed bare-metal with direct register access in Code Composer Studio.

![Lab setup with the TM4C1294 board and the HC-SR04 ultrasonic sensor](assets/lab_setup.jpg)

---

## Tasks

| Task | Requirement | How it is solved |
|---|---|---|
| 1.1 Step 1 | Trigger the measurement from the ISR of a periodic timer | Timer0A, periodic, 60 ms |
| 1.1 Step 2 | Check the trigger signal on the oscilloscope | PD0 probed on the oscilloscope |
| 1.1 Step 3 | Measure the echo with another timer, started and stopped by the GPIO interrupt (both edges) | PD1 interrupt on both edges, Timer2A as stopwatch |
| 1.1 Step 4 | Store the result in a `volatile` global and print it in `main` | `echo_ticks` + `new_measurement` flag, `printf` only in `main` |
| 1.2 | Show the measurement on the LED pendulum, interrupt-based | L/R signal interrupt on PL0 + Timer3A for the LED columns |

---

## Hardware and pins

| Pin | Direction | Function |
|---|---|---|
| PD0 | out | HC-SR04 Trigger |
| PD1 | in, interrupt on both edges | HC-SR04 Echo |
| PL0 | in, interrupt on both edges | LED pendulum L/R signal (reversal points) |
| PM0–PM7 | out | 8 LEDs of the pendulum |

Hardware: TM4C1294 LaunchPad on the HAW lab board, HC-SR04 ultrasonic sensor module, "Swinging LED" pendulum, Tektronix MSO 2024 oscilloscope.

![Sensor module wired to the lab board: Vcc, GND, Trigger and Echo](assets/sensor_wiring.jpg)

---

## Polling vs. interrupts

| | Lab 2 (polling) | Lab 3 (interrupts) |
|---|---|---|
| Trigger pulse | `sleep()` busy-waits on `TIMER0_RIS_R` | Timer0A + Timer1A interrupts set and clear the pin |
| Echo start/end | `while` loops read the echo pin | GPIO edge interrupt reacts to each edge |
| CPU during a measurement | blocked for up to ~25 ms | free, only short ISR bursts |
| Pendulum + sensor together | hard, one blocks the other | both run in parallel |

The key idea: the hardware detects the events (timer time-out, signal edge) by itself. The software only describes **what to do when** the event happens.

---

## Program architecture

```text
        Timer0A (periodic, 60 ms)
               │ time-out IRQ 19
               ▼
     Timer0A_Handler: PD0 = HIGH, start Timer1A
               │
        Timer1A (one-shot, 10 µs)
               │ time-out IRQ 21
               ▼
     Timer1A_Handler: PD0 = LOW  ──► sensor sends 40 kHz burst
                                       │
                         Echo PD1 rises│        Echo PD1 falls
                                       ▼                │
     GPIOD_Handler (IRQ 3): reset + start Timer2A       │
                                                        ▼
     GPIOD_Handler (IRQ 3): stop Timer2A, echo_ticks = TAV, new_measurement = true
                                                        │
                                                        ▼
     main(): ticks → cm, printf(), render digits into the frame buffer

     Pendulum L/R edge on PL0 (IRQ 53) ──► GPIOL_Handler: start a sweep with Timer3A
     Timer3A (periodic, 2 ms, IRQ 35)  ──► Timer3A_Handler: output the next LED column
```

### Signal timing

```text
Timer0A IRQ    ▼                                          ▼   (every 60 ms)
PD0 Trigger  __|‾|________________________________________|‾|__   (10 µs HIGH)
PD1 Echo     _________|‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾|_____________________________
                      ▲ start Timer2A    ▲ stop Timer2A, read TAV
                      └── echo width = round trip of the sound ──┘
```

---

## Timer configuration

All timers run in 32-bit mode (`CFG = 0x00`) from the 16 MHz clock, so **1 tick = 62.5 ns** and **16 ticks = 1 µs**.

| Timer | Mode (`TAMR`) | Load value (`TAILR`) | Period | Purpose |
|---|---|---|---|---|
| Timer0A | `0x02` periodic, count down | 16 000 · 60 − 1 = 959 999 | 60 ms | starts each measurement |
| Timer1A | `0x01` one-shot, count down | 16 · 10 − 1 = 159 | 10 µs | width of the trigger pulse |
| Timer2A | `0x11` one-shot, **count up** (`TACDIR`) | `0xFFFFFFFF` | — | stopwatch for the echo, no interrupt |
| Timer3A | `0x02` periodic, count down | 16 · 2000 − 1 = 31 999 | 2 ms | one LED column of the pendulum |

Why 60 ms? The HC-SR04 datasheet recommends at least 60 ms between measurements, so a late echo from the previous burst cannot be mistaken for the current one.

Why does Timer2 count up? Then `TIMER2_TAV_R` directly contains the elapsed ticks. With a count-down timer the result would have to be computed as `start − TAV`, as in Lab 2.

---

## Interrupt setup – the 3 levels

An interrupt only reaches the CPU when it is enabled at every level:

1. **Peripheral** – the event must be allowed to raise an interrupt in the peripheral's mask register.
   ```c
   TIMER0_IMR_R    |= 0x01;      // time-out interrupt of Timer0A
   GPIO_PORTD_AHB_IM_R |= ECHO_PIN;   // interrupt of pin PD1
   ```
2. **NVIC** – the interrupt number must be enabled. `NVIC_EN0_R` holds IRQ 0–31, `NVIC_EN1_R` holds IRQ 32–63 (datasheet table 2-9):

   | Source | IRQ | Register | Bit |
   |---|---|---|---|
   | GPIO Port D | 3 | `NVIC_EN0_R` | 3 |
   | Timer0A | 19 | `NVIC_EN0_R` | 19 |
   | Timer1A | 21 | `NVIC_EN0_R` | 21 |
   | Timer3A | 35 | `NVIC_EN1_R` | 35 − 32 = 3 |
   | GPIO Port L | 53 | `NVIC_EN1_R` | 53 − 32 = 21 |

3. **Vector table** – the NVIC jumps to the address stored in the vector table. In `tm4c1294ncpdt_startup_ccs.c` every used `IntDefaultHandler` entry is replaced by the name of my ISR, and the ISR is declared `extern`:

   ```c
   extern void GPIOD_Handler(void);
   extern void Timer0A_Handler(void);
   ...
       GPIOD_Handler,                          // GPIO Port D
   ...
       Timer0A_Handler,                        // Timer 0 subtimer A
   ```
   If this step is forgotten, the interrupt ends in `IntDefaultHandler`, which is an endless loop – the program seems to freeze.

### GPIO interrupt on both edges

```c
GPIO_PORTD_AHB_IM_R  &= ~ECHO_PIN;   // mask while configuring (no false interrupt)
GPIO_PORTD_AHB_IS_R  &= ~ECHO_PIN;   // IS  = 0 -> edge sensitive
GPIO_PORTD_AHB_IBE_R |=  ECHO_PIN;   // IBE = 1 -> both edges (IEV is then ignored)
GPIO_PORTD_AHB_ICR_R  =  ECHO_PIN;   // clear old events
GPIO_PORTD_AHB_IM_R  |=  ECHO_PIN;   // unmask
```

Both edges call the same ISR, so the ISR reads the pin level to find out which edge it was: HIGH → rising edge, LOW → falling edge.

---

## Rules for the ISRs

- **Clear the interrupt flag first** (`ICR`). If the flag stays set, the NVIC calls the ISR again immediately after it returns.
- **Keep ISRs short** and call no functions. `printf()` takes milliseconds and is not safe inside an ISR.
- **Share data through `volatile` globals.** Without `volatile` the compiler may keep `new_measurement` in a register inside the `while(1)` loop and never see the change made by the ISR.
- The ISR only sets a flag (`new_measurement = true`), `main` does the slow work. This is the typical *flag + main loop* pattern.

---

## Distance calculation

Sound travels about 343 m/s = 0.0343 cm/µs. The echo pulse covers the way to the object **and back**:

```text
distance [cm] = t_echo [µs] · 0.0343 / 2  =  t_echo [µs] / 58.3
t_echo [µs]   = ticks / 16

=> distance [cm] = ticks / (16 · 58) = ticks / 928
```

Example: an echo of 4640 ticks = 290 µs → 5.0 cm. The CCS console output has this form:

```text
Echo: 4640 ticks = 290 us, distance: 5.0 cm
```

---

## LED pendulum (task 1.2)

The pendulum is a swinging arm with 8 LEDs. When an LED column is switched quickly while the arm moves, the eye sees a picture in the air (persistence of vision). The pendulum gives an **L/R signal** that changes level at each reversal point:

- rising edge → left reversal point
- falling edge → right reversal point

![The Swinging LED pendulum (left) connected to Port M and the L/R signal](assets/led_pendulum_setup.jpg)

Interrupt-based solution:

1. **`GPIOL_Handler`** (PL0, both edges) runs at every reversal point. It resets the column counter, remembers the swing direction and starts Timer3A.
2. **`Timer3A_Handler`** runs every 2 ms and writes the next column to `GPIO_PORTM_DATA_R`. The first `LEAD_COLUMNS` columns stay dark so the text appears in the middle of the swing. After the last column it switches off the LEDs and stops Timer3A until the next reversal point.
3. On the way back the columns are output in **reverse order** – otherwise the digits would appear mirrored.
4. **`main`** converts the distance to whole centimetres and renders the digits with a 5×7 font into a frame buffer.

The frame buffer is **double-buffered**: `main` writes into the buffer that is not being shown and then switches `front`. The L/R ISR latches `front` at the start of each sweep, so a sweep never shows half of an old and half of a new number.

`COLUMN_PERIOD_US` and `LEAD_COLUMNS` depend on the swing speed of the pendulum and are tuned on the real hardware.

---

## Oscilloscope verification

The trigger pin PD0 was checked on the oscilloscope (task 1.1, step 2). The expected picture is a 10 µs HIGH pulse every 60 ms. Useful settings: single-shot trigger on the rising edge of PD0, horizontal scale ~5 µs/div for the pulse width, then ~20 ms/div to see the 60 ms period.

![Oscilloscope while probing the board](assets/oscilloscope_probe.jpg)

In this capture the scope shows only noise in the mV range (50 mV/div, autoset), no trigger pulses. A 3.3 V pulse would fill the screen at this scale. A picture like this means the probe or its ground clip is not on the signal yet, or the trigger timer is not running – a good first check before debugging the code.

---

## Debugging notes

| Problem | Cause | Fix |
|---|---|---|
| Program hangs in `IntDefaultHandler` | ISR not entered in the vector table | replace the entry in the startup file + `extern` declaration |
| Program ends in `FaultISR` | register access before the peripheral clock was ready | enable `RCGC…` and wait for `PR…` first |
| ISR is called again and again | interrupt flag not cleared | write `ICR` at the start of every ISR |
| `main` never sees the new value | shared variable not `volatile` | declare ISR/main variables `volatile` |
| Port D registers have no effect | Port D is only on the AHB bus on the TM4C1294 | use `GPIO_PORTD_AHB_…` registers |
| Trigger pulse much shorter than 10 µs | one-shot timer restarted with `TAV = 0` → immediate time-out | reload `TAV` with `TAILR` before restarting |

---

## Files

```text
Lab 3 interrupt based distance measurement/
├── README.md
├── main.c                          all configuration, ISRs and main loop
├── tm4c1294ncpdt_startup_ccs.c     vector table with my ISRs entered
├── tm4c1294ncpdt.cmd               linker command file
├── targetConfigs/                  debugger target configuration
└── assets/                         photos of the setup
```

## How to run

1. Create a CCS project for the TM4C1294NCPDT (or copy the default project).
2. Replace `main.c` and `tm4c1294ncpdt_startup_ccs.c` with the files from this folder.
3. Wire the sensor (PD0, PD1, 5 V, GND) and the pendulum (PM0–PM7, L/R → PL0).
4. Build, flash and open the CCS console to see the measured distance.

---

## What I learned

- How the NVIC works and the three levels needed to get an interrupt to the CPU
- Configuring GPIO edge interrupts (IS, IBE, IEV, IM, ICR) and timer time-out interrupts
- Using several timers together: periodic, one-shot and count-up stopwatch
- Writing short, safe ISRs and passing data to `main` through `volatile` flags
- Synchronising an output with an external signal (pendulum reversal points)
- Why interrupt-driven design scales better than polling once several tasks run at the same time

---

**Author:** Nooshin Pourkamali
