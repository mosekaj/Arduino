/**
 * ESP32-CAM Web Interface
 *
 * Viser live kamerabillede i en webgrænseflade.
 * Understøtter både snapshot (enkeltbillede) og MJPEG live stream.
 *
 * Hardware: AI-Thinker ESP32-CAM (OV2640 kamera)
 *
 * Forbindelser:
 *   - Brug en USB-til-TTL adapter (3.3V) til programmering
 *   - IO0 til GND under upload, fjern forbindelsen bagefter
 *
 * Indstil følgende i Arduino IDE:
 *   Board: "AI Thinker ESP32-CAM"
 *   Upload Speed: 115200
 */

#include "esp_camera.h"
#include <WiFi.h>
#include "esp_http_server.h"

// =====================
// WiFi indstillinger
// =====================
const char* ssid     = "DIN_WIFI_SSID";
const char* password = "DIN_WIFI_ADGANGSKODE";

// =====================
// Kamera pin-konfiguration (AI-Thinker ESP32-CAM)
// =====================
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

// Flash LED (til AI-Thinker ESP32-CAM)
#define FLASH_LED_PIN      4

httpd_handle_t camera_httpd = NULL;

// =====================
// HTML side med live stream
// =====================
static const char PROGMEM INDEX_HTML[] = R"rawliteral(
<!DOCTYPE html>
<html lang="da">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>ESP32-CAM</title>
  <style>
    * { box-sizing: border-box; margin: 0; padding: 0; }
    body {
      background: #1a1a2e;
      color: #eee;
      font-family: 'Segoe UI', sans-serif;
      display: flex;
      flex-direction: column;
      align-items: center;
      min-height: 100vh;
      padding: 20px;
    }
    h1 {
      margin: 20px 0 10px;
      font-size: 1.8rem;
      color: #e94560;
    }
    .subtitle {
      font-size: 0.9rem;
      color: #aaa;
      margin-bottom: 20px;
    }
    .camera-container {
      position: relative;
      border: 3px solid #e94560;
      border-radius: 8px;
      overflow: hidden;
      max-width: 800px;
      width: 100%;
      background: #000;
    }
    #stream {
      width: 100%;
      display: block;
    }
    .controls {
      display: flex;
      gap: 12px;
      margin-top: 16px;
      flex-wrap: wrap;
      justify-content: center;
    }
    button {
      padding: 10px 24px;
      border: none;
      border-radius: 6px;
      cursor: pointer;
      font-size: 1rem;
      font-weight: 600;
      transition: opacity 0.2s;
    }
    button:hover { opacity: 0.85; }
    #btnSnapshot {
      background: #e94560;
      color: #fff;
    }
    #btnFlash {
      background: #f5a623;
      color: #1a1a2e;
    }
    #btnRefresh {
      background: #4a90e2;
      color: #fff;
    }
    .status {
      margin-top: 14px;
      font-size: 0.85rem;
      color: #aaa;
    }
    .status span {
      color: #4caf50;
      font-weight: bold;
    }
  </style>
</head>
<body>
  <h1>ESP32-CAM Live</h1>
  <p class="subtitle">Live kamerastream via MJPEG</p>

  <div class="camera-container">
    <img id="stream" src="/stream" alt="Kamerastream" />
  </div>

  <div class="controls">
    <button id="btnSnapshot" onclick="takeSnapshot()">Gem billede</button>
    <button id="btnFlash"    onclick="toggleFlash()">Flash</button>
    <button id="btnRefresh"  onclick="refreshStream()">Genstart stream</button>
  </div>

  <p class="status">Status: <span id="statusText">Streaming...</span></p>

  <script>
    var flashOn = false;

    function takeSnapshot() {
      var link = document.createElement('a');
      link.href = '/snapshot';
      link.download = 'esp32cam_' + Date.now() + '.jpg';
      link.click();
    }

    function toggleFlash() {
      flashOn = !flashOn;
      fetch('/flash?state=' + (flashOn ? '1' : '0'))
        .then(function(r) { return r.text(); })
        .then(function(t) {
          document.getElementById('btnFlash').textContent = flashOn ? 'Flash: TIL' : 'Flash: FRA';
        });
    }

    function refreshStream() {
      var img = document.getElementById('stream');
      img.src = '/stream?' + Date.now();
      document.getElementById('statusText').textContent = 'Genstartet...';
      setTimeout(function() {
        document.getElementById('statusText').textContent = 'Streaming...';
      }, 1500);
    }

    document.getElementById('stream').onerror = function() {
      document.getElementById('statusText').textContent = 'Forbindelsesfejl - prøver igen...';
      setTimeout(refreshStream, 3000);
    };
  </script>
