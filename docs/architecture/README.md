# Architecture Documentation

Voice-Controlled Smart Fan with Firebase (BCA152 Lab 3) on an ESP32 DevKit (`esp32dev`) with ESP-IDF 6.1.0 and FreeRTOS.

| Diagram | File |
|---|---|
| System block diagram | [system-block-diagram.png](system-block-diagram.png) |
| Hardware wiring diagram | [hardware-wiring-diagram.png](hardware-wiring-diagram.png) |
| FreeRTOS task architecture | [freertos-task-architecture.png](freertos-task-architecture.png) |
| Data-flow diagram | [data-flow-diagram.png](data-flow-diagram.png) |

## Pin mapping

| Device | Device pin | ESP32 pin | Note |
|---|---|---|---|
| Relay module | IN1 (LOW speed) | GPIO18 | Active LOW: GPIO LOW = relay ON |
| Relay module | IN2 (NORMAL speed) | GPIO19 | Active LOW |
| Relay module | IN3 (HIGH speed) | GPIO23 | Active LOW |
| Relay module | VCC | VIN (5 V) | Module power |
| Relay module | GND | GND | Common ground |
| LOW indicator LED | Anode through 220-330 Ω | GPIO21 | Active HIGH, cathode to GND |
| NORMAL indicator LED | Anode through 220-330 Ω | GPIO22 | Active HIGH, cathode to GND |
| HIGH indicator LED | Anode through 220-330 Ω | GPIO32 | Active HIGH, cathode to GND |
| OFF button | One leg | GPIO25 | Internal pull-up, other leg to GND |
| LOW button | One leg | GPIO26 | Internal pull-up, other leg to GND |
| NORMAL button | One leg | GPIO27 | Internal pull-up, other leg to GND |
| HIGH button | One leg | GPIO33 | Internal pull-up, other leg to GND |

GPIO34 to GPIO39 are input-only on the ESP32 and are not used for outputs.

## FreeRTOS tasks

| Task | Stack | Priority | Role |
|---|---|---|---|
| `button_task` | 3072 bytes | 4 | Scans the four buttons every 20 ms, debounces them (30 ms), switches the relays at once and queues the selection for Firebase |
| `firebase_task` | 8192 bytes | 5 | Waits for Wi-Fi, signs in to Firebase, writes queued button selections, reads `/fan/powerlevel` every 2 s and refreshes the token |

## Synchronization objects

| Object | Type | Purpose |
|---|---|---|
| `button_queue` | Queue (1 item, `xQueueOverwrite`) | Carries the latest button selection from `button_task` to `firebase_task` |
| `wifi_event_group` | Event group (`WIFI_CONNECTED_BIT`) | Lets `firebase_task` wait for a Wi-Fi connection |
| `led_mutex` | Mutex | Protects the relay and LED outputs and the applied power level |

## Power levels

| Value in `/fan/powerlevel` | Speed | Relay on | LED on |
|---|---|---|---|
| 0 | OFF | none | none |
| 33 | LOW | GPIO18 | GPIO21 |
| 66 | NORMAL | GPIO19 | GPIO22 |
| 100 | HIGH | GPIO23 | GPIO32 |

Spoken percentages are rounded by the web page before they are written: 0 = OFF, 1-33 = LOW, 34-66 = NORMAL, above 66 = HIGH.
