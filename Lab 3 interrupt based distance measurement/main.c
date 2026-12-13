/**
 * Microcontroller Lab 3 - Nested Vectored Interrupt Controller (NVIC)
 * Interrupt-based ultrasonic distance measurement + LED pendulum display
 *
 * Board:  TI TM4C1294NCPDT (ARM Cortex-M4F), 16 MHz internal oscillator
 * Author: Nooshin Pourkamali
 *
 * Everything time-critical runs in interrupt service routines (ISRs).
 * There is no busy-waiting or polling of timer/GPIO flags anywhere:
 *
 *   Timer0A  (periodic, 60 ms)    -> starts a measurement: trigger pin HIGH, arms Timer1A
 *   Timer1A  (one-shot, 10 us)    -> ends the trigger pulse: trigger pin LOW
 *   GPIO D   (PD1, both edges)    -> rising edge starts Timer2A, falling edge stops it
 *   Timer2A  (counts up, no IRQ)  -> stopwatch for the echo pulse width
 *   GPIO L   (PL0, both edges)    -> pendulum reached a reversal point: start a new sweep
 *   Timer3A  (periodic, 2 ms)     -> outputs the next LED column of the sweep
 *
 * main() only does the slow work: converting ticks to cm, printf(), and
 * rendering the distance as digits into a frame buffer for the pendulum.
 *
 * Pin assignment:
 *   PD0     ultrasonic trigger (output)
 *   PD1     ultrasonic echo    (input, interrupt on both edges)
 *   PL0     pendulum L/R signal (input, interrupt on both edges)
 *   PM0-PM7 pendulum LEDs      (outputs)
 *
 * The ISR names must be entered in tm4c1294ncpdt_startup_ccs.c
 * (see the vector table in the startup file of this folder).
 */

#include "inc/tm4c1294ncpdt.h"
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>

/*---------------------------------------------------------------------------
 * Constants
 *---------------------------------------------------------------------------*/
#define SYS_CLOCK_HZ        16000000UL

#define TRIG_PIN            0x01        // PD0
#define ECHO_PIN            0x02        // PD1
#define LR_PIN              0x01        // PL0

#define TRIGGER_PERIOD_MS   60          // one measurement every 60 ms (HC-SR04 needs >= 60 ms)
#define TRIGGER_PULSE_US    10          // HC-SR04 trigger pulse width
#define COLUMN_PERIOD_US    2000        // time one LED column stays on during a sweep
#define LEAD_COLUMNS        10          // blank columns after a reversal point, centres the text

// 16 ticks = 1 us at 16 MHz, and sound needs 58 us per cm (there and back)
#define TICKS_PER_CM        (16.0f * 58.0f)     // = 928

/*---------------------------------------------------------------------------
 * Variables shared between ISRs and main -> must be volatile
 *---------------------------------------------------------------------------*/
volatile uint32_t echo_ticks      = 0;
volatile bool     echo_running    = false;
volatile bool     new_measurement = false;

/*---------------------------------------------------------------------------
 * Pendulum frame buffer (double-buffered)
 *   main renders into the buffer that is NOT being shown, then flips
 *   'front'. The GPIO L ISR latches 'front' at every reversal point, so a
 *   sweep never shows a half-updated frame.
 *---------------------------------------------------------------------------*/
#define MAX_COLUMNS 32

typedef struct {
    uint8_t col[MAX_COLUMNS];
    uint8_t len;
} frame_t;

static frame_t frames[2];
volatile uint8_t front     = 0;          // buffer main wants shown
volatile uint8_t sweep_buf = 0;          // buffer the current sweep uses
volatile uint8_t sweep_pos = 0;          // column counter inside a sweep
volatile bool    sweep_rev = false;      // true = pendulum swings the other way

/*---------------------------------------------------------------------------
 * 5x7 digit font, one byte per column, bit 0 = top LED (PM0)
 *---------------------------------------------------------------------------*/
