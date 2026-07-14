#define BLYNK_TEMPLATE_ID "TMPL6PYz00j39"
#define BLYNK_TEMPLATE_NAME "sistem okupansi ruangan"
#define BLYNK_AUTH_TOKEN    "LWbBHSf4JRWfCKamN-tETCTPnQbxPecu"
#define BLYNK_PRINT Serial

#include <WiFi.h>
#include <WiFiClient.h>
#include <BlynkSimpleEsp32.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <esp_now.h>

// --- KONFIGURASI OLED (128x32) ---
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 32
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// --- BITMAP ANIMASI EMOJI JOGET (16x16) ---
// Ekspresi 1: Senyum Santai
const unsigned char epd_bitmap_emoji_senyum [] PROGMEM = {
  0x0f, 0xf0, 0x30, 0x0c, 0x40, 0x02, 0x80, 0x01, 0x80, 0x01, 0x8a, 0x51, 0x80, 0x01, 0x80, 0x01, 
  0x84, 0x21, 0x82, 0x41, 0x41, 0x82, 0x40, 0x02, 0x30, 0x0c, 0x0f, 0xf0, 0x00, 0x00, 0x00, 0x00
};
// Ekspresi 2: Nyanyi / Kaget (Mulut Lebar)
const unsigned char epd_bitmap_emoji_kaget [] PROGMEM = {
  0x0f, 0xf0, 0x30, 0x0c, 0x40, 0x02, 0x80, 0x01, 0x80, 0x01, 0x8a, 0x51, 0x80, 0x01, 0x80, 0x01, 
  0x83, 0xc1, 0x84, 0x21, 0x84, 0x21, 0x43, 0xc2, 0x30, 0x0c, 0x0f, 0xf0, 0x00, 0x00, 0x00, 0x00
};
// Ekspresi 3: Kedip Genit (Wink)
const unsigned char epd_bitmap_emoji_kedip [] PROGMEM = {
  0x0f, 0xf0, 0x30, 0x0c, 0x40, 0x02, 0x80, 0x01, 0x80, 0x01, 0x8e, 0x51, 0x80, 0x01, 0x80, 0x01, 
  0x84, 0x21, 0x82, 0x41, 0x41, 0x82, 0x40, 0x02, 0x30, 0x0c, 0x0f, 0xf0, 0x00, 0x00, 0x00, 0x00
};
// Ekspresi 4: Kacamata Hitam (Cool / Thug Life)
const unsigned char epd_bitmap_emoji_cool [] PROGMEM = {
  0x0f, 0xf0, 0x30, 0x0c, 0x40, 0x02, 0x80, 0x01, 0xbf, 0xfd, 0xbf, 0xfd, 0xa0, 0x05, 0x80, 0x01, 
  0x84, 0x21, 0x82, 0x41, 0x41, 0x82, 0x40, 0x02, 0x30, 0x0c, 0x0f, 0xf0, 0x00, 0x00, 0x00, 0x00
};

// --- KREDENSIAL WIFI ---
char auth[] = BLYNK_AUTH_TOKEN;
char ssid[] = "Tselhome-A8E0"; 
char pass[] = "50030063";

// --- DEFINISI PIN ---
const int pinMasuk = 13;   
const int pinKeluar = 14;  
const int pinBuzzer = 15;  

// --- VARIABEL LOGIKA & STATUS ---
int jumlahObjek = 0;
int kapasitasMaksimal = 20; 
String statusRuangan = "Kosong";

bool statusMasuk = false;
bool statusKeluar = false;
unsigned long waktuMulai = 0;
const unsigned long timeoutIR = 2000; 

bool aiVerified = false;
unsigned long waktuTerakhirAI = 0;
const unsigned long timeoutAI = 5000;

// --- VARIABEL MESIN ANIMASI ---
unsigned long waktuAnimasi = 0;
int frameCounter = 0; 

typedef struct struct_message {
  int trigger;
} struct_message;
struct_message dataTerima;

// --- FUNGSI UPDATE LAYAR (DASHBOARD + EMOJI JOGET) ---
void updateLayar() {
  if (jumlahObjek <= 1) statusRuangan = "Kosong";
  else if (jumlahObjek <= 5) statusRuangan = "Sedikit";
  else if (jumlahObjek <= 14) statusRuangan = "Sedang";
  else statusRuangan = "Penuh";

  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(WHITE);
  
  // Teks Kiri
  display.setCursor(0, 0);
  display.print("Status: ");
  display.print(statusRuangan);

  display.setCursor(0, 10);
  display.print("Total: ");
  display.print(jumlahObjek);
  if(aiVerified) display.print(" [AI OK]"); 

  // Bar Grafik Kapasitas
  int barWidth = map(jumlahObjek, 0, kapasitasMaksimal, 0, 95); 
  if (barWidth > 95) barWidth = 95; 
  if (barWidth < 0) barWidth = 0;
  display.drawRect(0, 22, 95, 8, WHITE);       
  display.fillRect(0, 22, barWidth, 8, WHITE); 

  // --- LOGIKA LOMPATAN & EKSPRESI EMOJI ---
  int emojiY = 4; // Posisi Y default
  const unsigned char* currentBitmap = epd_bitmap_emoji_senyum;

  if (frameCounter == 0) {
    emojiY = 4; // Posisi tengah santai
    currentBitmap = epd_bitmap_emoji_senyum;
  } else if (frameCounter == 1) {
    emojiY = 1; // Loncat ke atas!
    currentBitmap = epd_bitmap_emoji_kaget;
  } else if (frameCounter == 2) {
    emojiY = 4; // Mendarat di tengah
    currentBitmap = epd_bitmap_emoji_kedip;
  } else if (frameCounter == 3) {
    emojiY = 7; // Nge-beat ke bawah!
    currentBitmap = epd_bitmap_emoji_cool;
  }
  
  // Render Emoji di koordinat X: 108 dan Y yang melompat-lompat
  display.drawBitmap(108, emojiY, currentBitmap, 16, 16, WHITE);
  
  display.display();
}

