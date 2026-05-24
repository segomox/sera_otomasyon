#ifndef BT_H_
#define BT_H_

// ============================================================
// Bluetooth (UART) — MSP430G2553 USCI_A0
// ============================================================
// Donanim:
//   P1.1 = MSP RX (HC-05 TX veya USB-TTL TX'ten gelir)
//   P1.2 = MSP TX (HC-05 RX'e veya USB-TTL RX'e gider)
//   Baud: 9600
//   Format: 8-N-1
//
// Veri formati:
//   DATA,N,L,T,S\n     -> periyodik (her 5 sn)
//   NOTIF,mesaj\n      -> olay anında
//
// Telefon tarafinda Serial Bluetooth Terminal (Plot modu)
// CSV'yi otomatik grafige cevirir.
// ============================================================

void bt_init(void);

// Tek karakter / string yaz (polling, blocking ama hizli)
void bt_yaz_char(char c);
void bt_yaz_str(const char* s);

// Sensor degerleri ile periyodik veri paketi gonder
//   "DATA,nem,isik,sicaklik,skor\n"
void bt_send_data(unsigned int nem,
                  unsigned int isik,
                  unsigned int sicaklik,
                  unsigned int skor);

// Bildirim mesaji (kritik durum, edge-triggered)
//   "NOTIF,mesaj\n"
void bt_send_notif(const char* mesaj);

#endif /* BT_H_ */
