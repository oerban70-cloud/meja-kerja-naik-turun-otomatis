// MejaKerjaNaikTurun — Meja kerja naik-turun otomatis
// ESP32 + driver L298N + motor DC 12V + 2 limit switch + 2 tombol
// + LCD I2C 0x27 + buzzer
// ---------------------------------------------------------------------------
// Duduk berjam-jam di meja yang tingginya tidak pas bikin punggung pegal.
// Alat ini menggerakkan meja naik-turun dengan motor DC: pencet tombol
// NAIK, meja naik; pencet tombol TURUN, meja turun. Dua limit switch di
// ujung atas dan ujung bawah mematikan motor sendiri begitu meja mentok,
// buzzer berbunyi sekali sebagai tanda, dan LCD menampilkan status plus
// perkiraan posisi meja dalam persen.
//
// Cara kerja: ESP32 membaca dua tombol (aktif LOW, INPUT_PULLUP) dan dua
// limit switch (aktif LOW). Tombol NAIK memutar motor maju (IN1 HIGH,
// IN2 LOW), tombol TURUN membalik arah (IN1 LOW, IN2 HIGH). Kecepatan
// motor diatur lewat PWM di pin ENA L298N. Begitu limit switch tersentuh,
// motor langsung dimatikan dan buzzer berbunyi pendek. Posisi meja
// diperkirakan dari waktu jalan motor: perjalanan penuh bawah-ke-atas
// dianggap 12 detik (konstanta WAKTU_PERJALANAN_PENUH_MS — kalibrasi di
// tempat bila kecepatan motormu berbeda).
//
// Wiring (lihat schematic.png):
//   L298N: IN1 -> GPIO26, IN2 -> GPIO27, ENA -> GPIO25 (PWM),
//     12V -> adaptor 12V 2A, GND -> GND bersama ESP32,
//     OUT1/OUT2 -> motor DC 12V.
//   Limit switch atas -> GPIO32, limit switch bawah -> GPIO33
//     (satu kaki ke pin, satu kaki ke GND, aktif LOW).
//   Tombol NAIK -> GPIO13, tombol TURUN -> GPIO14
//     (satu kaki ke pin, satu kaki ke GND, aktif LOW).
//   LCD I2C 0x27: SDA -> GPIO21, SCL -> GPIO22, VCC -> 5V, GND -> GND.
//   Buzzer aktif HIGH: kaki + -> GPIO4, kaki - -> GND.
//   ESP32 dicatu USB 5V. Motor 12V HARUS dari adaptor sendiri —
//   JANGAN dicatu dari pin 5V ESP32.
//
// Library yang dipakai:
//   LiquidCrystal_I2C 1.1.2 (LCD 16x2, alamat 0x27)
//   UniversalTelegramBot 1.3.0 + ArduinoJson 6.21.5 (hanya bila
//   USE_TELEGRAM 1)
// ---------------------------------------------------------------------------

// ------------------------- Saklar fitur ------------------------------------
// 1 = kirim pesan ke Telegram saat alat nyala dan saat meja mentok limit
//     (butuh WiFi + token bot),
// 0 = tanpa Telegram, alat bekerja penuh hanya dengan tombol dan LCD.
#define USE_TELEGRAM 0

#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ------------------------- Konfigurasi -------------------------------------
// Pin driver L298N (kanal A: IN1, IN2 arah; ENA kecepatan PWM).
constexpr uint8_t PIN_L298N_IN1 = 26;  // Arah putar motor
constexpr uint8_t PIN_L298N_IN2 = 27;  // Arah putar motor (lawan IN1)
constexpr uint8_t PIN_L298N_ENA = 25;  // PWM kecepatan motor

// Pin limit switch (ujung atas dan ujung bawah, aktif LOW).
constexpr uint8_t PIN_LIMIT_ATAS  = 32;  // Tersentuh saat meja di atas
constexpr uint8_t PIN_LIMIT_BAWAH = 33;  // Tersentuh saat meja di bawah

// Pin tombol (aktif LOW, INPUT_PULLUP internal).
constexpr uint8_t PIN_TOMBOL_NAIK = 13;  // Tekan = meja naik
constexpr uint8_t PIN_TOMBOL_TURUN = 14; // Tekan = meja turun

// Pin I2C LCD (pin default Wire ESP32).
constexpr uint8_t PIN_I2C_SDA = 21;
constexpr uint8_t PIN_I2C_SCL = 22;

