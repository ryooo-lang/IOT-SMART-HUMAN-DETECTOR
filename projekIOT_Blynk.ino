/*
* ESP32 cam object detection code - Horizontal Counter Mode (Sumbu X)
* CLEAN CODE - OLED UPDATED & BLYNK IOT INTEGRATED
*/

/* --- KONFIGURASI BLYNK (ISI DENGAN DATA ANDA) --- */
#define BLYNK_TEMPLATE_ID "TMPL6PYz00j39"
#define BLYNK_TEMPLATE_NAME "kebab"
#define BLYNK_AUTH_TOKEN "LWbBHSf4JRWfCKamN-tETCTPnQbxPecu"

#define BLYNK_PRINT Serial
#include <WiFi.h>
#include <WiFiClient.h>
#include <BlynkSimpleEsp32.h>

char ssid[] = "ELEKTRO-DH";
char pass[] = "elektr0unud";
/* ------------------------------------------------ */

#include <SistemOkupansiRuangan_inferencing.h> 
#include "edge-impulse-sdk/dsp/image/image.hpp"
#include "esp_camera.h"

#define CAMERA_MODEL_AI_THINKER 

#if defined(CAMERA_MODEL_AI_THINKER)
#define PWDN_GPIO_NUM 32
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM 0
#define SIOD_GPIO_NUM 26
#define SIOC_GPIO_NUM 27
#define Y9_GPIO_NUM 35
#define Y8_GPIO_NUM 34
#define Y7_GPIO_NUM 39
#define Y6_GPIO_NUM 36
#define Y5_GPIO_NUM 21
#define Y4_GPIO_NUM 19
#define Y3_GPIO_NUM 18
#define Y2_GPIO_NUM 5
#define VSYNC_GPIO_NUM 25
#define HREF_GPIO_NUM 23
#define PCLK_GPIO_NUM 22
#endif

#define EI_CAMERA_RAW_FRAME_BUFFER_COLS 320
#define EI_CAMERA_RAW_FRAME_BUFFER_ROWS 240
#define EI_CAMERA_FRAME_BYTE_SIZE 3

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#define I2C_SDA 15
#define I2C_SCL 14
TwoWire I2Cbus = TwoWire(0);

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 32  
#define OLED_RESET -1
#define SCREEN_ADDRESS 0x3C
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &I2Cbus, OLED_RESET);

/* Variabel Utama Counter Horizontal Sumbu X */
int total_mahasiswa = 0;
const int GARIS_A_KIRI = 25;   
const int GARIS_B_KANAN = 70;  
int posisi_sebelumnya = 0; 
bool sedang_diproses = false;

static bool debug_nn = false;  
static bool is_initialised = false;
uint8_t *snapshot_buf;  

static camera_config_t camera_config = {
  .pin_pwdn = PWDN_GPIO_NUM,
  .pin_reset = RESET_GPIO_NUM,
  .pin_xclk = XCLK_GPIO_NUM,
  .pin_sscb_sda = SIOD_GPIO_NUM,
  .pin_sscb_scl = SIOC_GPIO_NUM,
  .pin_d7 = Y9_GPIO_NUM,
  .pin_d6 = Y8_GPIO_NUM,
  .pin_d5 = Y7_GPIO_NUM,
  .pin_d4 = Y6_GPIO_NUM,
  .pin_d3 = Y5_GPIO_NUM,
  .pin_d2 = Y4_GPIO_NUM,
  .pin_d1 = Y3_GPIO_NUM,
  .pin_d0 = Y2_GPIO_NUM,
  .pin_vsync = VSYNC_GPIO_NUM,
  .pin_href = HREF_GPIO_NUM,
  .pin_pclk = PCLK_GPIO_NUM,
  .xclk_freq_hz = 20000000,
  .ledc_timer = LEDC_TIMER_0,
  .ledc_channel = LEDC_CHANNEL_0,
  .pixel_format = PIXFORMAT_JPEG,  
  .frame_size = FRAMESIZE_QVGA,    
  .jpeg_quality = 12,  
  .fb_count = 1,       
  .fb_location = CAMERA_FB_IN_PSRAM,
  .grab_mode = CAMERA_GRAB_WHEN_EMPTY,
};

bool ei_camera_init(void);
void ei_camera_deinit(void);
bool ei_camera_capture(uint32_t img_width, uint32_t img_height, uint8_t *out_buf);
static int ei_camera_get_data(size_t offset, size_t length, float *out_ptr);

// Fungsi untuk memperbarui tampilan OLED dan Mengirim Data ke Blynk
void updateOLED() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  
  String teksStatus = "Status : ";
  // Menutupi rentang angka 0 hingga tak terhingga
  if (total_mahasiswa <= 3) {
    teksStatus += "Kosong";
  } else if (total_mahasiswa >= 4 && total_mahasiswa <= 15) {
    teksStatus += "Sedang";
  } else {
    teksStatus += "Penuh";
  }
  
  display.print(teksStatus);
  
  // Mencetak Angka
  display.setTextSize(2);
  display.setCursor(0, 16);
  display.print(total_mahasiswa);
  
  // Mencetak Teks Mahasiswa di sebelahnya dengan ukuran kecil agar muat di layar
  display.setTextSize(1);
  display.setCursor(40, 20); 
  display.print("Mahasiswa");
  display.display();

  // Kirim data secara real-time ke aplikasi Blynk
  Blynk.virtualWrite(V0, total_mahasiswa); // Kirim angka ke Virtual Pin V0
  Blynk.virtualWrite(V1, teksStatus);      // Kirim status teks ke Virtual Pin V1
}

