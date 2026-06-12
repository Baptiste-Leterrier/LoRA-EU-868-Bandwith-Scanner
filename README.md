# LoRA EU-868 Bandwidth Scanner

A passive LoRa packet scanner for the **Heltec WiFi LoRa 32 V4** that monitors EU-868 MHz frequency bands and logs received packets with detailed signal metrics.

## 🎯 Overview

This project implements a **receive-only LoRa scanner** designed to analyze LoRa network activity in the EU-868 frequency band (863-870 MHz). It's particularly useful for:

- Monitoring **Meshtastic** networks
- Analyzing LoRa bandwidth usage
- Signal strength mapping and diagnostics
- Network performance assessment
- Passive network monitoring without transmission

### Key Safety Features

- **Receive-only**: No packet transmission, beacons, or CW transmission capability
- **Hardware TX Interlock**: Both FEM TX-select lines (GPIO46 for GC1109 and GPIO5 for KCT8103L) are held LOW
- **Safe Initialization**: Uses RadioLib's SX126x base initialization without output power configuration
- **Continuous Monitoring**: Operates in continuous receive mode with safe channel switching

## 🔧 Hardware Requirements

- **[Heltec WiFi LoRa 32 V4](https://docs.heltec.org/en/node/esp32/wifi_lora_32_v4/index.html)**
  - ESP32-S3 microcontroller
  - SX1262 LoRa radio module
  - OLED display (128x64)
  - USB-C programming interface

### Supported FEM Revisions

The board supports both external front-end module revisions:
- **GC1109** (GPIO46 TX control)
- **KCT8103L** (GPIO5 TX control)

Both TX control lines are held LOW, ensuring receive-only operation regardless of which revision is installed.

## 📋 Software Requirements

### Arduino IDE Setup

1. **Board Support**: Install "esp32" package (latest version)
2. **Libraries** (Install via Arduino IDE Library Manager):
   - **RadioLib** 7.7.1 or newer
   - **U8g2** (for OLED display)
   - Standard Arduino libraries (included with IDE)

### Installation Steps

```bash
# 1. Open Arduino IDE
# 2. Go to Sketch → Include Library → Manage Libraries
# 3. Search for "RadioLib" and install version 7.7.1 or newer
# 4. Search for "U8g2" and install the latest version
# 5. Select board: Tools → Board → esp32 → "Heltec Wireless Stick Lite V3" 
#    (or equivalent for your V4 variant)
# 6. Select port: Tools → Port → [Your USB port]
```

## ⚙️ Configuration

Edit the user configuration section at the top of `scanner_esp32.ino`:

### Frequency Scanning

```cpp
// Scan mode: set SCAN_ENABLED = true
constexpr bool SCAN_ENABLED = true;
constexpr float SCAN_START_MHZ = 863.000f;    // Start frequency
constexpr float SCAN_END_MHZ = 870.000f;      // End frequency
constexpr uint32_t SCAN_STEP_KHZ = 200;       // Step size
constexpr uint32_t CHANNEL_DWELL_MS = 5000;   // Time per channel

// Fixed mode: set SCAN_ENABLED = false
constexpr bool SCAN_ENABLED = false;
constexpr float FIXED_FREQUENCY_MHZ = 869.525f; // Single frequency
```

### LoRa Parameters

```cpp
// For Meshtastic LongFast (default)
constexpr float LORA_BANDWIDTH_KHZ = 250.0f;      // 250 kHz bandwidth
constexpr uint8_t SPREADING_FACTORS[] = {11, 12}; // SF11, SF12
constexpr bool CYCLE_SPREADING_FACTORS = true;    // Cycle through SFs

// For 125 kHz LoRa configurations
// constexpr float LORA_BANDWIDTH_KHZ = 125.0f;

// Meshtastic defaults
constexpr uint8_t LORA_CODING_RATE_DENOMINATOR = 5;   // CR 4/5
constexpr uint8_t MESHTASTIC_SYNC_WORD = 0x2B;       // Meshtastic sync word
constexpr uint16_t MESHTASTIC_PREAMBLE_SYMBOLS = 16;  // Preamble length
```

## 📡 Usage

### Upload to Device

1. Open `scanner_esp32.ino` in Arduino IDE
2. Select the correct board and port
3. Click **Upload** (→ button)
4. Wait for upload completion

### Operation

**OLED Display** shows:
- Current frequency (MHz)
- Total packets received
- Last packet's RSSI and SNR

**Serial Output** (115200 baud):
- Newline-delimited JSON format
- One JSON object per received packet
- No diagnostic text clutters the output

### Serial Output Example

Connect via serial monitor (115200 baud) to see:

```json
{"timestamp_ms":1234,"frequency_mhz":869.525,"rssi":-85.5,"snr":9.2,"payload_size_bytes":24,"raw_payload_hex":"A1B2C3D4E5F6..."}
{"timestamp_ms":5678,"frequency_mhz":869.525,"rssi":-92.1,"snr":4.8,"payload_size_bytes":32,"raw_payload_hex":"2F5A8B1C4D9E..."}
```

### Data Fields

| Field | Unit | Description |
|-------|------|-------------|
| `timestamp_ms` | milliseconds | Packet arrival time (from device boot) |
| `frequency_mhz` | MHz | Receive frequency |
| `rssi` | dBm | Received signal strength indicator |
| `snr` | dB | Signal-to-noise ratio |
| `payload_size_bytes` | bytes | Packet length |
| `raw_payload_hex` | hex string | Full packet payload |

## 🔍 Monitoring Meshtastic Networks

To specifically monitor Meshtastic network traffic:

1. **Default Settings**: The sketch is pre-configured for Meshtastic LongFast (250 kHz, SF11/SF12)
2. **Scan EU-868 Band**: Leave `SCAN_ENABLED = true` to monitor all Meshtastic frequencies
3. **Fixed Frequency**: Set to 869.525 MHz for primary Meshtastic EU downlink channel
4. **Data Collection**: Route serial output to a computer or logging device for analysis

## 📊 Output Processing

Example Python script to parse JSON output:

```python
import json
import serial

port = serial.Serial('/dev/ttyUSB0', 115200)
packets = []

while True:
    line = port.readline().decode().strip()
    if line:
        packet = json.loads(line)
        packets.append(packet)
        print(f"RX at {packet['frequency_mhz']} MHz, RSSI: {packet['rssi']} dBm")
```

## 🚀 Advanced Usage

### Frequency Sweep Analysis

Configure for slow sweep across EU-868:
```cpp
constexpr float SCAN_START_MHZ = 863.000f;
constexpr float SCAN_END_MHZ = 870.000f;
constexpr uint32_t SCAN_STEP_KHZ = 100;       // Finer resolution
constexpr uint32_t CHANNEL_DWELL_MS = 10000;  // Longer listening per channel
constexpr bool CYCLE_SPREADING_FACTORS = false; // Fixed SF for cleaner data
```

### Single Channel Monitoring

Fixed frequency, single spreading factor:
```cpp
constexpr bool SCAN_ENABLED = false;
constexpr float FIXED_FREQUENCY_MHZ = 867.500f;  // Your target frequency
constexpr bool CYCLE_SPREADING_FACTORS = false;  // Fixed SF
```

## 🐛 Troubleshooting

### No Packets Received
- Check antenna connection and orientation
- Verify frequency matches your network
- Confirm bandwidth and spreading factor settings match transmitter
- Check serial output shows increasing `timestamp_ms` values

### Radio Initialization Error
- OLED displays "RADIO ERROR" with code
- Verify correct board selection (Heltec WiFi LoRa 32 V4)
- Check USB cable connection
- Try re-uploading the sketch
- Consult error code in [RadioLib documentation](https://github.com/jgromes/RadioLib)

### Serial Output Issues
- Use baud rate **115200**
- Verify USB drivers installed correctly
- Check Tools → Port selection
- Restart Arduino IDE if port not detected

## 📚 References

- [Heltec WiFi LoRa 32 V4 Documentation](https://docs.heltec.org/en/node/esp32/wifi_lora_32_v4/index.html)
- [RadioLib Documentation](https://jgromes.github.io/RadioLib/)
- [U8g2 Documentation](https://github.com/olikraus/u8g2)
- [Meshtastic Project](https://meshtastic.org/)

## 📄 License

This project is provided as-is for educational and research purposes.

## 🔐 Safety & Legality

- **Receive-Only**: This scanner contains no transmission capability
- **Legal Compliance**: Check local regulations before monitoring frequencies
- **EU-868**: Generally open for ISM band reception in Europe
- **Network Privacy**: Ensure compliance with local privacy laws when monitoring networks

## ✨ Features

- ✅ Passive monitoring (no transmission)
- ✅ Configurable frequency scanning
- ✅ Multiple spreading factor support
- ✅ Real-time OLED display feedback
- ✅ JSON serial output for data logging
- ✅ Temperature-compensated crystal (TCXO) support
- ✅ Hardware TX safety interlocks
- ✅ Both GC1109 and KCT8103L FEM support

---

**Created by Baptiste-Leterrier** | Fork and contribute on [GitHub](https://github.com/Baptiste-Leterrier/LoRA-EU-868-Bandwith-Scanner)
