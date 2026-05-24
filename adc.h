#ifndef ADC_H_
#define ADC_H_

#define ADC_REF_VCC    0
#define ADC_REF_1V5    1

// ============================================
// SENSÖR KANAL TANIMLARI
// ============================================
// P1.0 LaunchPad'de LED'e bağlı olduğu için P1.3 kullanılıyor
#define ADC_CH_NEM        INCH_3   // P1.3 - Resistive Soil Moisture (HL-69 + YL-38)
#define ADC_CH_SICAKLIK   INCH_4   // P1.4 - LM35
#define ADC_CH_ISIK       INCH_5   // P1.5 - LDR

// ============================================
// KALIBRASYON SABITLERI
// ============================================
// Resistive Soil Moisture Sensor (HL-69 + YL-38) - 3.3V besleme
// Olcum: Kuru hava = 1019, Doymus toprak = 302
// Yon: kuru = yuksek ADC, islak = dusuk ADC
#define NEM_KURU_HAM     1019
#define NEM_ISLAK_HAM     302

#define ISIK_KARANLIK_HAM 785
#define ISIK_AYDINLIK_HAM 90

// ============================================
// FONKSIYON PROTOTIPLERI
// ============================================
void adc_init(void);
unsigned int adc_oku(unsigned int kanal, unsigned int ref);

// Ham deger okuma (donanim erisimi)
unsigned int nem_ham_oku(void);
unsigned int isik_ham_oku(void);
unsigned int sicaklik_oku(void);   // direkt Celsius dondurur

// Yuzde hesaplama (saf fonksiyon - ham deger parametre olarak alinir)
// Kullanim:
//   unsigned int ham = nem_ham_oku();
//   unsigned int yuzde = nem_yuzde_hesapla(ham);
unsigned int nem_yuzde_hesapla(unsigned int ham);
unsigned int isik_yuzde_hesapla(unsigned int ham);

#endif
