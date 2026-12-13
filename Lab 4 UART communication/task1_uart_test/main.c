/**
 * Microcontroller Lab 4 - Task 1: establish and test the UART connection
 *
 * Board:  TI TM4C1294NCPDT, 16 MHz internal oscillator
 * Author: Nooshin Pourkamali
 *
 * UART6 Tx on PP1 continuously sends one character to the PC terminal (PuTTY).
 * Select one of the configurations below with UART_CONFIG; the terminal
 * must be set to the same baud rate and frame format.
 *
 *   UART_CONFIG  baud    format  data sent     IBRD  FBRD  LCRH
 *   -----------  ------  ------  ------------  ----  ----  ----
 *        0       115200  8N1     'H'              8    44  0x60   (Listing 1)
 *        1         9600  7E1     'X'            104    11  0x46   (task 1.3 a)
 *        2        38400  8O1     'a'             26     3  0x62   (task 1.3 b)
 *        3         4800  7N2     0x3B (= ';')   208    21  0x48   (task 1.3 c)
 *
 * Baud-rate divisor:  BRD  = 16 MHz / (16 * baud)
 *                     IBRD = integer part of BRD
 *                     FBRD = round(fractional part * 64)
 *
 * UARTLCRH bits:  WLEN[6:5] 00=5, 01=6, 10=7, 11=8 data bits
 *                 STP2[3]   1 = two stop bits
 *                 EPS[2]    1 = even parity, 0 = odd parity
 *                 PEN[1]    1 = parity enabled
 */

#include "inc/tm4c1294ncpdt.h"
#include <stdint.h>

#define UART_CONFIG 0

#if   UART_CONFIG == 0
  #define IBRD  8
  #define FBRD  44
  #define LCRH  0x60            // 8 data bits, no parity, 1 stop bit
  #define TX_DATA 'H'
#elif UART_CONFIG == 1
  #define IBRD  104             // 16e6 / (16 * 9600)  = 104.1667
  #define FBRD  11              // 0.1667 * 64 = 10.67 -> 11
  #define LCRH  0x46            // WLEN=10 (7 bit) | EPS | PEN -> 7E1
  #define TX_DATA 'X'
#elif UART_CONFIG == 2
  #define IBRD  26              // 16e6 / (16 * 38400) = 26.0417
  #define FBRD  3               // 0.0417 * 64 = 2.67 -> 3
  #define LCRH  0x62            // WLEN=11 (8 bit) | PEN, EPS=0 -> 8O1
  #define TX_DATA 'a'
#elif UART_CONFIG == 3
  #define IBRD  208             // 16e6 / (16 * 4800)  = 208.333
  #define FBRD  21              // 0.333 * 64 = 21.33 -> 21
  #define LCRH  0x48            // WLEN=10 (7 bit) | STP2 -> 7N2
  #define TX_DATA 0x3B          // 0111011b, fits into 7 data bits
#endif

#define IDLETIME 1000           // short pause between two characters

void config_port(void)
{
    SYSCTL_RCGCGPIO_R |= (1 << 13);             // clock for Port P
    while ((SYSCTL_PRGPIO_R & (1 << 13)) == 0) {}

    GPIO_PORTP_DEN_R   |= 0x02;                 // PP1 digital
    GPIO_PORTP_DIR_R   |= 0x02;                 // PP1 output
    GPIO_PORTP_AFSEL_R |= 0x02;                 // PP1 alternate function
    GPIO_PORTP_PCTL_R  |= 0x10;                 // PMC1 = 1 -> U6Tx
}

void config_uart(void)
{
    SYSCTL_RCGCUART_R |= (1 << 6);              // clock for UART6
    while ((SYSCTL_PRUART_R & (1 << 6)) == 0) {}

    UART6_CTL_R  &= ~0x01;                      // UARTEN = 0 while configuring
    UART6_IBRD_R  = IBRD;
    UART6_FBRD_R  = FBRD;
    UART6_LCRH_R  = LCRH;                       // writing LCRH latches IBRD/FBRD
    UART6_CTL_R  |= 0x0101;                     // TXE (bit 8) + UARTEN (bit 0)
}

void idle(void)
{
    for (volatile int i = IDLETIME; i > 0; i--) {}
}

int main(void)
{
    config_port();
    config_uart();

    while (1) {
        while (UART6_FR_R & 0x20) {}            // TXFF: wait while Tx FIFO is full
        UART6_DR_R = TX_DATA;
        idle();
    }
}
