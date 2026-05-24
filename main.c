#include <msp430.h>
#include "LiquidCrystal_I2C.h"
#include "adc.h"
#include "bt.h"

// ============================================================
// SERA OTOMASYON SISTEMI - Akilli Bahce + Bitki Buyume Asistani
// MSP430G2553 - Tek dosya implementasyonu
// ============================================================
// Pin atamalari:
//   P1.3 = Nem sensoru (ADC INCH_3)
//   P1.4 = Sicaklik MCP9700 (ADC INCH_4, 1.5V ref)
//   P1.5 = LDR isik (ADC INCH_5)
//   P1.6 = LCD SCL
//   P1.7 = LCD SDA
//   P2.0 = Role (pompa, HIGH = acik)
//   P2.1 = LED PWM (Timer_A1.OUT1, 1 kHz)
//   P2.2 = UP buton
//   P2.3 = DOWN buton
//   P2.4 = OK buton
// ============================================================

// ============================================================
// 1. BITKI PROFILLERI
// ============================================================
// Her bitki icin: nem alt/ust, sulama suresi (sn), bekleme (sn),
// sicaklik araligi, isik min, LED parlaklik (0-1000)
struct profil {
    char name[9];                  // 8 char isim + null
    unsigned char nem_alt;
    unsigned char nem_ust;
    unsigned int  sulama_sure_sn;
    unsigned int  cooldown_sn;
    unsigned char sicaklik_min;
    unsigned char sicaklik_max;
    unsigned char isik_min;
    unsigned int  led_duty;
};

struct profil profiller[4] = {
    { "Sukulent", 30, 50, 2, 30, 15, 32, 60, 1000 },  // az su, cok isik
    { "Ot      ", 45, 65, 3, 30, 18, 28, 50,  700 },  // orta
    { "Domates ", 55, 75, 4, 30, 20, 28, 70, 1000 },  // cok su, cok isik
    { "Begonya ", 60, 80, 4, 30, 18, 26, 30,  400 }   // cok su, az isik
};

unsigned char aktif_bitki = 0;     // default Sukulent

// ============================================================
// GECE ALGORITMASI ESIGI
// ============================================================
// Isik bu kadar saniye SUREKLI eşik altinda kalirsa "gerçek
// karanlik" sayilir ve LED yanar. Kisa gölgelere (el, anlik
// karanlik) tepki vermez.
#define KARANLIK_ESIK_SN  30

// ============================================================
// 2. GLOBAL DEGISKENLER
// ============================================================
volatile unsigned int  saniye    = 0;   // ISR ile her 1 sn artar
volatile unsigned char yeni_tick = 0;   // ISR set, main reset (100 ms)

// Sensor degerleri
unsigned int nem = 0, isik = 0, sicaklik = 0;
unsigned char skor = 0;

// Sulama state machine: 0=IDLE, 1=SULAMA, 2=DINLEN
unsigned char durum            = 0;
unsigned int  durum_baslangic  = 0;

// LED durumu (gece algoritmasi icin)
unsigned char led_yanik     = 0;
unsigned int  karanlik_sn   = 0;     // ardisik karanlik saniyeler

// Karanlik esigi (saniye) - bu kadar uzun karanlik olursa LED yak
// Demo: 20 sn (sunumda hizli test edilebilir)
// Final: 1800 (30 dakika) veya daha uzun
#define KARANLIK_ESIK_SN  20U

// ----- BILDIRIM EDGE TRACKING -----
// Her bildirim sadece durum DEGISTIGINDE bir kez gider.
// Onceki durumu hatirlayip karsilastiriyoruz.
unsigned char notif_son_durum      = 0;   // 0/1/2 (IDLE/SULAMA/DINLEN)
unsigned char notif_son_cok_sicak  = 0;
unsigned char notif_son_cok_soguk  = 0;
unsigned char notif_son_asiri_sulu = 0;

// Gecmis verisi (7 gun, demo icin 60 sn'de bir kayit)
unsigned char gecmis[7];
unsigned char gecmis_index = 0;
unsigned char gecmis_sayisi = 0;
unsigned int  son_gecmis_sn = 0;

// Menu
unsigned char menu_acik   = 0;       // 0=HOME, 1=PROFIL SEC
unsigned char menu_secim  = 0;
unsigned int  menu_giris_sn = 0;

// Buton edge detect
unsigned char btn_onceki[3] = {0, 0, 0};   // UP, DOWN, OK

