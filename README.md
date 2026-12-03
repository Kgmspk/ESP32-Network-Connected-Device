# ESP32 Network-Connected Device (MQTT with Offline Buffering)

An ESP32 firmware project that reads sensor data every 5 seconds, publishes JSON payloads over WiFi/MQTT, automatically recovers from network drops without blocking sampling, and buffers offline readings in a circular ring buffer until connectivity returns.

## Requirements Covered
- **WiFi / MQTT Publishing:** Publishes timestamped JSON telemetry to `broker.hivemq.com:1883` on topic `iot_task03/kpk_01/readings`.
- **Non-Blocking Reconnect Logic:** Uses `millis()` intervals to retry WiFi and MQTT connections independently without halting sensor reads.
- **Offline Buffering:** Stores up to 50 missed readings in a fixed-size FIFO circular ring buffer during outages and flushes them in order (`"buffered": true`) upon reconnection.

## How to Run
1. Open the `.ino` sketch in **Arduino IDE** and install the **PubSubClient** library (by Nick O'Leary) via Library Manager.
2. Select **ESP32 Dev Module** under Tools → Board.
3. Update `WIFI_SSID`, `WIFI_PASS` (2.4 GHz network), and `MQTT_TOPIC` at the top of the sketch.
4. Upload to the ESP32 and open the Serial Monitor at **115200 baud**.
5. Subscribe to your `MQTT_TOPIC` on the [HiveMQ MQTT WebSocket Client](https://www.hivemq.com/demos/websocket-client/) to observe live and buffered delivery.

## Key Design Decisions
- **Non-blocking architecture:** Replaced blocking `delay()` loops with `millis()` timers so sensor sampling continues uninterrupted while WiFi or MQTT is offline.
- **Fixed-size circular buffer:** Pre-allocated a 50-entry struct array in RAM to prevent heap fragmentation and guarantee bounded memory usage (dropping the oldest entry if full).
- **Ordered paced flushing:** Live publishing pauses until the offline queue drains at 300 ms intervals, preserving strict chronological sequence numbers (`seq`).

## Evidence of Data Arrival

### 1. Live Publishing (`"buffered": false`)
**Serial Monitor**
![Serial Monitor Live](serial_monitor.png)

**HiveMQ MQTT Web Client**
![HiveMQ Live Delivery](mqtt_webclient.png)

### 2. Offline Buffering, Reconnect & Flush (`"buffered": true`)
**Serial Monitor**
![Serial Monitor Buffered Flush](serial_monitor1.png)

**HiveMQ MQTT Web Client**
![HiveMQ Buffered Delivery](mqtt_webclient1.png)
