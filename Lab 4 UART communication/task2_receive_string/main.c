/**
 * Microcontroller Lab 4 - Task 2: receive a character string from the PC
 *
 * Board:  TI TM4C1294NCPDT, 16 MHz internal oscillator
 * Author: Nooshin Pourkamali
 *
 * UART6, 115200 bit/s, 8N1:  Tx = PP1, Rx = PP0
 *
 * For every line:
 *   1. send the prompt "\r\n>" to the terminal
 *   2. read characters (polling the Rx FIFO) into a char array and echo them
 *   3. stop at '\r' (Enter) or when MAXSIZE-1 characters are stored
 *   4. terminate the array with '\0' and print it with printf()
 *   5. start again with a new prompt
 *
 * printf() goes to the Code Composer Studio console through the debugger,
 * not over UART6. So the terminal shows what was typed, and the CCS console
 * shows what the microcontroller actually stored.
 */

#include "inc/tm4c1294ncpdt.h"
#include <stdint.h>
#include <stdio.h>

#define MAXSIZE 32                              // array size, allowed range 10..50

/*---------------------------------------------------------------------------
 * Configuration
 *---------------------------------------------------------------------------*/
void config_port(void)
{
    SYSCTL_RCGCGPIO_R |= (1 << 13);             // clock for Port P
    while ((SYSCTL_PRGPIO_R & (1 << 13)) == 0) {}

    GPIO_PORTP_DEN_R   |= 0x03;                 // PP0, PP1 digital
    GPIO_PORTP_DIR_R   |= 0x02;                 // PP1 output (Tx), PP0 input (Rx)
    GPIO_PORTP_AFSEL_R |= 0x03;                 // both use the alternate function
    GPIO_PORTP_PCTL_R  |= 0x11;                 // PMC0 = 1 -> U6Rx, PMC1 = 1 -> U6Tx
}

void config_uart(void)
{
    SYSCTL_RCGCUART_R |= (1 << 6);              // clock for UART6
    while ((SYSCTL_PRUART_R & (1 << 6)) == 0) {}

    UART6_CTL_R  &= ~0x01;                      // disable while configuring
    UART6_IBRD_R  = 8;                          // 16e6 / (16 * 115200) = 8.68
    UART6_FBRD_R  = 44;                         // 0.68 * 64 = 43.6 -> 44
    UART6_LCRH_R  = 0x60;                       // 8N1, FIFO off
    UART6_CTL_R  |= 0x0301;                     // RXE (bit 9) + TXE (bit 8) + UARTEN
}

/*---------------------------------------------------------------------------
 * UART helpers
 *---------------------------------------------------------------------------*/
char uart_in_char(void)
{
    while (UART6_FR_R & 0x10) {}                // RXFE: wait while nothing received
    return (char)(UART6_DR_R & 0xFF);           // lower 8 bits = data, upper bits = error flags
}

void uart_out_char(char c)
{
    while (UART6_FR_R & 0x20) {}                // TXFF: wait while Tx FIFO is full
    UART6_DR_R = c;
}

void uart_out_string(const char *s)
{
    while (*s) {
        uart_out_char(*s++);
    }
}

/*---------------------------------------------------------------------------
 * Read one line into buf (capacity MAXSIZE) and terminate it with '\0'
 *---------------------------------------------------------------------------*/
int read_line(char *buf)
{
    int i = 0;

    while (1) {
        char c = uart_in_char();
        uart_out_char(c);                       // echo, so the user sees what they type

        if (c == '\r') {                        // Enter -> end of input
            break;
        }
        buf[i++] = c;
        if (i == MAXSIZE - 1) {                 // array full, keep the last place for '\0'
            break;
        }
    }
    buf[i] = '\0';
    return i;
}

/*---------------------------------------------------------------------------
 * main
 *---------------------------------------------------------------------------*/
int main(void)
{
    char buffer[MAXSIZE];

    config_port();
    config_uart();

    while (1) {
        uart_out_string("\r\n>");               // CR, LF, prompt
        read_line(buffer);
        printf("Received: %s\n", buffer);
    }
}
