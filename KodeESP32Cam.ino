#include <SistemOkupansiRuangan_inferencing.h>
#include "edge-impulse-sdk/dsp/image/image.hpp" 

#include "esp_camera.h"
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

// --- 1. MAC ADDRESS ESP32 UTAMA (SUDAH DIREVISI) ---
uint8_t macUtama[] = {0x70, 0x4B, 0xCA, 0x4A, 0x2D, 0x80};
// ---------------------------------------------------

// --- 2. KONFIGURASI ESP-NOW ---
typedef struct struct_message {
    int trigger;
} struct_message;

struct_message dataKirim;
esp_now_peer_info_t peerInfo;
unsigned long waktuTerakhirDeteksi = 0;

void OnDataSent(const uint8_t *mac_addr, esp_now_send_status_t status) {
    Serial.print("Status ESP-NOW: ");
    Serial.println(status == ESP_NOW_SEND_SUCCESS ? "Sukses (Terkirim & Diterima)" : "Gagal (ESP32 Utama Mati/Beda Channel)");
}

// --- 3. KONFIGURASI PIN KAMERA AI THINKER ---
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

// --- 4. KONFIGURASI EDGE IMPULSE ---
#define EI_CAMERA_RAW_FRAME_BUFFER_COLS           320
#define EI_CAMERA_RAW_FRAME_BUFFER_ROWS           240
#define EI_CAMERA_FRAME_BYTE_SIZE                 3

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
int ei_camera_get_data(size_t offset, size_t length, float *out_ptr);

void setup() {
    Serial.begin(115200);
    while (!Serial);

    // --- SETUP WIFI & PAKSA ANTENA KE CHANNEL 9 ---
    WiFi.mode(WIFI_STA);
    esp_wifi_set_promiscuous(true);
    
    // CATATAN: Jika di Serial Monitor ESP32 Utama nanti channel routermu ternyata BUKAN 9,
    // pastikan kamu ubah angka 9 di bawah ini menjadi angka channel yang benar ya!
    esp_wifi_set_channel(9, WIFI_SECOND_CHAN_NONE); 
    esp_wifi_set_promiscuous(false);

    // --- SETUP ESP-NOW ---
    if (esp_now_init() != ESP_OK) {
        Serial.println("Gagal inisialisasi ESP-NOW");
        return;
    }
    esp_now_register_send_cb(OnDataSent);
    
    memcpy(peerInfo.peer_addr, macUtama, 6);
    peerInfo.channel = 9; // Samakan angka ini dengan channel antena di atas
    peerInfo.encrypt = false;
    
    if (esp_now_add_peer(&peerInfo) != ESP_OK) {
        Serial.println("Gagal mendaftarkan ESP32 Utama");
        return;
    }

    // --- SETUP KAMERA AI ---
    if (ei_camera_init() == false) {
        ei_printf("ERR: Gagal inisialisasi Kamera!\r\n");
    } else {
        ei_printf("Sistem Kamera & ESP-NOW 100% Siap Beroperasi!\r\n");
    }
}

