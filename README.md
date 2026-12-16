# BCA152 Smart Fan with Firebase

## Project Overview

An ESP32-S3 smart fan that is controlled from a web page or by voice. The fan is simulated with three LEDs (low, normal, high). Firebase Realtime Database connects the web page and the ESP32.

The original reference project used AWS IoT Core, AWS Lambda, Alexa and relays. Firebase was used instead of the AWS services and Alexa, with the professor's approval, and LEDs replace the relays and fan motor.

## Features

- Web page (`web/`) with email/password login, OFF / LOW / NORMAL / HIGH buttons, and a fan picture that spins faster at each level.
- Four physical push buttons on the ESP32 (OFF / LOW / NORMAL / HIGH). A press lights the LEDs at once and is saved to Firebase, so the web page follows it.
- Voice commands in the browser (Web Speech API): "turn off the fan", "low speed", "normal speed", "high speed". Works in Chrome and Edge.
- The web page listens to Firebase live, so it updates when the value changes from anywhere.
- ESP32 firmware (ESP-IDF) with Wi-Fi auto-reconnect, Firebase email/password sign-in, reading the fan level over HTTPS, token refresh, and re-sign-in when the database rejects the token.
- Database rules that allow only two specific accounts and only the values 0, 33, 66 and 100.

## Learning Objectives

- Use ESP-IDF and PlatformIO to build ESP32-S3 firmware.
- Use FreeRTOS tasks and event groups to coordinate Wi-Fi and cloud communication.
- Authenticate a device and a web app with Firebase Authentication.
- Use the Firebase Realtime Database REST API over HTTPS from an ESP32.
- Protect a database with authenticated access rules and keep secrets out of Git.
- Use the browser Web Speech API for voice control.

## System Architecture

```text
Web page (buttons / microphone)  <--read/write-->  Firebase Realtime Database  <--read/write-->  ESP32-S3
        /fan/powerlevel = 0 | 33 | 66 | 100                       (LEDs + physical buttons)
```

- The web page signs in with the Firebase Web SDK and writes `/fan/powerlevel`.
- The ESP32 signs in with the Firebase Authentication REST API, then reads `/fan/powerlevel` over HTTPS every 2 seconds using the Realtime Database REST API.
- When a physical button is pressed, the ESP32 writes the new level to `/fan/powerlevel` with an HTTPS PUT.
- The database rules decide who may read and write.

## FreeRTOS Architecture

- ESP-IDF runs `app_main()`, which sets up NVS, the LEDs, the buttons and Wi-Fi, then creates two application tasks, `button_task` and `firebase_task`.
- Wi-Fi and IP events are handled by the ESP-IDF default event loop through `wifi_event_handler`.
- `button_task` has a 3072-byte stack and priority 4. It scans the buttons every 20 ms.
- `firebase_task` has an 8192-byte stack and priority 5. It needs the larger stack because HTTPS (TLS) uses a lot of memory.

## Hardware / Simulated Components

| Component | Purpose |
|---|---|
| ESP32-S3 DevKitC-1 | Microcontroller with Wi-Fi |
| 3 LEDs | Simulate LOW, NORMAL and HIGH fan speed |
| 4 push buttons | Select OFF, LOW, NORMAL or HIGH on the device |
| Web browser (Chrome or Edge) | Control page and voice input |
| Firebase (Authentication and Realtime Database) | Cloud link between the web page and the ESP32 |

The LED circuit was built and tested on an ESP32-S3-N16R8 development board. Three physical LEDs simulate LOW, NORMAL and HIGH fan speeds. The breadboard ground rails were connected to establish a common ground.

## Pin Configuration

| Fan state | Power level | GPIO |
|---|---:|---:|
| OFF | 0 | all LEDs off |
| LOW | 33 | GPIO 4 |
| NORMAL | 66 | GPIO 5 |
| HIGH | 100 | GPIO 6 |

| Button | Power level | GPIO |
|---|---:|---:|
| OFF | 0 | GPIO 7 |
| LOW | 33 | GPIO 8 |
| NORMAL | 66 | GPIO 9 |
| HIGH | 100 | GPIO 10 |

Each button connects its GPIO to GND. The internal pull-up resistors are enabled, so a pressed button reads LOW.

## Task Design

