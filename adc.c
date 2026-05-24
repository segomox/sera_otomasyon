#include <msp430.h>
#include "adc.h"

void adc_init(void) {
    // ADC10'u kapat (ayarları değiştirmeden önce zorunlu)
    ADC10CTL0 &= ~ENC;

    // Sample-and-hold süresi 64x clock + ADC modülünü aç
    ADC10CTL0 = ADC10SHT_2 + ADC10ON;

    // ============================================
    // PIN MULTIPLEXING AYARI (Kritik!)
    // ============================================
    // P1.3, P1.4, P1.5 pinlerini ADC moduna al:
    // P1SEL = 1, P1SEL2 = 0  →  Birincil periferal (ADC10)
    P1SEL  |= BIT3 + BIT4 + BIT5;
    P1SEL2 &= ~(BIT3 + BIT4 + BIT5);

    // Analog giriş pinlerini aktif et (ADC10AE0)
    ADC10AE0 |= BIT3 + BIT4 + BIT5;
}

unsigned int adc_oku(unsigned int kanal, unsigned int ref) {
    unsigned long toplam = 0;
    unsigned int i;

    // 1. ADC'yi kapat
    ADC10CTL0 &= ~ENC;

    // 2. Kanalı seç
    ADC10CTL1 = kanal;

    // 3. Referansı ayarla
    if (ref == ADC_REF_1V5) {
        ADC10CTL0 = SREF_1 + ADC10SHT_2 + REFON + ADC10ON;
    } else {
        ADC10CTL0 = SREF_0 + ADC10SHT_2 + ADC10ON;
    }

    // Referans stabilizasyonu için bekleme
    __delay_cycles(2000);

    // 4. 64 örnek al ve topla (oversampling = gürültü azaltma)
    for (i = 0; i < 64; i++) {
        ADC10CTL0 |= ENC + ADC10SC;           // Dönüşüm başlat
        while (ADC10CTL1 & ADC10BUSY);        // Bitmesini bekle
        toplam += ADC10MEM;                   // Sonucu topla
    }

    // 5. Ortalamayı döndür
    return (unsigned int)(toplam / 64);
}

// ============================================
// SENSÖR-SPECIFIK FONKSİYONLAR
// ============================================

unsigned int nem_ham_oku(void) {
    return adc_oku(ADC_CH_NEM, ADC_REF_VCC);
}

// Sicaklik oku - MCP9700 (10 mV/°C, 500 mV offset at 0°C)
// Formul: V_OUT(mV) = 10 × T + 500
// 1.5V ref ile: T = (ham × 150 - 51200) / 1024
unsigned int sicaklik_oku(void) {
    unsigned int ham = adc_oku(ADC_CH_SICAKLIK, ADC_REF_1V5);

    long temp = ((long)ham * 150 - 51200L) / 1024;

    // Negatif sicaklik beklenmiyor (ic mekan) -> 0 olarak goster
    if (temp < 0) return 0;
    return (unsigned int)temp;

}

unsigned int isik_ham_oku(void) {
    return adc_oku(ADC_CH_ISIK, ADC_REF_VCC);
}

// Nem yuzdesi: 0% = Kuru, 100% = Suda/Islak
// Datasheet: Cikis nemle TERS orantili
// ============================================
// YUZDE HESAPLAMA (saf fonksiyon, ADC okumaz)
// ============================================

// Nem yuzdesi: 0% = Kuru, 100% = Islak (doymus toprak)
unsigned int nem_yuzde_hesapla(unsigned int ham) {
    if (ham >= NEM_KURU_HAM) return 0;      // Tam kuru
    if (ham <= NEM_ISLAK_HAM) return 100;   // Tam islak

    unsigned int pay = NEM_KURU_HAM - ham;
    unsigned int payda = NEM_KURU_HAM - NEM_ISLAK_HAM;
    return (unsigned int)((unsigned long)pay * 100 / payda);
}

// Isik yuzdesi: 0% = Karanlik, 100% = Aydinlik
// (Varsayim: pull-up devre, karanlik=yuksek ADC)
unsigned int isik_yuzde_hesapla(unsigned int ham) {
    if (ham >= ISIK_KARANLIK_HAM) return 0;
    if (ham <= ISIK_AYDINLIK_HAM) return 100;

    unsigned int pay = ISIK_KARANLIK_HAM - ham;
    unsigned int payda = ISIK_KARANLIK_HAM - ISIK_AYDINLIK_HAM;
    return (unsigned int)((unsigned long)pay * 100 / payda);
}