// Pin buzzer aktif HIGH: bunyi pendek saat meja mentok limit.
constexpr uint8_t PIN_BUZZER = 4;

// Alamat I2C LCD 16x2 (backpack PCF8574).
constexpr uint8_t ALAMAT_LCD = 0x27;
constexpr uint8_t LCD_KOLOM = 16;
constexpr uint8_t LCD_BARIS = 2;

// PWM motor: frekuensi dan resolusi ENA L298N.
constexpr uint32_t FREKUENSI_PWM_HZ = 5000;
constexpr uint8_t RESOLUSI_PWM_BIT = 8;
constexpr uint8_t DUTY_MOTOR = 200;  // dari 255 (sekitar 78%)

// Waktu tempuh penuh bawah-ke-atas, dalam milidetik (12 detik).
// Dipakai untuk memperkirakan posisi meja 0-100%.
constexpr uint32_t WAKTU_PERJALANAN_PENUH_MS = 12000;

// Debounce tombol dan limit switch, dalam milidetik.
constexpr uint32_t DEBOUNCE_MS = 50;

// Lama buzzer berbunyi saat meja mentok limit, dalam milidetik.
constexpr uint32_t BUNYI_LIMIT_MS = 200;

// Jeda antar pembaruan LCD, dalam milidetik.
constexpr uint32_t INTERVAL_LCD_MS = 200;

// Batas coba sambung WiFi (Telegram saja), dalam milidetik.
constexpr uint32_t WIFI_TIMEOUT_MS = 15000;

// Isi WiFi + Telegram di bawah ini bila USE_TELEGRAM 1.
const char *WIFI_SSID = "NAMA_WIFI";
const char *WIFI_PASS = "PASSWORD_WIFI";
const char *BOT_TOKEN = "TOKEN_BOT_TELEGRAM";
const char *CHAT_ID = "CHAT_ID_TELEGRAM";

LiquidCrystal_I2C lcd(ALAMAT_LCD, LCD_KOLOM, LCD_BARIS);

// Keadaan gerak meja.
enum class Gerak : uint8_t { BERHENTI, NAIK, TURUN };
Gerak gerakSekarang = Gerak::BERHENTI;

// Perkiraan posisi meja 0 (bawah) sampai 100 (atas), dalam persen.
uint8_t posisiPersen = 0;

// Posisi saat motor mulai jalan — estimasi dihitung dari titik ini.
uint8_t posisiAwalPersen = 0;

// Pencatat waktu untuk estimasi posisi dan debounce.
uint32_t waktuGerakMulaiMs = 0;       // Kapan motor mulai jalan
uint32_t waktuLcdTerakhirMs = 0;      // Jadwal pembaruan LCD
uint32_t waktuTombolTerakhirMs = 0;   // Debounce tombol
uint32_t waktuLimitTerakhirMs = 0;    // Debounce limit switch
bool tombolNaikTerakhir = false;      // Keadaan tombol NAIK sebelumnya
bool tombolTurunTerakhir = false;     // Keadaan tombol TURUN sebelumnya
bool limitAtasTerakhir = false;       // Keadaan limit atas sebelumnya
bool limitBawahTerakhir = false;      // Keadaan limit bawah sebelumnya

#if USE_TELEGRAM
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>
#include <ArduinoJson.h>
WiFiClientSecure telegramClient;
UniversalTelegramBot bot(BOT_TOKEN, telegramClient);

// Sambung WiFi dengan batas waktu supaya alat tidak macet di sini.
bool sambungWiFi() {
  if (WiFi.status() == WL_CONNECTED) {
    return true;
  }
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  const uint32_t mulai = millis();
  while (WiFi.status() != WL_CONNECTED &&
         millis() - mulai < WIFI_TIMEOUT_MS) {
    delay(500);
  }
  return WiFi.status() == WL_CONNECTED;
}

// Kirim satu pesan Telegram; diam bila WiFi putus (meja tetap jalan).
void kirimTelegram(const String &pesan) {
  if (WiFi.status() != WL_CONNECTED) {
    return;
  }
  bot.sendMessage(CHAT_ID, pesan, "");
}
#else
void kirimTelegram(const String &) {}
#endif