| Task / handler | Role |
|---|---|
| `app_main` | Initializes NVS, LEDs, buttons and Wi-Fi, creates `button_task` and `firebase_task`, then returns |
| `button_task` | Debounces the buttons, lights the LEDs at once, and passes the selected level to `firebase_task` |
| `wifi_event_handler` | Connects, reconnects on disconnect, logs the IP address, sets or clears the connected flag |
| `firebase_task` | Waits for Wi-Fi, signs in, saves button selections, polls `/fan/powerlevel` every 2 seconds, refreshes the token, and updates the LEDs |

## Inter-Task Communication

A FreeRTOS event group (`wifi_event_group`) with the bit `WIFI_CONNECTED_BIT` links the Wi-Fi event handler and `firebase_task`. The handler sets the bit when the ESP32 gets an IP address and clears it when Wi-Fi disconnects. `firebase_task` waits on the bit before it makes any network request.

A one-item FreeRTOS queue (`button_queue`) carries the latest button selection from `button_task` to `firebase_task`. `button_task` overwrites it, so only the newest press is kept. `firebase_task` wakes up as soon as a selection arrives instead of waiting for the next poll. If saving fails because of a network error, an expired token or a server error, the selection is put back in the queue and sent again.

A mutex (`led_mutex`) makes sure the two tasks never change the LEDs at the same time.

## State Machine

```text
WAIT_FOR_WIFI --> SIGN_IN --> POLL (save button press if any, read /fan/powerlevel every 2 s, update LEDs)
                     ^            |
                     |            +--> token near expiry --> REFRESH TOKEN --(fails)--> SIGN_IN
                     |            +--> database answers 401 ----------------------------> SIGN_IN
                     +-- sign-in fails: wait 10 s and retry
```

If Wi-Fi drops, the task waits for the connected bit again before making the next request.

## Repository Structure

| Path | Purpose |
|---|---|
| `src/main.c` | ESP32 firmware |
| `src/CMakeLists.txt` | Firmware component settings |
| `src/idf_component.yml` | Requests the cJSON component (ESP-IDF 6 no longer includes it) |
| `src/secrets.h.example` | Template for Wi-Fi and Firebase values (real `src/secrets.h` is ignored by Git) |
| `dependencies.lock` | Locked version of the cJSON component |
| `web/index.html`, `web/style.css`, `web/app.js` | Web page |
| `web/firebase-config.example.js` | Template for the Firebase web settings (real `web/firebase-config.js` is ignored by Git) |
| `database.rules.example.json` | Example Realtime Database rules |
| `platformio.ini` | PlatformIO settings (ESP-IDF framework only) |

## Getting Started

1. Create a Firebase project with a Realtime Database, enable Email/Password sign-in, register a Web App, and create two user accounts.
2. Create `/fan/powerlevel` in the database with the value `0`.
3. Copy `database.rules.example.json` into the database Rules tab and replace `UID_ONE` and `UID_TWO` with the User UIDs of your two accounts.
4. Copy `src/secrets.h.example` to `src/secrets.h` and fill in your Wi-Fi name and password, Firebase Web API key, database URL, and the email and password of one allowed account.
5. Copy `web/firebase-config.example.js` to `web/firebase-config.js` and fill in the values from Firebase Project settings, Your apps, Config. The first line must be `export const firebaseConfig = {`.

## Building the Project

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe" run
```

The first build downloads the cJSON component, so it needs an internet connection.

To run the web page locally:

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\python.exe" -m http.server 8000 --directory web
```

Then open `http://localhost:8000` in Chrome or Edge.

## Running the Wokwi Simulation

Not done. No Wokwi simulation was created for this project.


## Unit Testing

Not done. No automated unit tests have been written yet.


## Static Code Analysis

Not done. No static analysis tool has been run on the firmware yet.


## Functional Verification

| Test | Result |
|---|---|
| Firmware builds using PlatformIO and ESP-IDF | Verified |
| Web page login, buttons, and spinning fan at each level | Verified in the browser |
| Voice commands for OFF, LOW, NORMAL, and HIGH | Verified in the browser |
| Both accounts can read and write the fan value under the configured database rules | Verified |
| Unsigned database read is refused (HTTP 401) | Verified |
| ESP32 Wi-Fi connection and Firebase Authentication | Verified on ESP32-S3-N16R8 hardware |
| Physical LED control for OFF (0), LOW (33), NORMAL (66), and HIGH (100) | Verified on real hardware |
| Web application changes reflected by the physical LEDs | Verified; response delay was observed |
| Automatic token refresh after approximately one hour | Not yet tested |
| Wi-Fi reconnection after hotspot interruption | Not yet tested |
| Physical buttons update the LEDs and Firebase | Not yet tested |


