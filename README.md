# ESP32-S3 Wokwi tests

A small test circuit and program for an ESP32-S3 that drives a pump and two valves. It runs in the [Wokwi](https://wokwi.com) simulator.

| Test | Expected |
|---|---|
| Start | Pump and valve outputs low |
| Pour | Pump PWM 20 kHz, 50 %. The pulse counter stops pump and valves at 500 pulses |
| Button "Power fails" | Outputs low, then a restart |
| Type `h` in the serial monitor | The program hangs, the watchdog restarts it after about 1 s |

**Run it in VS Code:** put the compiled files into `build/` (from the latest *Build* run under Actions, artifact `firmware`, or with `idf.py build`, ESP-IDF v5.5). Open this folder, press F1 and choose *Wokwi: Start Simulator*.

The pulses come from GPIO36, which is wired to the pulse input GPIO38.
