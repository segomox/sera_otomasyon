"""
=========================================================
  SERA OTOMASYON SISTEMI - Canli Izleme Arayuzu
=========================================================
  MSP430G2553 + HC-05 Bluetooth -> Windows COM port
  
  Veri formati:
    DATA,nem,isik,sicaklik,skor
    NOTIF,mesaj
  
  Kullanim:
    1. HC-05 Windows'a esleştirilmis olmali
    2. COM port numarasini PORT degiskenine yaz
    3. python sera_gui.py
  
  Cikis: pencereyi kapat veya Ctrl+C
=========================================================
"""

import serial
import threading
import time
from collections import deque
from datetime import datetime
import matplotlib.pyplot as plt
from matplotlib.animation import FuncAnimation

# ============================================================
# AYARLAR
# ============================================================
PORT       = 'COM10'      # HC-05 outgoing COM portu (PuTTY'de calisani)
BAUD       = 9600
WINDOW_SEC = 60           # son N saniye gosterilsin
DATA_PERIOD_SEC = 5       # MSP her 5 sn'de bir DATA yolluyor
MAX_POINTS = WINDOW_SEC // DATA_PERIOD_SEC + 2   # 12+2 = 14 nokta

# ============================================================
# PAYLASILAN VERI (thread arası)
# ============================================================
times  = deque(maxlen=MAX_POINTS)
nem    = deque(maxlen=MAX_POINTS)
isik   = deque(maxlen=MAX_POINTS)
skor   = deque(maxlen=MAX_POINTS)

# Anlik degerler (etikette gosterilecek)
son_deger = {'nem': 0, 'isik': 0, 'sicaklik': 0, 'skor': 0, 'zaman': '--:--:--'}

baslangic_zamani = time.time()
lock = threading.Lock()
calisiyor = True

# ============================================================
# SERIAL OKUMA THREAD'I
# ============================================================
def serial_okuyucu():
    """Arka planda surekli COM portunu okur, satirlari parse eder."""
    try:
        ser = serial.Serial(PORT, BAUD, timeout=1)
        print(f"[OK] {PORT} acildi, baud={BAUD}")
        print(f"[INFO] Veri bekleniyor...\n")
    except Exception as e:
        print(f"[HATA] {PORT} acilamadi: {e}")
        print("[BILGI] Aygit Yoneticisi'nden HC-05 outgoing port numarasini kontrol et")
        return
    
    while calisiyor:
        try:
            raw = ser.readline()
            if not raw:
                continue
            
            satir = raw.decode('ascii', errors='ignore').strip()
            if not satir:
                continue
            
            # ===== DATA satiri =====
            if satir.startswith('DATA,'):
                parcalar = satir[5:].split(',')
                if len(parcalar) == 4:
                    try:
                        n = int(parcalar[0])
                        l = int(parcalar[1])
                        t = int(parcalar[2])
                        s = int(parcalar[3])
                        
                        with lock:
                            simdi = time.time() - baslangic_zamani
                            times.append(simdi)
                            nem.append(n)
                            isik.append(l)
                            skor.append(s)
                            son_deger['nem']      = n
                            son_deger['isik']     = l
                            son_deger['sicaklik'] = t
                            son_deger['skor']     = s
                            son_deger['zaman']    = datetime.now().strftime('%H:%M:%S')
                    except ValueError:
                        pass
            
            # ===== NOTIF satiri =====
            elif satir.startswith('NOTIF,'):
                mesaj = satir[6:]
                zaman_str = datetime.now().strftime('%H:%M:%S')
                print(f"[{zaman_str}]  >>> {mesaj}")
        
        except Exception as e:
            print(f"[HATA] Okuma hatasi: {e}")
            time.sleep(0.5)
    
    ser.close()
    print("[INFO] Serial kapatildi")


# ============================================================
# GRAFIK GUNCELLEMESI
# ============================================================
fig, ax = plt.subplots(figsize=(10, 6))
fig.canvas.manager.set_window_title('Sera Otomasyon - Canli Izleme')

# Hat objeleri (renkli)
line_nem,  = ax.plot([], [], 'r-o', label='Nem %',  linewidth=2, markersize=5)
line_isik, = ax.plot([], [], 'b-s', label='Isik %', linewidth=2, markersize=5)
line_skor, = ax.plot([], [], 'k-^', label='Skor',   linewidth=2, markersize=5)

ax.set_xlabel('Zaman (sn)')
ax.set_ylabel('Deger (%) / Skor')
ax.set_ylim(-5, 105)
ax.grid(True, alpha=0.3)
ax.legend(loc='upper left')

# Anlik degerler icin alt yazi
info_text = fig.text(0.5, 0.02, '',
                     ha='center', fontsize=11, family='monospace',
                     bbox=dict(boxstyle='round', facecolor='lightyellow', alpha=0.8))

plt.subplots_adjust(bottom=0.18)


def animasyon(frame):
    with lock:
        if len(times) == 0:
            return line_nem, line_isik, line_skor, info_text
        
        t_list = list(times)
        n_list = list(nem)
        l_list = list(isik)
        s_list = list(skor)
        son = son_deger.copy()
    
    line_nem.set_data(t_list, n_list)
    line_isik.set_data(t_list, l_list)
    line_skor.set_data(t_list, s_list)
    
    # X ekseni sliding window: son WINDOW_SEC saniye
    t_son = t_list[-1]
    t_baslangic = max(0, t_son - WINDOW_SEC)
    ax.set_xlim(t_baslangic, t_son + 2)
    
    # Anlik degerler kutusu
    info_text.set_text(
        f"  Son guncelleme: {son['zaman']}    "
        f"Nem: {son['nem']:>3}%    "
        f"Isik: {son['isik']:>3}%    "
        f"Sicaklik: {son['sicaklik']:>2} C    "
        f"Skor: {son['skor']:>3}/100  "
    )
    
    ax.set_title('Sera Sensorleri - Son 60 Saniye',
                 fontsize=13, fontweight='bold')
    
    return line_nem, line_isik, line_skor, info_text


# ============================================================
# ANA AKIS
# ============================================================
if __name__ == '__main__':
    print("=" * 60)
    print("  SERA OTOMASYON - Canli Izleme")
    print("=" * 60)
    print(f"  Port: {PORT}")
    print(f"  Baud: {BAUD}")
    print(f"  Pencere: {WINDOW_SEC} saniye")
    print("=" * 60)
    print()
    
    # Serial okuyucu thread'i baslat
    t = threading.Thread(target=serial_okuyucu, daemon=True)
    t.start()
    
    # Animasyon (her 500 ms'de bir grafik yenilenir)
    anim = FuncAnimation(fig, animasyon, interval=500, cache_frame_data=False)
    
    try:
        plt.show()
    except KeyboardInterrupt:
        pass
    finally:
        calisiyor = False
        time.sleep(0.5)
        print("\n[INFO] Program kapatildi.")
