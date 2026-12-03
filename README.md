# Meja Kerja Naik-Turun Otomatis — ESP32 + L298N + Motor DC 12V + Limit Switch + Tombol

Punggungmu pegal karena mejamu tidak bisa naik-turun? Meja ini naik
sendiri saat kamu pencet tombol, dan berhenti sendiri di ujungnya.
ESP32 membaca tombol dan limit switch, lalu memutar motor DC lewat
driver L298N. Dua limit switch di ujung atas dan ujung bawah mematikan
motor sendiri begitu meja mentok, buzzer berbunyi sekali sebagai tanda,
dan LCD menampilkan status plus perkiraan posisi meja dalam persen.

> 🎥 **Video demo (YouTube Shorts):** https://www.youtube.com/shorts/vN6PccPvn9A

## Angka yang dipakai alat ini

- L298N: driver jembatan-H ganda, tegangan motor **5–35 V**,
  arus sampai **2 A** per kanal, tegangan jatuh sekitar 2 V di output.
- Motor DC 12 V: arah putar dibalik dengan membalik polaritas — itulah
  yang dilakukan dua pin IN1/IN2 L298N; kecepatan diatur lewat PWM
  di ENA (**5000 Hz**, resolusi 8 bit, duty 200 dari 255).
- Limit switch: saklar mekanis, kontak menutup saat tuas tertekan;
  dipakai sebagai sensor ujung (atas dan bawah) supaya motor berhenti
  sendiri.
- LCD I2C 0x27: backpack PCF8574, SDA GPIO21, SCL GPIO22.
- Waktu tempuh penuh **12 detik** adalah konstanta desain di sketch
  (`WAKTU_PERJALANAN_PENUH_MS` = 12000) — estimasi posisi dihitung dari
  waktu jalan motor, kalibrasi di tempat bila kecepatan motormu berbeda.
- Tombol dan limit switch aktif LOW (INPUT_PULLUP internal ESP32).
- Buzzer bunyi **200 ms** tiap kali meja mentok di ujung.

## Cara kerja

Pencet tombol NAIK, motor memutar maju (IN1 HIGH, IN2 LOW) dan meja
naik; pencet tombol TURUN, arah dibalik (IN1 LOW, IN2 HIGH) dan meja
turun. Lepas tombol, motor berhenti. Begitu limit switch atas tersentuh
saat naik — atau limit switch bawah saat turun — motor langsung
dimatikan, posisi dikunci di 100% atau 0%, dan buzzer berbunyi sekali.
Selama motor jalan, LCD diperbarui tiap 200 ms: baris pertama status
(NAIK / TURUN / BERHENTI / MENTOK ATAS / MENTOK BAWAH), baris kedua
perkiraan posisi dalam persen. Tombol dan limit switch di-debounce
50 ms supaya getaran mekanis tidak memicu gerak palsu.

Bila `USE_TELEGRAM` di sketch diisi 1, alat juga mengirim pesan saat
nyala dan saat meja mentok limit ke Telegram (posisi ujung + motor
berhenti). Default 0: alat bekerja penuh hanya dengan tombol dan LCD.

## Wiring

| Komponen | Pin modul | ESP32 / lain |
|---|---|---|
| L298N | IN1 | GPIO26 |
| L298N | IN2 | GPIO27 |
| L298N | ENA (PWM) | GPIO25 |
| L298N | 12V | Adaptor 12V 2A |
| L298N | GND | GND bersama |
| L298N | OUT1 / OUT2 | Motor DC 12V |
| Limit switch atas | S | GPIO32 |
| Limit switch atas | GND | GND |
| Limit switch bawah | S | GPIO33 |
| Limit switch bawah | GND | GND |
| Tombol NAIK | kaki sinyal | GPIO13 |
| Tombol NAIK | kaki GND | GND |
| Tombol TURUN | kaki sinyal | GPIO14 |
| Tombol TURUN | kaki GND | GND |
| LCD I2C (0x27) | SDA | GPIO21 |
| LCD I2C (0x27) | SCL | GPIO22 |
| LCD I2C (0x27) | VCC | 3V3 |
| LCD I2C (0x27) | GND | GND |
| Buzzer aktif HIGH | + | GPIO4 |
| Buzzer aktif HIGH | - | GND |
| ESP32 | USB | Catu 5V |

Motor 12V HARUS dari adaptor sendiri — JANGAN dicatu dari pin 5V ESP32.

Skema lengkap: [schematic.png](schematic.png)

## Konfigurasi

Semua pengaturan ada di bagian atas sketch, tanpa magic number:

- `USE_TELEGRAM` — 0 tanpa Telegram (default), 1 kirim pesan ke Telegram.
- `PIN_L298N_IN1` / `PIN_L298N_IN2` / `PIN_L298N_ENA` — 26 / 27 / 25.
- `PIN_LIMIT_ATAS` / `PIN_LIMIT_BAWAH` — 32 / 33.
- `PIN_TOMBOL_NAIK` / `PIN_TOMBOL_TURUN` — 13 / 14.
- `PIN_BUZZER` — 4 (aktif HIGH).
- `FREKUENSI_PWM_HZ` / `RESOLUSI_PWM_BIT` / `DUTY_MOTOR` — 5000 / 8 / 200.
- `WAKTU_PERJALANAN_PENUH_MS` — 12000 (12 detik bawah-ke-atas).
- `DEBOUNCE_MS` — 50.
- `BUNYI_LIMIT_MS` — 200.
- `INTERVAL_LCD_MS` — 200.
- `WIFI_SSID` / `WIFI_PASS` / `BOT_TOKEN` / `CHAT_ID` — isi bila
  `USE_TELEGRAM` 1.

## Compile terverifikasi

Diuji dengan arduino-cli 1.6.0, ESP32 core 4.0.0, board esp32:esp32:esp32:

| Varian | Flash | RAM |
|---|---|---|
| Default (`USE_TELEGRAM 0`) | 325.671 byte (24% dari 1.310.720) | 24.820 byte (7% dari 327.680) |
| Telegram (`USE_TELEGRAM 1`) | 1.098.591 byte (83% dari 1.310.720) | 52.116 byte (15% dari 327.680) |

Sketch 12.704 byte.

## Library yang dipakai

Semua ada di folder [libraries/](libraries/) (folder library di top-level
zip, tinggal ekstrak ke folder libraries Arduino):

- LiquidCrystal_I2C 1.1.2
- UniversalTelegramBot 1.3.0 (hanya bila `USE_TELEGRAM` 1)
- ArduinoJson 6.21.5 (hanya bila `USE_TELEGRAM` 1)

## Lisensi

MIT — lihat [LICENSE](LICENSE).