static const uint8_t font_digits[10][5] = {
    {0x3E, 0x51, 0x49, 0x45, 0x3E},     // 0
    {0x00, 0x42, 0x7F, 0x40, 0x00},     // 1
    {0x42, 0x61, 0x51, 0x49, 0x46},     // 2
    {0x21, 0x41, 0x45, 0x4B, 0x31},     // 3
    {0x18, 0x14, 0x12, 0x7F, 0x10},     // 4
    {0x27, 0x45, 0x45, 0x45, 0x39},     // 5
    {0x3C, 0x4A, 0x49, 0x49, 0x30},     // 6
    {0x01, 0x71, 0x09, 0x05, 0x03},     // 7
    {0x36, 0x49, 0x49, 0x49, 0x36},     // 8
    {0x06, 0x49, 0x49, 0x29, 0x1E},     // 9
};

/*---------------------------------------------------------------------------
 * Prototypes
 *---------------------------------------------------------------------------*/
void configure_ports(void);
void configure_timer0_trigger_period(void);
void configure_timer1_trigger_pulse(void);
void configure_timer2_echo_counter(void);
void configure_timer3_columns(void);
void configure_nvic(void);
void render_distance(frame_t *f, uint32_t cm);

void Timer0A_Handler(void);
void Timer1A_Handler(void);
void Timer3A_Handler(void);
void GPIOD_Handler(void);
void GPIOL_Handler(void);

/*===========================================================================
 * GPIO configuration
 *===========================================================================*/
void configure_ports(void)
{
    // Clocks for Port D (bit 3), Port L (bit 10), Port M (bit 11)
    const uint32_t ports = (1 << 3) | (1 << 10) | (1 << 11);
    SYSCTL_RCGCGPIO_R |= ports;
    while ((SYSCTL_PRGPIO_R & ports) != ports) {}   // one-time start-up wait, not lab timing

    // Port D is only reachable over the AHB bus on the TM4C1294 -> AHB registers
    GPIO_PORTD_AHB_DEN_R  |=  TRIG_PIN | ECHO_PIN;
    GPIO_PORTD_AHB_DIR_R  |=  TRIG_PIN;              // PD0 output
    GPIO_PORTD_AHB_DIR_R  &= ~ECHO_PIN;              // PD1 input
    GPIO_PORTD_AHB_DATA_R &= ~TRIG_PIN;              // trigger idles LOW

    // PD1 interrupt: edge sensitive, both edges
    GPIO_PORTD_AHB_IM_R  &= ~ECHO_PIN;               // mask while configuring
    GPIO_PORTD_AHB_IS_R  &= ~ECHO_PIN;               // 0 = edge, 1 = level
    GPIO_PORTD_AHB_IBE_R |=  ECHO_PIN;               // both edges (IEV is ignored)
    GPIO_PORTD_AHB_ICR_R  =  ECHO_PIN;               // clear anything pending
    GPIO_PORTD_AHB_IM_R  |=  ECHO_PIN;               // unmask

    // PL0 = pendulum L/R signal, interrupt on both edges
    GPIO_PORTL_DEN_R |=  LR_PIN;
    GPIO_PORTL_DIR_R &= ~LR_PIN;
    GPIO_PORTL_IM_R  &= ~LR_PIN;
    GPIO_PORTL_IS_R  &= ~LR_PIN;
    GPIO_PORTL_IBE_R |=  LR_PIN;
    GPIO_PORTL_ICR_R  =  LR_PIN;
    GPIO_PORTL_IM_R  |=  LR_PIN;

    // PM0-PM7 = LEDs of the pendulum
    GPIO_PORTM_DEN_R  |= 0xFF;
    GPIO_PORTM_DIR_R  |= 0xFF;
    GPIO_PORTM_DATA_R  = 0x00;
}

/*===========================================================================
 * Timer0A - periodic, starts a measurement every TRIGGER_PERIOD_MS
 *   60 ms * 16 MHz = 960 000 ticks -> fits easily into 32-bit mode
 *===========================================================================*/
void configure_timer0_trigger_period(void)
{
    SYSCTL_RCGCTIMER_R |= (1 << 0);
    while ((SYSCTL_PRTIMER_R & (1 << 0)) == 0) {}

    TIMER0_CTL_R  &= ~0x01;                          // TAEN = 0 while configuring
    TIMER0_CFG_R   = 0x00;                           // 32-bit timer
    TIMER0_TAMR_R  = 0x02;                           // periodic, count down
    TIMER0_TAILR_R = (SYS_CLOCK_HZ / 1000UL) * TRIGGER_PERIOD_MS - 1;
    TIMER0_ICR_R   = 0x01;                           // clear time-out flag
    TIMER0_IMR_R  |= 0x01;                           // time-out interrupt on
    TIMER0_CTL_R  |= 0x01;                           // start
}

