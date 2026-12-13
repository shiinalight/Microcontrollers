# Microcontrollers – TM4C1294 Labs

Bare-metal C labs on the **TI TM4C1294NCPDT** (ARM Cortex-M4F) LaunchPad, written in Code Composer Studio with direct register access.
Part of the Microcontrollers course at HAW Hamburg, Information Engineering.

| Lab | What it does | Concepts |
|---|---|---|
| [Lab 1 – GPIO, Keypad & BCD Display](Lab1) | Scans a 4×4 hex keypad, detects multiple key presses and shows the key on a 7-segment display | GPIO configuration (DIR, DEN, DATA), matrix scanning, debouncing |
| [Lab 2 – Ultrasonic Sensor and LED Pendulum](Lab%202%20ultrasonic%20sensor%20and%20LED%20pendulum) | Triggers an HC-SR04 sensor, measures the echo time, computes distance and shows it on an LED pendulum | Timer0 signal generation and timing, GPIO, checking signals on an oscilloscope |
| [Lab 3 – Interrupt-Based Distance Measurement](Lab%203%20interrupt%20based%20distance%20measurement) | Rebuilds Lab 2 without any polling: timers and GPIO edges trigger ISRs, and the distance is written into the air by the LED pendulum | NVIC, timer and GPIO edge interrupts, vector table, `volatile` data sharing, double buffering |
| [Lab 4 – UART Communication](Lab%204%20UART%20communication) | Talks to a PC terminal over UART6, reads text lines and decodes `led+2`-style commands to switch LEDs | UART frames, baud-rate divisor, parity and stop bits, pin muxing, string parsing |

Each lab folder has its own README with wiring, pin configuration and code explanation.

— Nooshin Pourkamali