// ------------------------- Motor -------------------------------------------
// Putar motor ke arah naik (IN1 HIGH, IN2 LOW) dengan PWM ENA.
void motorNaik() {
  digitalWrite(PIN_L298N_IN1, HIGH);
  digitalWrite(PIN_L298N_IN2, LOW);
  ledcWrite(PIN_L298N_ENA, DUTY_MOTOR);
}

// Putar motor ke arah turun (IN1 LOW, IN2 HIGH) dengan PWM ENA.
void motorTurun() {
  digitalWrite(PIN_L298N_IN1, LOW);
  digitalWrite(PIN_L298N_IN2, HIGH);
  ledcWrite(PIN_L298N_ENA, DUTY_MOTOR);
}

// Matikan motor: kedua pin arah LOW dan PWM nol.
void motorBerhenti() {
  digitalWrite(PIN_L298N_IN1, LOW);
  digitalWrite(PIN_L298N_IN2, LOW);
  ledcWrite(PIN_L298N_ENA, 0);
}

// ------------------------- Posisi ------------------------------------------
// Perbarui perkiraan posisi dari lama motor berjalan sejak mulai gerak.
// NAIK menambah persen, TURUN mengurangi persen, dijaga 0-100.
void perbaruiPosisi() {
  if (gerakSekarang == Gerak::BERHENTI) {
    return;
  }
  const uint32_t lamaJalanMs = millis() - waktuGerakMulaiMs;
  const uint32_t persenJalan =
      (lamaJalanMs * 100UL) / WAKTU_PERJALANAN_PENUH_MS;
  if (gerakSekarang == Gerak::NAIK) {
    const uint32_t baru = (uint32_t)posisiAwalPersen + persenJalan;
    posisiPersen = (baru >= 100) ? 100 : (uint8_t)baru;
  } else {
    posisiPersen = (persenJalan >= posisiAwalPersen)
                       ? 0
                       : (uint8_t)(posisiAwalPersen - persenJalan);
  }
}

// ------------------------- Buzzer & LCD ------------------------------------
// Bunyi pendek sekali sebagai tanda meja mentok di ujung.
void bunyiLimit() {
  digitalWrite(PIN_BUZZER, HIGH);
  delay(BUNYI_LIMIT_MS);
  digitalWrite(PIN_BUZZER, LOW);
}

// Tampilkan status dan posisi di LCD 16x2.
// Baris 1: NAIK / TURUN / BERHENTI / MENTOK ATAS / MENTOK BAWAH
// Baris 2: Posisi: XX%
void tampilkanLCD(const char *status) {
  lcd.setCursor(0, 0);
  lcd.print(status);
  for (uint8_t i = strlen(status); i < LCD_KOLOM; i++) {
    lcd.print(' ');
  }
  lcd.setCursor(0, 1);
  char baris[17];
  snprintf(baris, sizeof(baris), "Posisi: %u%%", posisiPersen);
  lcd.print(baris);
  for (uint8_t i = strlen(baris); i < LCD_KOLOM; i++) {
    lcd.print(' ');
  }
}

// ------------------------- Gerak -------------------------------------------
// Mulai gerak ke arah yang diminta; diam bila sudah mentok di ujung itu.
void mulaiGerak(Gerak arah) {
  if (arah == Gerak::NAIK && digitalRead(PIN_LIMIT_ATAS) == LOW) {
    tampilkanLCD("MENTOK ATAS");
    return;
  }
  if (arah == Gerak::TURUN && digitalRead(PIN_LIMIT_BAWAH) == LOW) {
    tampilkanLCD("MENTOK BAWAH");
    return;
  }
  gerakSekarang = arah;
  waktuGerakMulaiMs = millis();
  posisiAwalPersen = posisiPersen;
  if (arah == Gerak::NAIK) {
    motorNaik();
    tampilkanLCD("NAIK");
  } else {
    motorTurun();
    tampilkanLCD("TURUN");
  }
}

// Berhenti karena mentok limit: kunci posisi ujung, bunyi, kabari Telegram.
void berhentiKarenaLimit(bool diAtas) {
  motorBerhenti();
  gerakSekarang = Gerak::BERHENTI;
  posisiPersen = diAtas ? 100 : 0;
  tampilkanLCD(diAtas ? "MENTOK ATAS" : "MENTOK BAWAH");
  bunyiLimit();
  Serial.println(diAtas ? "Meja mentok atas." : "Meja mentok bawah.");
  kirimTelegram(diAtas ? "Meja kerja mentok atas, motor berhenti."
                       : "Meja kerja mentok bawah, motor berhenti.");
}