/*===========================================================================
 * Timer1A - one-shot, 10 us -> 160 ticks
 *   Not started here: Timer0A_Handler starts it for every measurement.
 *===========================================================================*/
void configure_timer1_trigger_pulse(void)
{
    SYSCTL_RCGCTIMER_R |= (1 << 1);
    while ((SYSCTL_PRTIMER_R & (1 << 1)) == 0) {}

    TIMER1_CTL_R  &= ~0x01;
    TIMER1_CFG_R   = 0x00;                           // 32-bit timer
    TIMER1_TAMR_R  = 0x01;                           // one-shot, count down
    TIMER1_TAILR_R = (SYS_CLOCK_HZ / 1000000UL) * TRIGGER_PULSE_US - 1;
    TIMER1_ICR_R   = 0x01;
    TIMER1_IMR_R  |= 0x01;                           // time-out interrupt on
}

/*===========================================================================
 * Timer2A - stopwatch for the echo pulse
 *   One-shot, counting UP from 0 (TAMR = 0x11: TAMR=01, TACDIR=1).
 *   No interrupt: GPIOD_Handler starts it on the rising edge and reads
 *   TAV on the falling edge.
 *===========================================================================*/
void configure_timer2_echo_counter(void)
{
    SYSCTL_RCGCTIMER_R |= (1 << 2);
    while ((SYSCTL_PRTIMER_R & (1 << 2)) == 0) {}

    TIMER2_CTL_R  &= ~0x01;
    TIMER2_CFG_R   = 0x00;                           // 32-bit timer
    TIMER2_TAMR_R  = 0x11;                           // one-shot, count up
    TIMER2_TAILR_R = 0xFFFFFFFF;                     // upper limit, never reached (~268 s)
    TIMER2_TAV_R   = 0;
    TIMER2_ICR_R   = 0x01;
}

/*===========================================================================
 * Timer3A - periodic, one LED column every COLUMN_PERIOD_US
 *   Started by GPIOL_Handler at each reversal point, stopped by itself
 *   once the frame has been shown.
 *===========================================================================*/
void configure_timer3_columns(void)
{
    SYSCTL_RCGCTIMER_R |= (1 << 3);
    while ((SYSCTL_PRTIMER_R & (1 << 3)) == 0) {}

    TIMER3_CTL_R  &= ~0x01;
    TIMER3_CFG_R   = 0x00;                           // 32-bit timer
    TIMER3_TAMR_R  = 0x02;                           // periodic, count down
    TIMER3_TAILR_R = (SYS_CLOCK_HZ / 1000000UL) * COLUMN_PERIOD_US - 1;
    TIMER3_ICR_R   = 0x01;
    TIMER3_IMR_R  |= 0x01;
}

/*===========================================================================
 * NVIC - enable the interrupt numbers (datasheet table 2-9)
 *   EN0 covers IRQ 0..31, EN1 covers IRQ 32..63
 *     GPIO Port D  IRQ  3 -> EN0 bit 3
 *     Timer0A      IRQ 19 -> EN0 bit 19
 *     Timer1A      IRQ 21 -> EN0 bit 21
 *     Timer3A      IRQ 35 -> EN1 bit 3   (35 - 32)
 *     GPIO Port L  IRQ 53 -> EN1 bit 21  (53 - 32)
 *===========================================================================*/
void configure_nvic(void)
{
    NVIC_EN0_R |= (1 << 3) | (1 << 19) | (1 << 21);
    NVIC_EN1_R |= (1 << (35 - 32)) | (1 << (53 - 32));
}

/*===========================================================================
 * ISRs - short, no function calls, no printf. First thing: clear the flag,
 * otherwise the interrupt fires again as soon as the ISR returns.
 *===========================================================================*/

// Timer0A: start of a measurement -> trigger HIGH and start the 10 us one-shot
void Timer0A_Handler(void)
{
    TIMER0_ICR_R = 0x01;

    GPIO_PORTD_AHB_DATA_R |= TRIG_PIN;

    TIMER1_TAV_R  = TIMER1_TAILR_R;                  // reload the full 10 us
    TIMER1_ICR_R  = 0x01;
    TIMER1_CTL_R |= 0x01;                            // one-shot: stops by itself
}