## Engineering Decisions

- **Firebase instead of AWS and Alexa:** Firebase was used instead of AWS IoT Core and AWS Lambda, with the instructor's approval. Browser-based voice recognition using the Web Speech API replaces Alexa.
- **REST API over HTTPS:** The ESP32 communicates with Firebase using HTTPS REST APIs instead of a Firebase C++ SDK to maintain compatibility with the ESP-IDF-only requirement.
- **Two-second polling interval:** The ESP32 checks the Realtime Database every two seconds. This approach is simple to implement and explain.
- **Restricted database access:** Database rules allow only two specific authenticated User UIDs to read and write the fan power level. The Firebase Web API key is not treated as a secret, and public sign-up may be available.
- **Accepted power levels:** The database accepts only 0, 33, 66, and 100. The firmware also ignores invalid power-level values.
- **Secret management:** Wi-Fi credentials and Firebase configuration files are excluded from GitHub using `.gitignore`. Example templates are provided for configuration.
- **cJSON dependency:** cJSON is included as a managed component because ESP-IDF 6 removed the built-in JSON component.
- **Cross-signed certificate verification:** `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_CROSS_SIGNED_VERIFY=y` was enabled because Firebase Authentication's certificate chain required cross-signed root certificate verification. Hardware testing confirmed successful Firebase sign-in.
- **HTTP request buffer size:** The Firebase database HTTP request uses 2048-byte receive and transmit buffers to prevent HTTP client buffer exhaustion.
- **Larger app partition:** `sdkconfig.defaults` sets 16 MB flash and `platformio.ini` selects `partitions_singleapp_large.csv`, which gives the firmware 1.5 MB instead of 1 MB. The firmware was using about 95% of the 1 MB partition.
- **Wi-Fi power saving:** Wi-Fi power saving was disabled using `esp_wifi_set_ps(WIFI_PS_NONE)` because database requests repeatedly failed with connection timeouts when power saving was enabled. Hardware testing confirmed that database requests worked after this change.
- **IPv6 experiment:** Disabling IPv6 was tested but did not resolve the connection timeout, so the experiment was reverted.


## Limitations

- Long-duration testing beyond one hour to verify automatic token refresh has not yet been completed.
- The ESP32 stores an account email and password in its firmware. Anyone with physical access to the flash memory could potentially retrieve these credentials.
- The two-second polling interval can introduce a delay before the ESP32 detects a database change; a delay was observed during the web-to-hardware test.
- The firmware uses approximately 65% of the 1.5 MB application flash partition.

- Voice control requires a supported browser such as Google Chrome or Microsoft Edge and an internet connection. Chrome sends audio to Google for speech recognition.
- Only two authenticated accounts are authorized to control the fan.


## Future Improvements

- Perform a long-duration hardware test of more than one hour to verify token refresh.
- Create a Wokwi simulation to demonstrate the system without requiring physical hardware.
- Add automated unit tests for important firmware functions.
- Run static code analysis to identify potential code quality and reliability issues.
- Use a dedicated Firebase account for the ESP32 instead of storing a personal account's credentials in the firmware.
- Replace periodic database polling with a real-time update approach to reduce unnecessary requests and response delays.
- Optimize the firmware and consider a larger application partition if additional features are introduced.


## References and Acknowledgments

- **Firebase Authentication REST API:** https://firebase.google.com/docs/reference/rest/auth
- **Firebase Realtime Database REST API:** https://firebase.google.com/docs/reference/rest/database
- **Firebase Realtime Database Security Rules:** https://firebase.google.com/docs/database/security
- **ESP-IDF Programming Guide:** https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/
- **MDN Web Docs - Web Speech API:** https://developer.mozilla.org/en-US/docs/Web/API/Web_Speech_API
- **Course Reference Project:** Smart Fan project using AWS IoT Core, AWS Lambda, and Alexa, which served as a reference for the project requirements and design.
- **Acknowledgment:** Asst. Prof. Paul Rodolf P. Castor, M.Sc., for the course guidance and approval to use Firebase as an alternative to the originally proposed AWS services and Alexa.

