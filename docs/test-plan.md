# Test Plan

Voice-Controlled Smart Fan with Firebase (BCA152 Lab 3).

All hardware tests were run on the physical ESP32 DevKit (`esp32dev`) with the 3-channel active-LOW relay module, four push buttons and three indicator LEDs, and were demonstrated to the course instructor. The fan motor and the mains supply were disconnected during relay testing.

## 1. Automated tests

| ID | Test | Command | Expected result | Result |
|---|---|---|---|---|
| A1 | Unit tests for `fan_logic.c` | `pio test -e native` | 13 test cases pass | Passed: 13 of 13 ([screenshot](images/unit-test-results.png)) |
| A2 | Static code analysis | `pio check -e esp32dev` | No high or medium defects | Passed: no defects found ([screenshot](images/static-analysis-results.png)) |
| A3 | Firmware build | `pio run` | Build succeeds | Passed: `Successfully created ESP32 image` |

## 2. Hardware tests

| ID | Test | Steps | Expected result | Result |
|---|---|---|---|---|
| H1 | Startup state | Power on the board | All relays and LEDs OFF | Passed |
| H2 | LOW speed | Press the LOW button | Only GPIO18 relay and GPIO21 LED on | Passed |
| H3 | NORMAL speed | Press the NORMAL button | Only GPIO19 relay and GPIO22 LED on | Passed |
| H4 | HIGH speed | Press the HIGH button | Only GPIO23 relay and GPIO32 LED on | Passed |
| H5 | OFF | Press the OFF button | All relays and LEDs off | Passed |
| H6 | Speed change | Go directly from LOW to HIGH | Old relay releases before the new one closes; never two relays on | Passed |

## 3. Cloud and web tests

| ID | Test | Steps | Expected result | Result |
|---|---|---|---|---|
| C1 | Button to Firebase | Press HIGH, then OFF | `/fan/powerlevel` shows 100, then 0; the web page follows | Passed |
| C2 | Web page to relays | Click LOW on the web page | LOW relay on within about 2 s | Passed |
| C3 | Voice command | Say "high speed" | HIGH relay on; Firebase shows 100 | Passed |
| C4 | Percentage voice command | Say "set the fan to 50 percent" | NORMAL relay on; Firebase shows 66 | Passed |
| C5 | Database rules | Read the database without signing in | Request refused (HTTP 401) | Passed |

## 4. Reliability tests

| ID | Test | Steps | Expected result | Result |
|---|---|---|---|---|
| R1 | Token refresh | Keep the system running for more than one hour | ESP32 keeps reading and writing Firebase | Passed |
| R2 | Wi-Fi reconnection | Turn the hotspot off and back on | ESP32 reconnects and resumes Firebase updates | Passed |
