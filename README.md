# BCA152 Smart Fan with Firebase

## Project Overview

An ESP32 smart fan that can be controlled from a web page, by voice, or with four physical push buttons. The ESP32 switches a three-channel relay module (LOW, NORMAL, HIGH speed), and three indicator LEDs show the active speed. Firebase Realtime Database connects the web page and the ESP32, and keeps the web page and the physical buttons in sync.

The original reference project used AWS IoT Core, AWS Lambda, Alexa and relays. Firebase was used instead of the AWS services and Alexa, with the professor's approval.

The first version of this project ran on an ESP32-S3 with three LEDs simulating the fan. The current version runs on an ESP32 DevKit (`esp32dev`) and adds physical buttons, an active-LOW relay module and speed indicator LEDs.