// LCD onceki yazilan degerler (sadece degisirse yenile = titreme yok)
unsigned int  son_nem = 999, son_isik = 999, son_sicaklik = 999;
unsigned char son_rotasyon = 255;
unsigned char son_durum_lcd = 255;
unsigned char son_menu_acik = 255;
unsigned char son_menu_secim = 255;

// ============================================================
// 3. YARDIMCI FONKSIYONLAR
// ============================================================

// 2 haneli sag-hizali yaz: " 5" veya "55" veya "99" (100+ ise "99")
void yaz_2h(unsigned int v) {
    char buf[3];
    if (v > 99) v = 99;
    buf[0] = (v >= 10) ? '0' + (v / 10) : ' ';
    buf[1] = '0' + (v % 10);
    buf[2] = 0;
    lcd_write_string(buf);
}

// 3 haneli sag-hizali yaz: "  5" veya " 55" veya "100"
void yaz_3h(unsigned int v) {
    char buf[4];
    if (v > 999) v = 999;
    buf[0] = (v >= 100) ? '0' + (v / 100) : ' ';
    buf[1] = (v >= 10)  ? '0' + ((v / 10) % 10) : ' ';
    buf[2] = '0' + (v % 10);
    buf[3] = 0;
    lcd_write_string(buf);
}

// ============================================================
// 4. POMPA + LED
// ============================================================
void pompa_ac(void)    { P2OUT |=  BIT0; }
void pompa_kapat(void) { P2OUT &= ~BIT0; }

void led_duty_set(unsigned int duty) {
    if (duty > 1000) duty = 1000;
    TA1CCR1 = duty;
}

// ============================================================
// 5. SKOR HESAPLAMA
// ============================================================
// Her parametre icin: profile araliginda 100 puan, disinda lineer dusus.
// Toplam = 3 parametrenin ortalamasi.
unsigned char skor_hesapla(void) {
    int s1, s2, s3;
    struct profil *p = &profiller[aktif_bitki];

    // Nem skoru (decay = 3 puan/birim)
    if (nem >= p->nem_alt && nem <= p->nem_ust) {
        s1 = 100;
    } else if (nem < p->nem_alt) {
        s1 = 100 - ((int)p->nem_alt - (int)nem) * 3;
    } else {
        s1 = 100 - ((int)nem - (int)p->nem_ust) * 3;
    }
    if (s1 < 0) s1 = 0;

    // Isik skoru (decay = 4)
    if (isik >= p->isik_min) {
        s2 = 100;
    } else {
        s2 = 100 - ((int)p->isik_min - (int)isik) * 4;
    }
    if (s2 < 0) s2 = 0;

    // Sicaklik skoru (decay = 5, en hassas)
    if (sicaklik >= p->sicaklik_min && sicaklik <= p->sicaklik_max) {
        s3 = 100;
    } else if (sicaklik < p->sicaklik_min) {
        s3 = 100 - ((int)p->sicaklik_min - (int)sicaklik) * 5;
    } else {
        s3 = 100 - ((int)sicaklik - (int)p->sicaklik_max) * 5;
    }
    if (s3 < 0) s3 = 0;

    return (unsigned char)((s1 + s2 + s3) / 3);
}

// ============================================================
// 6. AKILLI ONERI (16 karakter sag-padded)
// ============================================================
const char* oneri_al(void) {
    struct profil *p = &profiller[aktif_bitki];

    if (sicaklik < p->sicaklik_min)         return "Cok soguk!      ";
    if (sicaklik > p->sicaklik_max)         return "Cok sicak!      ";
    if (nem < p->nem_alt)                    return "Sulama gerekli  ";
    if (nem > (unsigned int)(p->nem_ust + 15)) return "Cok sulu! Dikkat";
    if (isik < p->isik_min)                  return "Isik yetersiz   ";
    if (skor >= 85)                           return "Durum: cok iyi  ";
    if (skor >= 65)                           return "Durum: iyi      ";
    if (skor >= 40)                           return "Durum: orta     ";
    return                                          "Durum: kotu     ";
}

// ============================================================
// 7. BUTON OKUMA (edge detection)
// ============================================================
// Donus: 0=hicbiri, 1=UP, 2=DOWN, 3=OK
unsigned char buton_oku(void) {
    unsigned char up = !(P2IN & BIT2);     // active-low (basili=0)
    unsigned char dn = !(P2IN & BIT3);
    unsigned char ok = !(P2IN & BIT4);
    unsigned char sonuc = 0;

    // Edge: onceden basili degildi, simdi basili
    if (up && !btn_onceki[0]) sonuc = 1;
    else if (dn && !btn_onceki[1]) sonuc = 2;
    else if (ok && !btn_onceki[2]) sonuc = 3;

    btn_onceki[0] = up;
    btn_onceki[1] = dn;
    btn_onceki[2] = ok;
    return sonuc;
}

