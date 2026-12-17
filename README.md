# AgroSphere

IoT smart plant monitoring and irrigation (CSE331L, Group 8).

STM32F103C8T6 (sensors, actuators, decisions) -> UART -> ESP32-WROVER-E -> Supabase -> realtime web dashboard.

- `index.html` - dashboard (open directly, or host with GitHub Pages). Paste the Supabase URL and publishable key at the top of the file or in the page settings.
- `supabase/schema.sql` - run once in the Supabase SQL Editor.
- `firmware/agrosphere-esp32/` - ESP32 bridge sketch. Copy `secrets.example.h` to `secrets.h` first. Needs the ArduinoJson (v7) library.

UART link: STM32 PA9 (TX) -> ESP32 GPIO25 (RX), STM32 PA10 (RX) <- ESP32 GPIO26 (TX), common GND.
