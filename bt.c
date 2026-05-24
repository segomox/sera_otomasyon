#include <msp430.h>
#include "bt.h"

// ============================================================
// UART init: USCI_A0, 9600 baud @ 1 MHz SMCLK
// ============================================================
// Baud rate hesabi:
//   BRCLK = SMCLK = 1,000,000 Hz
//   N = BRCLK / Baud = 1000000 / 9600 = 104.166...
//   UCBR  = 104 (tam sayı kismi)
//   UCBRS = (0.166 * 8) ≈ 1  (modulasyon)
//   UCOS16 = 0 (low-frequency mode)
// ============================================================
void bt_init(void) {
    // P1.1 = RXD, P1.2 = TXD -> USCI_A0 fonksiyonu
    // PSEL = 1 ve PSEL2 = 1 ikisi de set -> USCI mode
    P1SEL  |= BIT1 + BIT2;
    P1SEL2 |= BIT1 + BIT2;

    // UCSWRST = 1 (reset) sirasinda konfigure et
    UCA0CTL1 |= UCSWRST;

    UCA0CTL1 |= UCSSEL_2;     // SMCLK kaynak

    UCA0BR0   = 104;          // 9600 baud (low byte)
    UCA0BR1   = 0;            // 9600 baud (high byte)
    UCA0MCTL  = UCBRS0;       // modulation: UCBRS=1, UCBRF=0

    UCA0CTL1 &= ~UCSWRST;     // reset cikar, UART aktif
}

// ============================================================
// Tek karakter gonder (TX buffer hazir olana kadar bekle)
// ============================================================
void bt_yaz_char(char c) {
    while (!(IFG2 & UCA0TXIFG));   // TX buffer bos mu?
    UCA0TXBUF = c;
}

void bt_yaz_str(const char* s) {
    while (*s) {
        bt_yaz_char(*s);
        s++;
    }
}

// ============================================================
// Yardimci: unsigned int -> ASCII (manual, libc kucuk olsun)
// ============================================================
static void bt_yaz_sayi(unsigned int v) {
    char buf[6];
    int i = 0;
    if (v == 0) {
        bt_yaz_char('0');
        return;
    }
    while (v > 0 && i < 6) {
        buf[i++] = '0' + (v % 10);
        v /= 10;
    }
    while (i > 0) {
        i--;
        bt_yaz_char(buf[i]);
    }
}

// ============================================================
// Periyodik veri paketi
//   Format: "DATA,N,L,T,S\r\n"
// ============================================================
void bt_send_data(unsigned int nem,
                  unsigned int isik,
                  unsigned int sicaklik,
                  unsigned int skor)
{
    bt_yaz_str("DATA,");
    bt_yaz_sayi(nem);       bt_yaz_char(',');
    bt_yaz_sayi(isik);      bt_yaz_char(',');
    bt_yaz_sayi(sicaklik);  bt_yaz_char(',');
    bt_yaz_sayi(skor);
    bt_yaz_str("\r\n");
}

// ============================================================
// Bildirim mesaji
//   Format: "NOTIF,mesaj\r\n"
// ============================================================
void bt_send_notif(const char* mesaj) {
    bt_yaz_str("NOTIF,");
    bt_yaz_str(mesaj);
    bt_yaz_str("\r\n");
}