void loop() {
    // Jeda antar deteksi untuk menghemat daya
    if (ei_sleep(5) != EI_IMPULSE_OK) return;

    // Alokasi memori untuk gambar murni (menghindari memory crash/halusinasi)
    snapshot_buf = (uint8_t*)malloc(EI_CAMERA_RAW_FRAME_BUFFER_COLS * EI_CAMERA_RAW_FRAME_BUFFER_ROWS * EI_CAMERA_FRAME_BYTE_SIZE);
    if(snapshot_buf == nullptr) {
        ei_printf("ERR: Gagal alokasi RAM kamera!\n");
        return;
    }

    ei::signal_t signal;
    signal.total_length = EI_CLASSIFIER_INPUT_WIDTH * EI_CLASSIFIER_INPUT_HEIGHT;
    signal.get_data = &ei_camera_get_data;

    // Ambil foto dan konversi secara hardware
    if (ei_camera_capture((size_t)EI_CLASSIFIER_INPUT_WIDTH, (size_t)EI_CLASSIFIER_INPUT_HEIGHT, snapshot_buf) == false) {
        ei_printf("Gagal mengambil gambar dari sensor\n");
        free(snapshot_buf);
        return;
    }

    // Jalankan deteksi objek (TinyML)
    ei_impulse_result_t result = { 0 };
    EI_IMPULSE_ERROR err = run_classifier(&signal, &result, debug_nn);
    if (err != EI_IMPULSE_OK) {
        ei_printf("ERR: Gagal memproses AI (%d)\n", err);
        free(snapshot_buf);
        return;
    }

    // --- HASIL DETEKSI & PENGIRIMAN ESP-NOW ---
    #if EI_CLASSIFIER_OBJECT_DETECTION == 1
        for (uint32_t i = 0; i < result.bounding_boxes_count; i++) {
            ei_impulse_result_bounding_box_t bb = result.bounding_boxes[i];
            
            // Lewati objek kosong atau keyakinan di bawah batas
            if (bb.value == 0) continue;

            // Cetak di Serial Monitor
            ei_printf("  %s (%f) [ x: %u, y: %u, lebar: %u, tinggi: %u ]\n",
                    bb.label, bb.value, bb.x, bb.y, bb.width, bb.height);

            // LOGIKA PENGIRIMAN: Akurasi > 70% dan jeda 3 detik
            if (bb.value > 0.7f && (millis() - waktuTerakhirDeteksi > 3000)) {
                dataKirim.trigger = 1;
                esp_now_send(macUtama, (uint8_t *) &dataKirim, sizeof(dataKirim));
                waktuTerakhirDeteksi = millis();
            }
        }
    #endif

    // Wajib mengosongkan memori setiap selesai 1 frame agar tidak crash
    free(snapshot_buf);
}

// =========================================================
// FUNGSI INTI EDGE IMPULSE UNTUK KAMERA (JANGAN DIUBAH)
// =========================================================

bool ei_camera_init(void) {
    if (is_initialised) return true;
    esp_err_t err = esp_camera_init(&camera_config);
    if (err != ESP_OK) {
        Serial.printf("Kamera gagal diinisialisasi: 0x%x\n", err);
        return false;
    }
    is_initialised = true;
    return true;
}

void ei_camera_deinit(void) {
    esp_err_t err = esp_camera_deinit();
    if (err != ESP_OK) {
        ei_printf("Gagal menonaktifkan kamera\n");
        return;
    }
    is_initialised = false;
}

bool ei_camera_capture(uint32_t img_width, uint32_t img_height, uint8_t *out_buf) {
    bool do_resize = false;
    if (!is_initialised) {
        ei_printf("ERR: Kamera belum diinisialisasi\r\n");
        return false;
    }

    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
        ei_printf("Gagal menangkap frame gambar\n");
        return false;
    }

    // Mengonversi JPEG langsung menjadi format warna yang dipahami AI
    bool converted = fmt2rgb888(fb->buf, fb->len, PIXFORMAT_JPEG, snapshot_buf);
    esp_camera_fb_return(fb);

    if(!converted){
        ei_printf("Gagal konversi format gambar\n");
        return false;
    }

    if ((img_width != EI_CAMERA_RAW_FRAME_BUFFER_COLS) || (img_height != EI_CAMERA_RAW_FRAME_BUFFER_ROWS)) {
        do_resize = true;
    }

    // Melakukan cropping & resizing secara halus agar tidak blur (Anti-Halusinasi)
    if (do_resize) {
        ei::image::processing::crop_and_interpolate_rgb888(
        out_buf,
        EI_CAMERA_RAW_FRAME_BUFFER_COLS,
        EI_CAMERA_RAW_FRAME_BUFFER_ROWS,
        out_buf,
        img_width,
        img_height);
    }
    return true;
}

int ei_camera_get_data(size_t offset, size_t length, float *out_ptr) {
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