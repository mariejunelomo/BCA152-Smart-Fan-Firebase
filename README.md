# BCA152 - Voice-Controlled Smart Fan with Firebase

<p align="center">
  <img alt="ESP32" src="https://img.shields.io/badge/ESP32-DevKit-red">
  <img alt="ESP-IDF" src="https://img.shields.io/badge/ESP--IDF-6.1.0-red">
  <img alt="FreeRTOS" src="https://img.shields.io/badge/FreeRTOS-native_APIs-brightgreen">
  <img alt="PlatformIO" src="https://img.shields.io/badge/PlatformIO-project-orange">
  <img alt="Firebase" src="https://img.shields.io/badge/Firebase-Realtime_Database-yellow">
  <img alt="Unit tests" src="https://img.shields.io/badge/unit_tests-13_passing-brightgreen">
  <img alt="Cppcheck" src="https://img.shields.io/badge/cppcheck-0_defects-brightgreen">
  <img alt="Hardware" src="https://img.shields.io/badge/hardware-verified-brightgreen">
</p>

[Overview](#project-overview) · [Architecture](#system-architecture) · [Tasks](#task-design) · [Communication](#inter-task-communication) · [State Machine](#state-machine) · [Build](#building-the-project) · [Tests](#unit-testing) · [Verification](#functional-verification) · [Decisions](#engineering-decisions) · [Limits](#limitations)

## Project Overview

An ESP32 smart fan that can be controlled from a web page, by voice, or with four physical push buttons. The ESP32 switches a three-channel relay module (LOW, NORMAL, HIGH speed), and three indicator LEDs show the active speed. Firebase Realtime Database connects the web page and the ESP32, and keeps the web page and the physical buttons in sync.

The original reference project used AWS IoT Core, AWS Lambda, Alexa and relays. Firebase was used instead of the AWS services and Alexa, with the professor's approval.

This project is based on Chapter 12, Practice - A Voice-Controlled Smart Fan, from Internet of Things with ESP32 by Packt Publishing.

The first version of this project ran on an ESP32-S3 with three LEDs simulating the fan. The current version runs on an ESP32 DevKit (`esp32dev`) and adds physical buttons, an active-LOW relay module and speed indicator LEDs.

Development, hardware integration, functional testing, and documentation were performed incrementally using Git and GitHub.

## Features

- Web page (`web/`) with email/password login, OFF / LOW / NORMAL / HIGH buttons, and a fan picture that spins faster at each level.
- Voice commands in the browser (Web Speech API): "turn off the fan", "low speed", "normal speed", "high speed", or a percentage such as "set the fan to 50%". Percentages are rounded to the nearest fan level the same way as in the reference project (0 = OFF, 1-33 = LOW, 34-66 = NORMAL, above 66 = HIGH). Works in Chrome and Edge.
- The web page listens to Firebase live, so it updates when the value changes from anywhere, including the physical buttons.
- Four physical push buttons (OFF, LOW, NORMAL, HIGH) with debouncing. A button press switches the relays at once and is then written to Firebase.
- Active-LOW relay control with break-before-make switching: only one speed relay can be on at a time.
- Three speed indicator LEDs that follow the active relay.
- ESP32 firmware (ESP-IDF) with Wi-Fi auto-reconnect, Firebase email/password sign-in, reading and writing the fan level over HTTPS, token refresh, and re-sign-in when the database rejects the token.
- Database rules that allow only two specific accounts and only the values 0, 33, 66 and 100.
- Unit tests for the fan speed logic (run on a PC) and static code analysis with cppcheck.

## Learning Objectives

- Use ESP-IDF and PlatformIO to build ESP32 firmware.
- Use FreeRTOS tasks, event groups, queues and mutexes to coordinate buttons, Wi-Fi and cloud communication.
- Drive an active-LOW relay module safely from GPIO pins.
- Authenticate a device and a web app with Firebase Authentication.
- Use the Firebase Realtime Database REST API over HTTPS from an ESP32.
- Protect a database with authenticated access rules and keep secrets out of Git.
- Use the browser Web Speech API for voice control.
- Separate hardware-independent logic so it can be unit tested on a PC.

## System Architecture

```text
Web page (buttons / microphone) --writes/listens--> Firebase Realtime Database <--reads/writes-- ESP32
            /fan/powerlevel = 0 | 33 | 66 | 100                                           |
                                                              physical buttons --> relays + indicator LEDs
```

- The web page signs in with the Firebase Web SDK and writes `/fan/powerlevel`.
- The ESP32 signs in with the Firebase Authentication REST API, then reads `/fan/powerlevel` over HTTPS every 2 seconds using the Realtime Database REST API.
- When a physical button is pressed, the ESP32 switches the relays immediately and writes the new level to `/fan/powerlevel`, so the web page updates too.
- The database rules decide who may read and write.

### Architecture Diagrams

**System Block Diagram**

![System Block Diagram](docs/architecture/system-block-diagram.png)

**Hardware Wiring Diagram**

![Hardware Wiring Diagram](docs/architecture/hardware-wiring-diagram.png)

**FreeRTOS Task Architecture**

![FreeRTOS Task Architecture](docs/architecture/freertos-task-architecture.png)

**Data Flow Diagram**

![Data Flow Diagram](docs/architecture/data-flow-diagram.png)

More details are in the [architecture documentation](docs/architecture/README.md).

## FreeRTOS Architecture

- ESP-IDF runs `app_main()`, which sets up NVS, the relay and LED outputs, the buttons, the mutex, the button queue and Wi-Fi, then creates two application tasks.
- `button_task` (3072-byte stack, priority 4) scans the four buttons every 20 ms.
- `firebase_task` (8192-byte stack, priority 5) handles all Firebase traffic. It needs the larger stack because HTTPS (TLS) uses a lot of memory.
- Wi-Fi and IP events are handled by the ESP-IDF default event loop through `wifi_event_handler`.

## Hardware / Simulated Components

| Component | Purpose |
|---|---|
| ESP32 DevKit (`esp32dev`) | Microcontroller with Wi-Fi |
| 3-channel relay module (active LOW) | Switches the LOW, NORMAL and HIGH fan speed windings |
| 4 push buttons | OFF, LOW, NORMAL, HIGH (internal pull-ups, press = LOW) |
| 3 LEDs + 220-330 ohm resistors | Speed indicators for LOW, NORMAL and HIGH |
| Web browser (Chrome or Edge) | Control page and voice input |
| Firebase (Authentication and Realtime Database) | Cloud link between the web page and the ESP32 |

All grounds (ESP32, relay module, LEDs, buttons) must be connected together. Disconnect the fan and the mains supply during relay testing.

No simulated components are used. The project was built and tested on real hardware only (see Running the Wokwi Simulation).

## Pin Configuration

### Relay outputs (active LOW: GPIO LOW = relay ON)

| Fan state | Power level | GPIO 18 (LOW relay) | GPIO 19 (NORMAL relay) | GPIO 23 (HIGH relay) |
|---|---:|:---:|:---:|:---:|
| OFF | 0 | HIGH | HIGH | HIGH |
| LOW | 33 | **LOW** | HIGH | HIGH |
| NORMAL | 66 | HIGH | **LOW** | HIGH |
| HIGH | 100 | HIGH | HIGH | **LOW** |

### Speed indicator LEDs (active HIGH)

| Speed | GPIO | Wiring |
|---|---:|---|
| LOW | 21 | GPIO -> resistor -> LED (+), LED (-) -> GND |
| NORMAL | 22 | GPIO -> resistor -> LED (+), LED (-) -> GND |
| HIGH | 32 | GPIO -> resistor -> LED (+), LED (-) -> GND |

GPIO 34, 35, 36 and 39 are input-only on the ESP32 and cannot drive LEDs.

### Physical buttons (internal pull-up, pressed = LOW)

| Button | GPIO |
|---|---:|
| OFF | 25 |
| LOW | 26 |
| NORMAL | 27 |
| HIGH | 33 |

### Relay Control Logic

The relay module is active LOW, so the original active-HIGH code turned all three relays ON when OFF was selected. `set_fan_power_level()` now:

1. Asks `fan_compute_outputs()` (in `src/fan_logic.c`) which relay and LED to switch on. Invalid levels are ignored.
2. Takes `led_mutex`, so the button task and the Firebase task never change the outputs at the same time.
3. Returns without switching if the requested level is already applied.
4. Turns every speed relay OFF first (break before make).
5. Waits 100 ms (`RELAY_SWITCH_DELAY_MS`) when going directly from one running speed to another, so the old contact opens before the new one closes.
6. Switches on at most one relay and its indicator LED.

At start-up, `initialize_leds()` latches the relay pins HIGH before they become outputs, so the relays do not click on during boot.

## Task Design

| Task / handler | Role |
|---|---|
| `app_main` | Initializes NVS, outputs, buttons, mutex, queue and Wi-Fi, sets the fan OFF, creates the two tasks, then returns |
| `wifi_event_handler` | Connects, reconnects on disconnect, logs the IP address, sets or clears the connected flag |
| `button_task` | Scans and debounces the buttons, updates the relays immediately, and queues the selection for Firebase |
| `firebase_task` | Waits for Wi-Fi, signs in, sends queued button selections, polls `/fan/powerlevel` every 2 seconds, refreshes the token, and updates the relays |

## Inter-Task Communication

| Mechanism | Between | Purpose |
|---|---|---|
| Event group `wifi_event_group` (`WIFI_CONNECTED_BIT`) | `wifi_event_handler` -> `firebase_task` | `firebase_task` waits for this bit before any network request |
| Queue `button_queue` (length 1, `xQueueOverwrite`) | `button_task` -> `firebase_task` | Holds the latest button selection to write to Firebase; a newer press replaces an older one |
| Mutex `led_mutex` | `button_task` and `firebase_task` | Protects the relay and LED outputs and `applied_power_level` |

## State Machine

```text
WAIT_FOR_WIFI --> SIGN_IN --> LOOP:
                     ^          1. send queued button selection (write /fan/powerlevel)
                     |          2. read /fan/powerlevel, update relays if changed
                     |          3. wait 2 s (wakes early on a button press)
                     |            |
                     |            +--> token near expiry --> REFRESH TOKEN --(fails)--> SIGN_IN
                     |            +--> database answers 401 ----------------------------> SIGN_IN
                     +-- sign-in fails: wait 10 s and retry
```

If Wi-Fi drops, the task waits for the connected bit again before making the next request. A button selection that could not be saved is retried, and the read is skipped so the old database value does not undo the button.

## Repository Structure

```text
BCA152-Smart-Fan-Firebase/
├── docs/
│   ├── architecture/               # Architecture diagrams and documentation
│   │   ├── data-flow-diagram.png
│   │   ├── freertos-task-architecture.png
│   │   ├── hardware-wiring-diagram.png
│   │   ├── README.md
│   │   └── system-block-diagram.png
│   ├── images/                     # Unit test and static analysis screenshots
│   │   ├── static-analysis-results.png
│   │   └── unit-test-results.png
│   └── test-plan.md                # Functional test plan and results
├── src/
│   ├── CMakeLists.txt
│   ├── fan_logic.c                 # Fan speed logic (unit tested)
│   ├── fan_logic.h
│   ├── idf_component.yml           # Requests the cJSON component
│   ├── main.c                      # Firmware: tasks, Wi-Fi, Firebase, GPIO
│   └── secrets.h.example           # Template for src/secrets.h (ignored by Git)
├── test/
│   └── test_fan_logic/
│       └── test_main.c             # Unity unit tests for fan_logic.c
├── web/                            # Web page with buttons and voice control
│   ├── app.js
│   ├── firebase-config.example.js  # Template for web/firebase-config.js (ignored by Git)
│   ├── index.html
│   └── style.css
├── .gitignore
├── CMakeLists.txt
├── database.rules.example.json     # Example Realtime Database rules
├── dependencies.lock               # Locked cJSON component version
├── platformio.ini                  # esp32dev and native environments, cppcheck
├── README.md
└── sdkconfig.defaults              # ESP-IDF settings (4 MB flash, 1.5 MB app)
```

The real `src/secrets.h` and `web/firebase-config.js` hold private credentials and are ignored by Git. Copy the `.example` files to create them.

## Getting Started

### Software requirements

| Software | Configuration |
|---|---|
| Visual Studio Code | Development environment |
| PlatformIO | Build, upload, unit tests and static analysis |
| ESP-IDF | v6.1.0 |
| Board profile | `esp32dev` |
| cJSON component | v1.7.19 (managed component) |
| MinGW-w64 gcc | Unit tests on the PC (`native` environment) |
| Firebase | Authentication (Email/Password) and Realtime Database |
| Google Chrome or Microsoft Edge | Web page and voice control |
| Git and GitHub | Version control |

### Firebase and credential setup

1. Create a Firebase project with a Realtime Database, enable Email/Password sign-in, register a Web App, and create two user accounts.
2. Create `/fan/powerlevel` in the database with the value `0`.
3. Copy `database.rules.example.json` into the database Rules tab and replace `UID_ONE` and `UID_TWO` with the User UIDs of your two accounts.
4. Copy `src/secrets.h.example` to `src/secrets.h` and fill in your Wi-Fi name and password, Firebase Web API key, database URL, and the email and password of one allowed account.
5. Copy `web/firebase-config.example.js` to `web/firebase-config.js` and fill in the values from Firebase Project settings, Your apps, Config. The first line must be `export const firebaseConfig = {`.

## Building the Project

```powershell
pio run -t clean
pio run
pio run -t upload -t monitor
```

The first build downloads the cJSON component, so it needs an internet connection.

If the upload fails with `Could not open COM8 ... Access is denied`, another program (usually a serial monitor left open) is using the port. Close it and upload again. Using `-t upload -t monitor` together avoids this.

To run the web page locally:

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\python.exe" -m http.server 8000 --directory web
```

Then open `http://localhost:8000` in Chrome or Edge.

### Final Firmware Build Verification

| Item | Result |
|---|---|
| Build status | PASSED (`Successfully created ESP32 image`) |
| Board | `esp32dev` |
| Framework | ESP-IDF 6.1.0 |
| Flash size setting | 4 MB (`sdkconfig.defaults`) |
| App partition | 1.5 MB (`CONFIG_PARTITION_TABLE_SINGLE_APP_LARGE`) |

## Running the Wokwi Simulation

A Wokwi simulation was not performed for this project.

Functional verification was conducted on a physical ESP32 DevKit with a 3-channel active-LOW relay module, four push buttons and three speed indicator LEDs.

Relay switching, button input, Firebase synchronization, web control, voice control, token refresh and Wi-Fi reconnection were verified through hardware testing during the lab demonstration.

## Unit Testing

The fan speed logic was moved out of `main.c` into `src/fan_logic.c`, which uses no ESP-IDF or FreeRTOS code. This lets it be tested on a PC with the Unity framework, without an ESP32.

Run the tests:

```powershell
pio test -e native
```

The `native` environment needs a C compiler (`gcc`) on the PC. On Windows, install MinGW-w64 (for example through MSYS2) and add its `bin` folder to `PATH`, then check with `gcc --version`.

| Test | What it checks |
|---|---|
| `test_valid_levels_are_accepted` | 0, 33, 66, 100 are valid |
| `test_invalid_levels_are_rejected` | Values such as -1, 50, 99, 101, 255 are rejected |
| `test_level_to_speed_mapping` | Each level maps to the right speed |
| `test_off_turns_every_relay_off` | OFF writes HIGH to all three relay pins (the original bug) |
| `test_low_drives_only_gpio18_low` | LOW energizes only the GPIO 18 relay and LED |
| `test_normal_drives_only_gpio19_low` | NORMAL energizes only the GPIO 19 relay and LED |
| `test_high_drives_only_gpio23_low` | HIGH energizes only the GPIO 23 relay and LED |
| `test_never_more_than_one_relay_on` | For every input from -5 to 260, at most one relay is on and the LEDs match |
| `test_invalid_level_leaves_outputs_unchanged` | An invalid level changes nothing |
| `test_null_output_pointer_is_rejected` | A NULL output pointer is handled safely |
| `test_same_level_needs_no_change` | Repeating the same level does not switch the relays |
| `test_first_call_after_boot_always_applies` | The first command after boot is always applied, without a delay |
| `test_delay_only_between_two_running_speeds` | The 100 ms delay is used only between two running speeds |

Result (Windows, MinGW-w64 gcc 16.2.0, Unity 2.6.1): **13 test cases: 13 succeeded.**

![Unit test results](docs/images/unit-test-results.png)

*Figure: Output of `pio test -e native` showing all 13 Unity test cases passing.*

The tests cover the decision logic only. GPIO writes, FreeRTOS timing, Wi-Fi and Firebase are checked by the hardware tests in Functional Verification.

## Static Code Analysis

cppcheck is configured in `platformio.ini` for the firmware in `src/` (ESP-IDF itself is skipped):

```powershell
pio check -e esp32dev
pio check -e esp32dev --severity=medium
```

Enabled checks: warning, style, performance, portability.

First run result: **0 high, 0 medium, 7 low** (all style).

| Finding | Location | Action |
|---|---|---|
| `constVariablePointer` (6x): `id`, `refresh`, `expires` can be pointers to const | `firebase_sign_in()`, `firebase_refresh_session()` | Fixed: declared as `const cJSON *` |
| `constParameterCallback`: `evt` can be pointer to const | `http_event_handler()` | Suppressed inline: the signature must match the `esp_http_client` callback type |

Result after the fixes: **No defects found.**

![Static code analysis results](docs/images/static-analysis-results.png)

*Figure: Output of `pio check -e esp32dev` after the const-pointer fixes: no defects found.*

## Functional Verification

The system was tested on the physical ESP32 DevKit and demonstrated to the course instructor. The full test steps are in the [test plan](docs/test-plan.md).

| Test | Result |
|---|---|
| Firmware builds using PlatformIO and ESP-IDF (ESP32-S3 LED version) | Verified |
| Firmware with active-LOW relay fix builds for `esp32dev` | Verified (build succeeded before upload) |
| Web page login, buttons, and spinning fan at each level | Verified in the browser |
| Voice commands for OFF, LOW, NORMAL, and HIGH | Verified in the browser |
| Percentage voice command ("set the fan to 50%" -> NORMAL, 66) | Verified in the browser |
| Both accounts can read and write the fan value under the configured database rules | Verified |
| Unsigned database read is refused (HTTP 401) | Verified |
| ESP32 Wi-Fi connection and Firebase Authentication | Verified on ESP32-S3-N16R8 hardware |
| Physical LED control for OFF, LOW, NORMAL, HIGH (ESP32-S3 LED version) | Verified on real hardware |
| Startup: all relay channels OFF | Verified during the lab demonstration |
| OFF: all relay channels OFF | Verified during the lab demonstration |
| LOW / NORMAL / HIGH: only the matching relay and indicator LED on | Verified during the lab demonstration |
| Switching speeds: no simultaneous relay activation | Verified during the lab demonstration |
| Physical button changes synchronize with Firebase and the web page | Verified during the lab demonstration |
| Web page changes reflected by the relays | Verified during the lab demonstration |
| Unit tests (`pio test -e native`) | Verified: 13 of 13 passed |
| Static analysis (`pio check`) | Verified: first run 0 high, 0 medium, 7 low; after fixes, no defects found |
| Automatic token refresh after approximately one hour | Verified during the lab demonstration |
| Wi-Fi reconnection after hotspot interruption | Verified during the lab demonstration |

### Troubleshooting

| Problem | Likely cause and fix |
|---|---|
| All relay LEDs light when OFF is selected | Relay module is active LOW but the code drove it active HIGH. Fixed in the current firmware. |
| A relay LED glows dimly or the relay will not release | Many 5 V relay modules do not fully switch off with a 3.3 V HIGH. Check the JD-VCC/VCC jumper or use a transistor or level shifter. |
| Indicator LEDs do not light | LED reversed (long leg must go to the resistor/GPIO side), missing common GND, wrong pin, or old firmware still on the board. Measure about 3.3 V at the GPIO when its speed is selected. |
| `Could not open COM8 ... Access is denied` | A serial monitor or another program has the port open. Close it and upload again. |
| Board keeps rebooting after adding LEDs | An input-only pin (GPIO 34-39) was configured as an output. Use an output-capable pin. |

## Engineering Decisions

- **Firebase instead of AWS and Alexa:** Firebase was used instead of AWS IoT Core and AWS Lambda, with the instructor's approval. Browser-based voice recognition using the Web Speech API replaces Alexa.
- **Percentage voice commands:** Like the reference project's `Alexa.PowerLevelController`, the web page accepts a spoken percentage and rounds it to 0, 33, 66 or 100 before writing it to Firebase, so the database rules and the firmware still only see the four valid levels.
- **REST API over HTTPS:** The ESP32 communicates with Firebase using HTTPS REST APIs instead of a Firebase C++ SDK to maintain compatibility with the ESP-IDF-only requirement.
- **Two-second polling interval:** The ESP32 checks the Realtime Database every two seconds. This approach is simple to implement and explain.
- **Active-LOW relay logic:** The relay module turns a channel ON when its input is LOW. The polarity is defined once (`RELAY_ON_LEVEL`, `RELAY_OFF_LEVEL` in `fan_logic.h`), so it can be changed in one place if a different module is used.
- **Break-before-make switching:** All speed relays are released before another is energized, with a 100 ms pause between two running speeds, so two motor windings are never powered together. The delay value should be checked against the relay and motor specifications.
- **Safe boot state:** Relay pins are latched HIGH before they are configured as outputs, and the fan is set OFF at start-up.
- **No unnecessary switching:** The firmware remembers the applied level and does not toggle the relays when the same level is requested again (for example on every Firebase poll).
- **Testable logic:** The level-to-output decision lives in `fan_logic.c`, which has no hardware dependencies, so it can be unit tested on a PC.
- **Physical buttons write to Firebase:** A button press updates the relays immediately and is queued for Firebase, so the web page and the hardware stay in sync. Only the latest press is kept.
- **Restricted database access:** Database rules allow only two specific authenticated User UIDs to read and write the fan power level. The Firebase Web API key is not treated as a secret, and public sign-up may be available.
- **Accepted power levels:** The database accepts only 0, 33, 66, and 100. The firmware also ignores invalid power-level values.
- **Secret management:** Wi-Fi credentials and Firebase configuration files are excluded from GitHub using `.gitignore`. Example templates are provided for configuration.
- **cJSON dependency:** cJSON is included as a managed component because ESP-IDF 6 removed the built-in JSON component.
- **Flash size:** `sdkconfig.defaults` sets 4 MB of flash for the ESP32 DevKit (`esp32dev`). The earlier ESP32-S3-N16R8 version used 16 MB.
- **Cross-signed certificate verification:** `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_CROSS_SIGNED_VERIFY=y` was enabled because Firebase Authentication's certificate chain required cross-signed root certificate verification. Hardware testing confirmed successful Firebase sign-in.
- **HTTP request buffer size:** The Firebase database HTTP request uses 2048-byte receive and transmit buffers to prevent HTTP client buffer exhaustion.
- **Wi-Fi power saving:** Wi-Fi power saving was disabled using `esp_wifi_set_ps(WIFI_PS_NONE)` because database requests repeatedly failed with connection timeouts when power saving was enabled. Hardware testing confirmed that database requests worked after this change.
- **IPv6 experiment:** Disabling IPv6 was tested but did not resolve the connection timeout, so the experiment was reverted.

### Change Log

| Change | Files |
|---|---|
| Inverted relay outputs for an active-LOW module, added break-before-make switching, safe OFF state at boot, and no switching when the level is unchanged | `src/main.c` |
| Added speed indicator LEDs on GPIO 21, 22 and 32 | `src/main.c` |
| Moved fan speed logic into `fan_logic.c` and added Unity unit tests and a `native` test environment | `src/fan_logic.c`, `src/fan_logic.h`, `src/main.c`, `src/CMakeLists.txt`, `test/test_fan_logic/test_main.c`, `platformio.ini` |
| Configured cppcheck static analysis | `platformio.ini` |
| Fixed cppcheck style findings (const pointers, callback suppression) | `src/main.c` |
| Set flash size to 4 MB for the ESP32 DevKit | `sdkconfig.defaults` |
| Added percentage voice commands rounded to the four fan levels | `web/app.js` |

## Limitations

- The 100 ms switching delay is a starting value and has not been checked against a specific motor.
- The ESP32 stores an account email and password in its firmware. Anyone with physical access to the flash memory could potentially retrieve these credentials.
- The two-second polling interval can introduce a delay before the ESP32 detects a database change; a delay was observed during the web-to-hardware test.
- The earlier ESP32-S3 build used about 94.7% of the 1 MB application partition. Check the size reported by `pio run` after adding features.
- Unit tests cover the fan speed decision logic only, not the GPIO, FreeRTOS, Wi-Fi or Firebase code.
- Voice control requires a supported browser such as Google Chrome or Microsoft Edge and an internet connection. Chrome sends audio to Google for speech recognition.
- Only two authenticated accounts are authorized to control the fan.

## Future Improvements

- Create a Wokwi simulation to demonstrate the system without requiring physical hardware.
- Extend unit tests to the Firebase reply parsing and button debouncing logic.
- Use a dedicated Firebase account for the ESP32 instead of storing a personal account's credentials in the firmware.
- Replace periodic database polling with a real-time update approach to reduce unnecessary requests and response delays.
- Optimize the firmware and consider a larger application partition if additional features are introduced.

## References and Acknowledgments

### References

- [Internet of Things with ESP32 - Chapter 12, Practice - A Voice-Controlled Smart Fan](https://github.com/PacktPublishing/Internet-of-Things-with-ESP32/tree/main/ch12)
- [Firebase Authentication REST API](https://firebase.google.com/docs/reference/rest/auth)
- [Firebase Realtime Database REST API](https://firebase.google.com/docs/reference/rest/database)
- [Firebase Realtime Database Security Rules](https://firebase.google.com/docs/database/security)
- [ESP-IDF Programming Guide](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/)
- [PlatformIO Unit Testing](https://docs.platformio.org/en/latest/advanced/unit-testing/index.html)
- [PlatformIO Static Code Analysis](https://docs.platformio.org/en/latest/advanced/static-code-analysis/index.html)
- [MDN Web Docs - Web Speech API](https://developer.mozilla.org/en-US/docs/Web/API/Web_Speech_API)

### Acknowledgments

- Course instructor: Asst. Prof. Paul Rodolf P. Castor, M.Sc., for the project requirements, the required README structure, and the approval to use Firebase in place of AWS IoT Core, AWS Lambda and Alexa
- The original reference project used AWS IoT Core, AWS Lambda and Alexa; it served as the reference for the project requirements and design
- Claude (an AI assistant by Anthropic) was used to help troubleshoot problems during testing and to help draft this README

### Group Members

- Marie June Lomo
- Kate Alexia Pansoy
- Ivan Lindel Hayahay

Section B186

## Live Demonstration

The system was demonstrated using the physical ESP32 DevKit hardware.

1. Power on the system and show the Wi-Fi connection and Firebase sign-in in the serial monitor.
2. Show that all relays are OFF at startup.
3. Press the LOW, NORMAL and HIGH buttons and show that only the matching relay and LED turn on.
4. Show that each button press updates `/fan/powerlevel` in Firebase and the web page.
5. Change the speed from the web page and show the relays following within about 2 seconds.
6. Give voice commands such as "high speed" and "set the fan to 50 percent".
7. Press OFF and show that all relays turn off.

Supporting evidence is available in the [test plan](docs/test-plan.md), the [architecture documentation](docs/architecture/README.md), and the screenshots in [docs/images](docs/images/).

## Project Status

Implementation, functional testing, and documentation are complete, subject to the documented limitations.
