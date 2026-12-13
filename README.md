# Microcontrollers – TM4C1294 Labs

Bare-metal C labs on the **TI TM4C1294NCPDT** (ARM Cortex-M4F) LaunchPad, written in Code Composer Studio with direct register access.
Part of the Microcontrollers course at HAW Hamburg, Information Engineering.

| Lab | What it does | Concepts |
|---|---|---|
| [Lab 1 – GPIO, Keypad & BCD Display](Lab1) | Scans a 4×4 hex keypad, detects multiple key presses and shows the key on a 7-segment display | GPIO configuration (DIR, DEN, DATA), matrix scanning, debouncing |
| [Lab 2 – Ultrasonic Sensor and LED Pendulum](Lab%202%20ultrasonic%20sensor%20and%20LED%20pendulum) | Triggers an HC-SR04 sensor, measures the echo time, computes distance and shows it on an LED pendulum | Timer0 signal generation and timing, GPIO, checking signals on an oscilloscope |

Each lab folder has its own README with wiring, pin configuration and code explanation.

— Nooshin Pourkamali