// Cek limit switch: bila yang searah gerak tersentuh, berhenti.
// Debounce 50 ms supaya getaran mekanis tidak memicu berhenti palsu.
void cekLimitSwitch() {
  const uint32_t sekarangMs = millis();
  const bool atas = digitalRead(PIN_LIMIT_ATAS) == LOW;
  const bool bawah = digitalRead(PIN_LIMIT_BAWAH) == LOW;
  if (sekarangMs - waktuLimitTerakhirMs < DEBOUNCE_MS) {
    return;
  }
  if (atas != limitAtasTerakhir || bawah != limitBawahTerakhir) {
    waktuLimitTerakhirMs = sekarangMs;
    limitAtasTerakhir = atas;
    limitBawahTerakhir = bawah;
  }
  if (gerakSekarang == Gerak::NAIK && atas) {
    berhentiKarenaLimit(true);
  } else if (gerakSekarang == Gerak::TURUN && bawah) {
    berhentiKarenaLimit(false);
  }
}

// Cek tombol: tekan NAIK mulai naik, tekan TURUN mulai turun, lepas tombol
// berhenti. Debounce 50 ms supaya satu tekanan tidak terbaca berkali-kali.
void cekTombol() {
  const uint32_t sekarangMs = millis();
  const bool naik = digitalRead(PIN_TOMBOL_NAIK) == LOW;
  const bool turun = digitalRead(PIN_TOMBOL_TURUN) == LOW;
  if (sekarangMs - waktuTombolTerakhirMs < DEBOUNCE_MS) {
    return;
  }
  if (naik != tombolNaikTerakhir || turun != tombolTurunTerakhir) {
    waktuTombolTerakhirMs = sekarangMs;
    tombolNaikTerakhir = naik;
    tombolTurunTerakhir = turun;
  }
  if (naik && gerakSekarang != Gerak::NAIK) {
    mulaiGerak(Gerak::NAIK);
  } else if (turun && gerakSekarang != Gerak::TURUN) {
    mulaiGerak(Gerak::TURUN);
  } else if (!naik && !turun && gerakSekarang != Gerak::BERHENTI) {
    motorBerhenti();
    gerakSekarang = Gerak::BERHENTI;
    tampilkanLCD("BERHENTI");
  }
}

// ------------------------- setup / loop ------------------------------------
void setup() {
  Serial.begin(115200);
  delay(500);

  pinMode(PIN_L298N_IN1, OUTPUT);
  pinMode(PIN_L298N_IN2, OUTPUT);
  pinMode(PIN_LIMIT_ATAS, INPUT_PULLUP);
  pinMode(PIN_LIMIT_BAWAH, INPUT_PULLUP);
  pinMode(PIN_TOMBOL_NAIK, INPUT_PULLUP);
  pinMode(PIN_TOMBOL_TURUN, INPUT_PULLUP);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
  motorBerhenti();

  // PWM ENA L298N (ESP32 core 4.x: ledcAttach mengikat pin ke channel).
  ledcAttach(PIN_L298N_ENA, FREKUENSI_PWM_HZ, RESOLUSI_PWM_BIT);
  ledcWrite(PIN_L298N_ENA, 0);

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  lcd.init();
  lcd.backlight();
  tampilkanLCD("BERHENTI");

#if USE_TELEGRAM
  telegramClient.setInsecure();
  if (sambungWiFi()) {
    kirimTelegram("Meja kerja naik-turun nyala. Pencet tombol NAIK atau TURUN.");
  } else {
    Serial.println("WiFi gagal, Telegram mati — tombol dan LCD tetap jalan.");
  }
#endif

  Serial.println("Meja kerja naik-turun siap.");
}

void loop() {
  cekTombol();
  cekLimitSwitch();
  perbaruiPosisi();

  // Perbarui LCD tiap 200 ms supaya posisi persen bergerak halus.
  const uint32_t sekarangMs = millis();
  if (sekarangMs - waktuLcdTerakhirMs >= INTERVAL_LCD_MS) {
    waktuLcdTerakhirMs = sekarangMs;
    if (gerakSekarang == Gerak::NAIK) {
      tampilkanLCD("NAIK");
    } else if (gerakSekarang == Gerak::TURUN) {
      tampilkanLCD("TURUN");
    }
  }
}
