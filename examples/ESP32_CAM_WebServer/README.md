# ESP32-CAM Web Interface

Live kamerastream og snapshot via en simpel webgrænseflade.

## Funktioner

- **Live MJPEG stream** direkte i browseren
- **Snapshot** – gem enkeltbillede som JPEG
- **Flash LED** styring via webknap
- **Automatisk genforbindelse** ved tab af stream
- Understøtter PSRAM for højere opløsning (op til 1600×1200)

## Hardware

| Komponent | Model |
|-----------|-------|
| Mikrocontroller | AI-Thinker ESP32-CAM |
| Kamera | OV2640 |
| Programmeringsgrænseflade | USB-til-TTL (3.3V FTDI eller CH340) |

### Programmerings-forbindelser (upload)

| ESP32-CAM | USB-TTL adapter |
|-----------|-----------------|
| GND       | GND             |
| 5V        | 5V              |
| U0R (RX)  | TX              |
| U0T (TX)  | RX              |
| IO0       | GND *(fjernes efter upload)* |

## Opsætning

1. **Åbn** `ESP32_CAM_WebServer.ino` i Arduino IDE

2. **Installer esp32-bibliotek** via Boards Manager:
   - URL: `https://dl.espressif.com/dl/package_esp32_index.json`
   - Søg efter "esp32" af Espressif Systems

3. **Vælg board:** `Tools > Board > AI Thinker ESP32-CAM`

4. **Rediger WiFi-indstillinger** øverst i koden:
   ```cpp
   const char* ssid     = "DIN_WIFI_SSID";
   const char* password = "DIN_WIFI_ADGANGSKODE";
   ```

5. **Upload:**
   - Forbind IO0 til GND
   - Tryk Reset på ESP32-CAM
   - Upload koden
   - Fjern IO0 fra GND
   - Tryk Reset igen

6. **Find IP-adressen** i Serial Monitor (115200 baud)

7. **Åbn browser** og gå til `http://<ip-adresse>`

## Web-endpunkter

| URL          | Beskrivelse                  |
|--------------|------------------------------|
| `/`          | Webgrænseflade med live stream |
| `/stream`    | Rå MJPEG stream              |
| `/snapshot`  | Download enkeltbillede (JPEG) |
| `/flash?state=1` | Tænd flash LED           |
| `/flash?state=0` | Sluk flash LED           |

## Fejlfinding

| Problem | Løsning |
|---------|---------|
| Kamera starter ikke | Tjek at IO0 IKKE er forbundet til GND |
| Ingen WiFi forbindelse | Kontroller SSID og adgangskode |
| Langsomt stream | Reducer opløsning: skift `FRAMESIZE_VGA` til `FRAMESIZE_QVGA` |
| Sort billede | Kontroller kameraforbindelser, prøv at genstarte |