// Timer1A: 10 us are over -> trigger LOW, the sensor now sends its burst
void Timer1A_Handler(void)
{
    TIMER1_ICR_R = 0x01;

    GPIO_PORTD_AHB_DATA_R &= ~TRIG_PIN;
}

// GPIO Port D: echo edges. Read the pin to know which edge it was.
void GPIOD_Handler(void)
{
    GPIO_PORTD_AHB_ICR_R = ECHO_PIN;

    if (GPIO_PORTD_AHB_DATA_R & ECHO_PIN) {
        // rising edge: echo started -> start the stopwatch at 0
        TIMER2_CTL_R &= ~0x01;
        TIMER2_TAV_R  = 0;
        TIMER2_CTL_R |= 0x01;
        echo_running  = true;
    } else if (echo_running) {
        // falling edge: echo ended -> stop and store the pulse width
        TIMER2_CTL_R &= ~0x01;
        echo_ticks      = TIMER2_TAV_R;
        echo_running    = false;
        new_measurement = true;
    }
}

// GPIO Port L: pendulum is at a reversal point -> start a new sweep
void GPIOL_Handler(void)
{
    GPIO_PORTL_ICR_R = LR_PIN;

    // rising edge = left reversal point, falling edge = right reversal point.
    // On the way back the columns must be shown in reverse order,
    // otherwise the text would appear mirrored.
    sweep_rev = (GPIO_PORTL_DATA_R & LR_PIN) == 0;
    sweep_buf = front;                               // latch the newest complete frame
    sweep_pos = 0;

    GPIO_PORTM_DATA_R = 0x00;
    TIMER3_CTL_R &= ~0x01;
    TIMER3_TAV_R  = TIMER3_TAILR_R;
    TIMER3_ICR_R  = 0x01;
    TIMER3_CTL_R |= 0x01;
}

// Timer3A: show the next column of the current sweep
void Timer3A_Handler(void)
{
    TIMER3_ICR_R = 0x01;

    const frame_t *f = &frames[sweep_buf];
    uint8_t pos = sweep_pos++;

    if (pos < LEAD_COLUMNS) {
        GPIO_PORTM_DATA_R = 0x00;                    // still near the reversal point
    } else if (pos < LEAD_COLUMNS + f->len) {
        uint8_t i = pos - LEAD_COLUMNS;
        GPIO_PORTM_DATA_R = f->col[sweep_rev ? (f->len - 1 - i) : i];
    } else {
        GPIO_PORTM_DATA_R = 0x00;                    // frame done: LEDs off,
        TIMER3_CTL_R &= ~0x01;                       // wait for the next reversal
    }
}

/*===========================================================================
 * Render a number (0..999 cm) as digit columns, 1 blank column between digits
 *===========================================================================*/
void render_distance(frame_t *f, uint32_t cm)
{
    char text[4];
    uint8_t n = 0;

    if (cm > 999) cm = 999;
    snprintf(text, sizeof(text), "%lu", (unsigned long)cm);

    for (const char *c = text; *c != '\0'; c++) {
        const uint8_t *glyph = font_digits[*c - '0'];
        for (uint8_t k = 0; k < 5; k++) {
            f->col[n++] = glyph[k];
        }
        f->col[n++] = 0x00;                          // gap between digits
    }
    f->len = n;
}

/*===========================================================================
 * main - only the non time-critical work
 *===========================================================================*/
int main(void)
{
    configure_ports();
    configure_timer1_trigger_pulse();                // ready before Timer0A can use it
    configure_timer2_echo_counter();
    configure_timer3_columns();
    configure_timer0_trigger_period();
    configure_nvic();

    render_distance(&frames[0], 0);

    while (1) {
        if (new_measurement) {
            new_measurement = false;

            uint32_t ticks = echo_ticks;             // copy once, the ISR may overwrite it
            float distance_cm = (float)ticks / TICKS_PER_CM;

            printf("Echo: %lu ticks = %lu us, distance: %.1f cm\n",
                   (unsigned long)ticks, (unsigned long)(ticks / 16), distance_cm);

            // render into the buffer that is not being shown, then flip
            uint8_t back = front ^ 1;
            if (back != sweep_buf) {
                render_distance(&frames[back], (uint32_t)(distance_cm + 0.5f));
                front = back;
            }
        }
    }
}