</body>
</html>
)rawliteral";

// =====================
// Handler: Startside
// =====================
static esp_err_t index_handler(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html");
  httpd_resp_set_hdr(req, "Content-Encoding", "identity");
  return httpd_resp_send(req, (const char *)INDEX_HTML, strlen(INDEX_HTML));
}

// =====================
// Handler: MJPEG stream
// =====================
#define PART_BOUNDARY "123456789000000000000987654321"
static const char* _STREAM_CONTENT_TYPE =
    "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char* _STREAM_BOUNDARY = "\r\n--" PART_BOUNDARY "\r\n";
static const char* _STREAM_PART =
    "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

static esp_err_t stream_handler(httpd_req_t *req) {
  camera_fb_t *fb = NULL;
  esp_err_t res = ESP_OK;
  char part_buf[64];

  res = httpd_resp_set_type(req, _STREAM_CONTENT_TYPE);
  if (res != ESP_OK) return res;

  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

  while (true) {
    fb = esp_camera_fb_get();
    if (!fb) {
      Serial.println("Kamera: kunne ikke hente billede");
      res = ESP_FAIL;
      break;
    }

    // Send boundary
    res = httpd_resp_send_chunk(req, _STREAM_BOUNDARY, strlen(_STREAM_BOUNDARY));
    if (res != ESP_OK) { esp_camera_fb_return(fb); break; }

    // Send del-header med billedstørrelse
    size_t hlen = snprintf(part_buf, sizeof(part_buf), _STREAM_PART, fb->len);
    res = httpd_resp_send_chunk(req, part_buf, hlen);
    if (res != ESP_OK) { esp_camera_fb_return(fb); break; }

    // Send JPEG data
    res = httpd_resp_send_chunk(req, (const char *)fb->buf, fb->len);
    esp_camera_fb_return(fb);
    if (res != ESP_OK) break;
  }

  return res;
}

// =====================
// Handler: Enkelt snapshot
// =====================
static esp_err_t snapshot_handler(httpd_req_t *req) {
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) {
    httpd_resp_send_500(req);
    return ESP_FAIL;
  }

  httpd_resp_set_type(req, "image/jpeg");
  httpd_resp_set_hdr(req, "Content-Disposition", "attachment; filename=snapshot.jpg");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

  esp_err_t res = httpd_resp_send(req, (const char *)fb->buf, fb->len);
  esp_camera_fb_return(fb);
  return res;
}

// =====================
// Handler: Flash LED styring
// =====================
static esp_err_t flash_handler(httpd_req_t *req) {
  char buf[32];
  size_t buf_len = httpd_req_get_url_query_len(req) + 1;

  if (buf_len > 1 && buf_len <= sizeof(buf)) {
    if (httpd_req_get_url_query_str(req, buf, buf_len) == ESP_OK) {
      char val[4];
      if (httpd_query_key_value(buf, "state", val, sizeof(val)) == ESP_OK) {
        digitalWrite(FLASH_LED_PIN, atoi(val) ? HIGH : LOW);
      }
    }
  }

  httpd_resp_set_type(req, "text/plain");
  return httpd_resp_sendstr(req, "OK");
}

// =====================
// Start webserver
// =====================
void startCameraServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = 80;
  config.max_uri_handlers = 8;

  httpd_uri_t index_uri  = { "/",        HTTP_GET, index_handler,    NULL };
  httpd_uri_t stream_uri = { "/stream",  HTTP_GET, stream_handler,   NULL };
  httpd_uri_t snap_uri   = { "/snapshot",HTTP_GET, snapshot_handler, NULL };
  httpd_uri_t flash_uri  = { "/flash",   HTTP_GET, flash_handler,    NULL };

  if (httpd_start(&camera_httpd, &config) == ESP_OK) {
    httpd_register_uri_handler(camera_httpd, &index_uri);
    httpd_register_uri_handler(camera_httpd, &stream_uri);
    httpd_register_uri_handler(camera_httpd, &snap_uri);
    httpd_register_uri_handler(camera_httpd, &flash_uri);
    Serial.println("Webserver startet på port 80");
  }
}