void setup() {
  Serial.begin(115200);
  
  pinMode(14, INPUT_PULLUP);
  pinMode(15, INPUT_PULLUP);

  I2Cbus.begin(I2C_SDA, I2C_SCL, 100000);

  if (!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
    while (true);
  }

  Serial.println("Menghubungkan ke WiFi dan Blynk...");
  Blynk.begin(BLYNK_AUTH_TOKEN, ssid, pass);

  if (ei_camera_init() == false) {
    ei_printf("Failed to initialize Camera!\r\n");
  }
  
  updateOLED(); // Panggil fungsi pertama kali saat booting
}

void loop() {
  // Rutin pemeliharaan koneksi Blynk wajib ditaruh di awal loop
  Blynk.run();

  if (ei_sleep(5) != EI_IMPULSE_OK) {
    return;
  }

  snapshot_buf = (uint8_t *)malloc(320 * 240 * 3);
  if (snapshot_buf == nullptr) {
    return;
  }

  ei::signal_t signal;
  signal.total_length = EI_CLASSIFIER_INPUT_WIDTH * EI_CLASSIFIER_INPUT_HEIGHT;
  signal.get_data = &ei_camera_get_data;

  if (ei_camera_capture((size_t)EI_CLASSIFIER_INPUT_WIDTH, (size_t)EI_CLASSIFIER_INPUT_HEIGHT, snapshot_buf) == false) {
    free(snapshot_buf);
    return;
  }

  ei_impulse_result_t result = { 0 };
  EI_IMPULSE_ERROR err = run_classifier(&signal, &result, debug_nn);
  if (err != EI_IMPULSE_OK) {
    free(snapshot_buf);
    return;
  }

#if EI_CLASSIFIER_OBJECT_DETECTION == 1
  bool kepala_terdeteksi = false;
  int koordinat_x = 0;

  for (size_t ix = 0; ix < result.bounding_boxes_count; ix++) {
    auto bb = result.bounding_boxes[ix];
    if (bb.value >= 0.50) { 
      kepala_terdeteksi = true;
      koordinat_x = bb.x + (bb.width / 2); 
      ei_printf("    %s (%f) [ x: %u, y: %u ]\n", bb.label, bb.value, bb.x, bb.y);
      break;
    }
  }

  if (kepala_terdeteksi) {
    if (!sedang_diproses) {
      if (koordinat_x < GARIS_A_KIRI) {
        posisi_sebelumnya = 1; 
        sedang_diproses = true;
      } else if (koordinat_x > GARIS_B_KANAN) {
        posisi_sebelumnya = 2; 
        sedang_diproses = true;
      }
    } 
    else {
      if (posisi_sebelumnya == 1 && koordinat_x > GARIS_B_KANAN) {
        total_mahasiswa++; 
        updateOLED(); // Angka naik, Blynk dan OLED otomatis diperbarui
        sedang_diproses = false;
        delay(400); 
      } 
      else if (posisi_sebelumnya == 2 && koordinat_x < GARIS_A_KIRI) {
        if(total_mahasiswa > 0) total_mahasiswa--; 
        updateOLED(); // Angka turun, Blynk dan OLED otomatis diperbarui
        sedang_diproses = false;
        delay(400);
      }
    }
  } else {
    sedang_diproses = false; 
  }
#endif

  free(snapshot_buf);
}

bool ei_camera_init(void) {
  if (is_initialised) return true;

  esp_err_t err = esp_camera_init(&camera_config);
  if (err != ESP_OK) {
    return false;
  }

  is_initialised = true;
  return true;
}

void ei_camera_deinit(void) {
  esp_err_t err = esp_camera_deinit();
  is_initialised = false;
}

bool ei_camera_capture(uint32_t img_width, uint32_t img_height, uint8_t *out_buf) {
  bool do_resize = false;
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) return false;
  
  bool converted = fmt2rgb888(fb->buf, fb->len, PIXFORMAT_JPEG, snapshot_buf);
  esp_camera_fb_return(fb);
  if (!converted) return false;
  
  if ((img_width != EI_CAMERA_RAW_FRAME_BUFFER_COLS) || (img_height != EI_CAMERA_RAW_FRAME_BUFFER_ROWS)) {
    do_resize = true;
  }
  if (do_resize) {
    ei::image::processing::crop_and_interpolate_rgb888(out_buf, EI_CAMERA_RAW_FRAME_BUFFER_COLS, EI_CAMERA_RAW_FRAME_BUFFER_ROWS, out_buf, img_width, img_height);
  }
  return true;
}

static int ei_camera_get_data(size_t offset, size_t length, float *out_ptr) {
  size_t pixel_ix = offset * 3;
  size_t pixels_left = length;
  size_t out_ptr_ix = 0;
  while (pixels_left != 0) {
    out_ptr[out_ptr_ix] = (snapshot_buf[pixel_ix + 2] << 16) + (snapshot_buf[pixel_ix + 1] << 8) + snapshot_buf[pixel_ix];
    out_ptr_ix++;
    pixel_ix += 3;
    pixels_left--;
  }
  return 0;
}