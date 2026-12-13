/**
 * Microcontroller Lab 4 - Task 3: decode a control command from the PC
 *
 * Board:  TI TM4C1294NCPDT, 16 MHz internal oscillator
 * Author: Nooshin Pourkamali
 *
 * Extends task 2: every received line is interpreted as a command
 *
 *     led <+|-><0|1|2|3>        e.g.  "led+2"  or  "led +2"
 *
 *     '+'  switch the LED on        digit 0..3 selects PM0..PM3
 *     '-'  switch the LED off
 *
 * Anything that does not match the syntax is ignored (the LEDs keep their
 * state). The received string is always printed with printf(), then a new
 * prompt starts.
 *
 * UART6, 115200 bit/s, 8N1:  Tx = PP1, Rx = PP0.  LEDs on PM0..PM3.
 */

#include "inc/tm4c1294ncpdt.h"
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>

#define MAXSIZE 32

/*---------------------------------------------------------------------------
 * Configuration
 *---------------------------------------------------------------------------*/
void config_port(void)
{
    SYSCTL_RCGCGPIO_R |= (1 << 13);             // clock for Port P (UART pins)
    while ((SYSCTL_PRGPIO_R & (1 << 13)) == 0) {}

    GPIO_PORTP_DEN_R   |= 0x03;                 // PP0, PP1 digital
    GPIO_PORTP_DIR_R   |= 0x02;                 // PP1 output (Tx)
    GPIO_PORTP_AFSEL_R |= 0x03;                 // alternate function
    GPIO_PORTP_PCTL_R  |= 0x11;                 // PP0 -> U6Rx, PP1 -> U6Tx
}

void config_leds(void)
{
    SYSCTL_RCGCGPIO_R |= (1 << 11);             // clock for Port M
    while ((SYSCTL_PRGPIO_R & (1 << 11)) == 0) {}

    GPIO_PORTM_DEN_R  |= 0x0F;                  // PM0..PM3 digital
    GPIO_PORTM_DIR_R  |= 0x0F;                  // outputs
    GPIO_PORTM_DATA_R &= ~0x0F;                 // all LEDs off at start
}

void config_uart(void)
{
    SYSCTL_RCGCUART_R |= (1 << 6);              // clock for UART6
    while ((SYSCTL_PRUART_R & (1 << 6)) == 0) {}

    UART6_CTL_R  &= ~0x01;
    UART6_IBRD_R  = 8;                          // 115200 bit/s at 16 MHz
    UART6_FBRD_R  = 44;
    UART6_LCRH_R  = 0x60;                       // 8N1
    UART6_CTL_R  |= 0x0301;                     // RXE + TXE + UARTEN
}

/*---------------------------------------------------------------------------
 * UART helpers (same as task 2)
 *---------------------------------------------------------------------------*/
char uart_in_char(void)
{
    while (UART6_FR_R & 0x10) {}                // RXFE
    return (char)(UART6_DR_R & 0xFF);
}

void uart_out_char(char c)
{
    while (UART6_FR_R & 0x20) {}                // TXFF
    UART6_DR_R = c;
}

void uart_out_string(const char *s)
{
    while (*s) {
        uart_out_char(*s++);
    }
}

int read_line(char *buf)
{
    int i = 0;

    while (1) {
        char c = uart_in_char();
        uart_out_char(c);

        if (c == '\r') {
            break;
        }
        buf[i++] = c;
        if (i == MAXSIZE - 1) {
            break;
        }
    }
    buf[i] = '\0';
    return i;
}

/*---------------------------------------------------------------------------
 * Command decoder
 *   Checks the string step by step and returns false at the first
 *   character that breaks the syntax, so the LEDs are only touched for a
 *   completely valid command.
 *---------------------------------------------------------------------------*/
bool decode_command(const char *s)
{
    // keyword "led"
    if (s[0] != 'l' || s[1] != 'e' || s[2] != 'd') return false;
    s += 3;

    // optional single space, as in the syntax "led <+|-><0..3>"
    if (*s == ' ') s++;

    // sign
    char sign = *s++;
    if (sign != '+' && sign != '-') return false;

    // LED number
    char digit = *s++;
    if (digit < '0' || digit > '3') return false;

    // nothing may follow
    if (*s != '\0') return false;

    uint32_t mask = 1u << (digit - '0');        // '0' -> PM0 ... '3' -> PM3
    if (sign == '+') {
        GPIO_PORTM_DATA_R |=  mask;             // on
    } else {
        GPIO_PORTM_DATA_R &= ~mask;             // off
    }
    return true;
}

/*---------------------------------------------------------------------------
 * main
 *---------------------------------------------------------------------------*/
int main(void)
{
    char buffer[MAXSIZE];

    config_port();
    config_uart();
    config_leds();

    while (1) {
        uart_out_string("\r\n>");
        read_line(buffer);

        bool ok = decode_command(buffer);
        printf("Received: \"%s\" -> %s\n", buffer, ok ? "executed" : "ignored (invalid syntax)");
    }
}