// =====================
// Kamera initialisering
// =====================
bool initCamera() {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer   = LEDC_TIMER_0;
  config.pin_d0       = Y2_GPIO_NUM;
  config.pin_d1       = Y3_GPIO_NUM;
  config.pin_d2       = Y4_GPIO_NUM;
  config.pin_d3       = Y5_GPIO_NUM;
  config.pin_d4       = Y6_GPIO_NUM;
  config.pin_d5       = Y7_GPIO_NUM;
  config.pin_d6       = Y8_GPIO_NUM;
  config.pin_d7       = Y9_GPIO_NUM;
  config.pin_xclk     = XCLK_GPIO_NUM;
  config.pin_pclk     = PCLK_GPIO_NUM;
  config.pin_vsync    = VSYNC_GPIO_NUM;
  config.pin_href     = HREF_GPIO_NUM;
  config.pin_sscb_sda = SIOD_GPIO_NUM;
  config.pin_sscb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn     = PWDN_GPIO_NUM;
  config.pin_reset    = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;

  // Højere opløsning hvis PSRAM er til stede
  if (psramFound()) {
    config.frame_size   = FRAMESIZE_UXGA;  // 1600x1200
    config.jpeg_quality = 10;              // 0-63, lavere = bedre kvalitet
    config.fb_count     = 2;
  } else {
    config.frame_size   = FRAMESIZE_SVGA;  // 800x600
    config.jpeg_quality = 12;
    config.fb_count     = 1;
  }

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Kamera initialisering fejlede: 0x%x\n", err);
    return false;
  }

  // Billedjusteringer
  sensor_t *s = esp_camera_sensor_get();
  s->set_brightness(s, 0);   // -2 til 2
  s->set_contrast(s, 0);     // -2 til 2
  s->set_saturation(s, 0);   // -2 til 2
  s->set_hmirror(s, 0);      // Horisontal spejling: 0=fra, 1=til
  s->set_vflip(s, 0);        // Vertikal vending: 0=fra, 1=til

  // Reducer til VGA for bedre streamhastighed
  s->set_framesize(s, FRAMESIZE_VGA);  // 640x480

  return true;
}

// =====================
// Setup
// =====================
void setup() {
  Serial.begin(115200);
  Serial.setDebugOutput(false);
  Serial.println("\nESP32-CAM Web Interface");

  // Flash LED
  pinMode(FLASH_LED_PIN, OUTPUT);
  digitalWrite(FLASH_LED_PIN, LOW);

  // Initialiser kamera
  if (!initCamera()) {
    Serial.println("FEJL: Kamera kunne ikke starte - genstarter om 5 sek.");
    delay(5000);
    ESP.restart();
  }
  Serial.println("Kamera OK");

  // Opret WiFi forbindelse
  WiFi.begin(ssid, password);
  Serial.print("Opretter forbindelse til WiFi");
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 30) {
    delay(500);
    Serial.print(".");
    attempts++;
  }

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("\nFEJL: Kunne ikke oprette WiFi forbindelse - genstarter.");
    delay(3000);
    ESP.restart();
  }

  Serial.println("\nWiFi forbundet!");
  Serial.print("IP-adresse: http://");
  Serial.println(WiFi.localIP());

  // Start webserver
  startCameraServer();
  Serial.println("Klar! Abn browseren og gaa til adressen ovenfor.");
}

// =====================
// Loop
// =====================
void loop() {
  // Webserveren korer i baggrunden via FreeRTOS tasks
  // Her kan du tilfoeje ekstra logik om noedvendigt
  delay(10000);

  // Udskriv WiFi signal styrke hvert 10. sekund
  Serial.printf("WiFi RSSI: %d dBm\n", WiFi.RSSI());
}