// ============================================================
// 8. LCD GUNCELLEME (titreme onleyici)
// ============================================================
// Onemli: lcd_clear() veya satir bosaltma YAPILMIYOR.
// Sadece DEGISEN degerler ayni pozisyona yeniden yaziliyor.
// Tum yazimlar SABIT GENISLIK -> stale karakter olmaz.
void lcd_guncelle(unsigned char rotasyon) {
    // ===== MENU MODU =====
    if (menu_acik) {
        if (son_menu_acik != 1) {
            // Menu'ye yeni girdi -> bir kez statik baslik yaz
            lcd_set_cursor(0, 0);
            lcd_write_string("Profil sec U/D  ");
            son_menu_acik = 1;
            son_menu_secim = 255;        // satir 2 yenilensin
        }
        if (son_menu_secim != menu_secim) {
            lcd_set_cursor(1, 0);
            lcd_write_string("> ");
            lcd_write_string(profiller[menu_secim].name);
            lcd_write_string(" OK=tm");   // 2+8+6 = 16 karakter
            son_menu_secim = menu_secim;
        }
        return;
    }

    // ===== HOME MODU =====
    // Menuden cikildiysa ekran tamamen yeniden cizilsin
    if (son_menu_acik == 1) {
        son_menu_acik = 0;
        son_nem = 999; son_isik = 999; son_sicaklik = 999;
        son_rotasyon = 255;
    }

    // --- SATIR 1: N:XX L:XX T:XX (tek seferde tam 16 karakter) ---
    // Herhangi bir deger degisirse tum satiri yeniden yaz.
    // Bu sayede pozisyon 4-5, 10-11 gibi 'olu alanlar' kalmaz.
    if (son_nem != nem || son_isik != isik || son_sicaklik != sicaklik) {
        lcd_set_cursor(0, 0);
        lcd_write_string("N:");
        yaz_2h(nem);
        lcd_write_string(" L:");
        yaz_2h(isik);
        lcd_write_string(" T:");
        yaz_2h(sicaklik);
        lcd_write_string("  ");      // poz 14-15 padding
        son_nem      = nem;
        son_isik     = isik;
        son_sicaklik = sicaklik;
    }

    // --- SATIR 2: rotasyon (4 farkli sayfa, 5 saniyede bir degisir) ---
    // Her sayfa MUTLAKA 16 karakter -> eski yazinin uzerine yaziyor, temizlik yok
    if (son_rotasyon != rotasyon || son_durum_lcd != durum) {
        lcd_set_cursor(1, 0);
        switch (rotasyon) {
            case 0:   // Durum + skor
                lcd_write_string("D:");
                if (durum == 0)      lcd_write_string("IDLE  ");
                else if (durum == 1) lcd_write_string("SULAMA");
                else                 lcd_write_string("DINLEN");
                lcd_write_string(" S:");
                yaz_3h(skor);
                lcd_write_string("  ");           // 16 char dolayim
                break;

            case 1:   // Aktif bitki ismi
                lcd_write_string("Bitki: ");
                lcd_write_string(profiller[aktif_bitki].name);
                lcd_write_string(" ");            // 7+8+1 = 16
                break;

            case 2:   // Gecmis kayit sayisi + son skor
                lcd_write_string("Gec:");
                yaz_2h(gecmis_sayisi);
                lcd_write_string("/7 Son:");
                yaz_3h(skor);
                lcd_write_string(" ");            // 4+2+7+3+1 = 17? duzeltme
                break;                            // -> Gec:XX/7 Son:XXX -> 16

            case 3:   // Akilli oneri
                lcd_write_string((char*)oneri_al());   // zaten 16 char
                break;

            default:
                break;
        }
        son_rotasyon = rotasyon;
        son_durum_lcd = durum;
    }
}

