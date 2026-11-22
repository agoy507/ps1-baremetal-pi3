# Skema Wiring Stik PS1 / DualShock ke GPIO Raspberry Pi 3

Firmware bare-metal ini mendukung pembacaan controller PlayStation 1 asli (Digital Pad atau DualShock SCPH-1200) secara langsung melalui protokol SPI pada header 40-pin GPIO Raspberry Pi 3.

## Pinout Konektor Stik PS1 (Tampak Depan Port)

```
+-----------------------------------+
|  1   2   3   4   5   6   7   8   9|
| [o   o   o   o   o   o   o   o   o|
+-----------------------------------+
```

| Pin PS1 | Nama Sinyal | Warna Kabel Standar | RPi 3 GPIO (Player 1) | RPi 3 GPIO (Player 2) |
|:-------:|:-----------:|:-------------------:|:---------------------:|:---------------------:|
| **1**   | **DATA**    | Cokelat (Brown)     | GPIO 10 (Pin 19)      | GPIO 10 (Paralel)     |
| **2**   | **COMMAND** | Oranye (Orange)     | GPIO 9  (Pin 21)      | GPIO 9  (Paralel)     |
| **3**   | **VIBRATION**| Abu-abu (Grey)     | 7V-9V Eksternal       | 7V-9V Eksternal       |
| **4**   | **GROUND**  | Hitam (Black)       | GND (Pin 6 / 20)      | GND (Pin 14 / 30)     |
| **5**   | **POWER**   | Merah (Red)         | +3.3V (Pin 1)         | +3.3V (Pin 17)        |
| **6**   | **ATT (CS)**| Kuning (Yellow)     | **GPIO 8 (Pin 24)**   | **GPIO 7 (Pin 26)**   |
| **7**   | **CLOCK**   | Biru (Blue)         | GPIO 11 (Pin 23)      | GPIO 11 (Paralel)     |
| **8**   | **N/C**     | Putih (White)       | Tidak Terhubung       | Tidak Terhubung       |
| **9**   | **ACK**     | Hijau (Green)       | **GPIO 25 (Pin 22)**  | **GPIO 24 (Pin 18)**  |

> **Catatan Wiring Player 2**:
> Jalur kabel **DATA, COMMAND, CLOCK, POWER, dan GROUND** dapat digabungkan/diparalel langsung antara Player 1 dan Player 2. Hanya kabel **ATT (Chip Select)** dan **ACK** yang harus dipisah jalurnya agar CPU dapat membedakan kontroler Player 1 dan Player 2 secara bergantian.

> **Catatan Teknis**: 
> - Pin **DATA (Pin 1)** membutuhkan resistor *pull-up* $10\text{ k}\Omega$ ke tegangan +3.3V jika controller PS1 Anda tidak memiliki pull-up internal.
> - Stik USB atau gamepad Xbox/DualShock 4 via port USB juga didukung melalui USB HID driver bare-metal.