// --- FUNGSI UPDATE BLYNK ---
void updateBlynk() {
  if (Blynk.connected()) {
    Blynk.virtualWrite(V0, jumlahObjek);
    Blynk.virtualWrite(V1, statusRuangan); 
  }
}

void bunyikanBuzzer(int durasi) {
  digitalWrite(pinBuzzer, HIGH);
  delay(durasi);
  digitalWrite(pinBuzzer, LOW);
}

void OnDataRecv(const uint8_t * mac, const uint8_t *incomingData, int len) {
  memcpy(&dataTerima, incomingData, sizeof(dataTerima));
  if(dataTerima.trigger == 1) {
    Serial.println("Validasi Kamera: Mahasiswa Terlihat!");
    aiVerified = true;
    waktuTerakhirAI = millis(); 
    updateLayar(); 
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(pinMasuk, INPUT_PULLUP);
  pinMode(pinKeluar, INPUT_PULLUP);
  pinMode(pinBuzzer, OUTPUT);
  digitalWrite(pinBuzzer, LOW);

  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("OLED Tidak Terdeteksi!");
    for(;;);
  }

  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(WHITE);
  display.setCursor(5, 12);
  display.println("Sistem Booting...");
  display.display();
  delay(1000);

  Blynk.begin(auth, ssid, pass);
  delay(500);

  WiFi.mode(WIFI_AP_STA); 
  if (esp_now_init() != ESP_OK) {
    Serial.println("Error memulai ESP-NOW");
    return;
  }
  esp_now_register_recv_cb(OnDataRecv);

  updateLayar();
  updateBlynk();
  Serial.println("Sistem Utama Siap!");
}

void loop() {
  Blynk.run(); 

  // --- TRIGGER ANIMASI SUPER CEPAT (Setiap 200 milidetik) ---
  if (millis() - waktuAnimasi > 200) {
    frameCounter++;
    if (frameCounter > 3) frameCounter = 0; 
    updateLayar();
    waktuAnimasi = millis();
  }

  // --- LOGIKA KEDALUWARSA AI ---
  if (aiVerified && (millis() - waktuTerakhirAI > timeoutAI)) {
    aiVerified = false;
    Serial.println("Validasi AI kedaluwarsa.");
    updateLayar(); 
  }

  // --- LOGIKA SENSOR IR ---
  int bacaMasuk = digitalRead(pinMasuk);   
  int bacaKeluar = digitalRead(pinKeluar); 

  if (bacaMasuk == LOW && !statusMasuk && !statusKeluar) {
    statusMasuk = true;
    waktuMulai = millis(); 
    delay(100); 
  }

  if (bacaKeluar == LOW && !statusKeluar && !statusMasuk) {
    statusKeluar = true;
    waktuMulai = millis();
    delay(100); 
  }

  if (statusMasuk && bacaKeluar == LOW) {
    if (aiVerified) { 
      jumlahObjek++;
      Serial.print("Mahasiswa SAH Masuk! Total: ");
      Serial.println(jumlahObjek);
      
      aiVerified = false; 
      updateLayar(); 
      updateBlynk(); 
      bunyikanBuzzer(150); 
    } else {
      Serial.println("Objek masuk ditolak!");
    }
    statusMasuk = false; 
    delay(200); 
  }

  if (statusKeluar && bacaMasuk == LOW) {
    if (aiVerified) { 
      if (jumlahObjek > 0) jumlahObjek--;
      Serial.print("Mahasiswa SAH Keluar! Total: ");
      Serial.println(jumlahObjek);
      
      aiVerified = false; 
      updateLayar();
      updateBlynk();
      bunyikanBuzzer(80); delay(80); bunyikanBuzzer(80); 
    } else {
      Serial.println("Objek keluar ditolak!");
    }
    statusKeluar = false; 
    delay(200);
  }

  if ((statusMasuk || statusKeluar) && (millis() - waktuMulai > timeoutIR)) {
    statusMasuk = false;
    statusKeluar = false;
    Serial.println("Deteksi lintasan batal.");
  }
}