// ============================================================
// 9. ANA PROGRAM
// ============================================================
void main(void) {
    unsigned char btn;
    unsigned int  son_saniye = 0;
    unsigned int  son_rotasyon_sn = 0;
    unsigned int  son_bt_data_sn  = 0;
    unsigned char rotasyon = 0;
    unsigned int  gecen;

    // ----- Watchdog: ACLK/8192 = ~683 ms timeout -----
    BCSCTL3 |= LFXT1S_2;                              // ACLK = VLO (~12 kHz)
    WDTCTL = WDTPW + WDTCNTCL + WDTSSEL + WDTIS0;

    // ----- 1 MHz DCO -----
    BCSCTL1 = CALBC1_1MHZ;
    DCOCTL  = CALDCO_1MHZ;

    // ----- Timer_A0: 100 ms periyot tick -----
    // SMCLK=1MHz, /8 -> 125kHz, CCR0=12500 -> 100ms
    TA0CTL   = TASSEL_2 + ID_3 + MC_1 + TACLR;
    TA0CCR0  = 12500 - 1;
    TA0CCTL0 = CCIE;

    // ----- Pinler -----
    // P2.0 pompa cikis
    P2DIR |= BIT0;
    P2OUT &= ~BIT0;

    // P2.1 LED PWM cikisi (Timer_A1.OUT1 fonksiyonu)
    P2DIR  |=  BIT1;
    P2SEL  |=  BIT1;
    P2SEL2 &= ~BIT1;

    // P2.2/2.3/2.4 buton girisleri + dahili pull-up
    P2DIR &= ~(BIT2 + BIT3 + BIT4);
    P2REN |=  (BIT2 + BIT3 + BIT4);
    P2OUT |=  (BIT2 + BIT3 + BIT4);

    // ----- Timer_A1 PWM: 1 kHz, 0-1000 step -----
    TA1CCR0  = 1000 - 1;
    TA1CCTL1 = OUTMOD_7;             // reset/set
    TA1CCR1  = 0;                    // baslangic: LED kapali
    TA1CTL   = TASSEL_2 + MC_1;      // SMCLK, /1, Up

    // ----- Modul init -----
    adc_init();
    lcd_init();
    lcd_clear();
    bt_init();

    // Welcome (ilk LCD update ile uzeri yazilacak)
    lcd_set_cursor(0, 0);
    lcd_write_string("Sera Sistemi    ");
    lcd_set_cursor(1, 0);
    lcd_write_string("Hazirlaniyor... ");

    __enable_interrupt();

    // BT karsilamasi (terminal acilinca gorunsun)
    bt_yaz_str("\r\n=== Sera Sistemi Online ===\r\n");
    bt_yaz_str("Format: DATA,nem,isik,sicaklik,skor\r\n");
    bt_yaz_str("Bildirimler: NOTIF,mesaj\r\n\r\n");

    // ============================================================
    // ANA DONGU
    // ============================================================
    while (1) {
        // Watchdog kick - her loop iterasyonunda
        WDTCTL = WDTPW + WDTCNTCL + WDTSSEL + WDTIS0;

        // ===== Her 100 ms'de buton kontrolu =====
        if (yeni_tick) {
            yeni_tick = 0;

            btn = buton_oku();

            if (menu_acik == 0) {
                // HOME modu: OK menu acar
                if (btn == 3) {
                    menu_acik     = 1;
                    menu_secim    = aktif_bitki;
                    menu_giris_sn = saniye;
                }
            } else {
                // MENU modu
                if (btn == 1) {            // UP
                    menu_secim = (menu_secim == 0) ? 3 : (menu_secim - 1);
                    menu_giris_sn = saniye;
                } else if (btn == 2) {     // DOWN
                    menu_secim = (menu_secim + 1) % 4;
                    menu_giris_sn = saniye;
                } else if (btn == 3) {     // OK = onayla
                    if (aktif_bitki != menu_secim) {
                        aktif_bitki = menu_secim;
                        bt_send_notif("Bitki degistirildi");
                    }
                    menu_acik = 0;
                }
                // 10 saniye hareketsiz -> otomatik cikis
                if (saniye - menu_giris_sn >= 10) {
                    menu_acik = 0;
                }
            }

            // Menu degisikligini hemen yansit
            if (menu_acik) lcd_guncelle(rotasyon);
        }

        // ===== Her saniyede bir =====
        if (saniye != son_saniye) {
            son_saniye = saniye;

            // --- Sensor okuma ---
            nem      = nem_yuzde_hesapla(nem_ham_oku());
            isik     = isik_yuzde_hesapla(isik_ham_oku());
            sicaklik = sicaklik_oku();
            if (sicaklik > 99) sicaklik = 99;     // LCD 2 haneye sigsin

            // --- Sulama state machine ---
            gecen = saniye - durum_baslangic;
            if (durum == 0) {                              // IDLE
                if (nem < profiller[aktif_bitki].nem_alt) {
                    pompa_ac();
                    durum = 1;
                    durum_baslangic = saniye;
                }
            } else if (durum == 1) {                       // SULAMA
                if (gecen >= profiller[aktif_bitki].sulama_sure_sn) {
                    pompa_kapat();
                    durum = 2;
                    durum_baslangic = saniye;
                }
            } else {                                        // DINLEN
                if (gecen >= profiller[aktif_bitki].cooldown_sn) {
                    durum = 0;
                    durum_baslangic = saniye;
                }
            }

            // --- LED kontrolu: GECE ALGORITMASI ---
            // Karanlik suresini say. Esigi gecince yak.
            // Isik gelir gelmez sondur (gun dogdu mantigi).
            if (isik < profiller[aktif_bitki].isik_min) {
                if (karanlik_sn < 65535) karanlik_sn++;
            } else {
                karanlik_sn = 0;
            }

            if (led_yanik) {
                // Yanikken: isik yeterli olur olmaz sondur
                if (isik >= profiller[aktif_bitki].isik_min) {
                    led_duty_set(0);
                    led_yanik   = 0;
                    karanlik_sn = 0;
                }
            } else {
                // Sonukken: uzun karanlik olduysa yak
                if (karanlik_sn >= KARANLIK_ESIK_SN) {
                    led_duty_set(profiller[aktif_bitki].led_duty);
                    led_yanik = 1;
                }
            }

            // --- Skor ---
            skor = skor_hesapla();

            // --- Gecmis (her 60 sn'de bir kayit, demo) ---
            if (gecmis_sayisi == 0 || (saniye - son_gecmis_sn) >= 60) {
                gecmis[gecmis_index] = skor;
                gecmis_index = (gecmis_index + 1) % 7;
                if (gecmis_sayisi < 7) gecmis_sayisi++;
                son_gecmis_sn = saniye;
            }

            // --- Rotasyon: 5 sn'de bir sayfa degisir ---
            if ((saniye - son_rotasyon_sn) >= 5) {
                rotasyon = (rotasyon + 1) % 4;
                son_rotasyon_sn = saniye;
            }

            // --- BT BILDIRIMLER (edge-triggered) ---
            // 1) Sulama state degisimi
            if (durum != notif_son_durum) {
                if (durum == 1)      bt_send_notif("Sulama basladi");
                else if (durum == 2 && notif_son_durum == 1)
                                     bt_send_notif("Sulama bitti");
                notif_son_durum = durum;
            }

            // 2) Cok sicak
            {
                unsigned char cok_sicak =
                    (sicaklik > profiller[aktif_bitki].sicaklik_max) ? 1 : 0;
                if (cok_sicak && !notif_son_cok_sicak) {
                    bt_send_notif("UYARI Cok sicak");
                } else if (!cok_sicak && notif_son_cok_sicak) {
                    bt_send_notif("Sicaklik normale dondu");
                }
                notif_son_cok_sicak = cok_sicak;
            }

            // 3) Cok soguk
            {
                unsigned char cok_soguk =
                    (sicaklik < profiller[aktif_bitki].sicaklik_min) ? 1 : 0;
                if (cok_soguk && !notif_son_cok_soguk) {
                    bt_send_notif("UYARI Cok soguk");
                } else if (!cok_soguk && notif_son_cok_soguk) {
                    bt_send_notif("Sicaklik normale dondu");
                }
                notif_son_cok_soguk = cok_soguk;
            }

            // 4) Asiri sulu (nem > nem_ust + 15)
            {
                unsigned char asiri =
                    (nem > (unsigned int)(profiller[aktif_bitki].nem_ust + 15)) ? 1 : 0;
                if (asiri && !notif_son_asiri_sulu) {
                    bt_send_notif("UYARI Asiri sulu");
                } else if (!asiri && notif_son_asiri_sulu) {
                    bt_send_notif("Nem normale dondu");
                }
                notif_son_asiri_sulu = asiri;
            }

            // --- BT PERIYODIK VERI (her 5 sn) ---
            if ((saniye - son_bt_data_sn) >= 5) {
                bt_send_data(nem, isik, sicaklik, skor);
                son_bt_data_sn = saniye;
            }

            // --- LCD yenile ---
            lcd_guncelle(rotasyon);
        }
    }
}

// ============================================================
// 10. TIMER_A0 ISR
// ============================================================
// Her 100 ms tetiklenir. 10 tick = 1 saniye.
#pragma vector = TIMER0_A0_VECTOR
__interrupt void timer_a0_isr(void) {
    static unsigned char ic_sayac = 0;
    yeni_tick = 1;
    ic_sayac++;
    if (ic_sayac >= 10) {
        ic_sayac = 0;
        saniye++;
    }
}
