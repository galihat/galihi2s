# galihi2s: I2S di PULPissimo (simulasi RTL dan FPGA ZCU104)

Program uji agar modul I2S di PULPissimo v6 bisa dipakai lewat core + uDMA. Hardware audio yang dipakai adalah **Pmod I2S2 (Digilent)** di FPGA **ZCU104**.

## Latar belakang

Di PULPissimo v6 ada beberapa hal yang membuat I2S belum bisa langsung dipakai:

1. Jalur TX I2S terputus di uDMA.
2. Belum ada MCLK, padahal Pmod I2S2 (CS5343/CS4344) membutuhkannya.
3. RX 2 kanal (SD1) tidak berjalan.

Perbaikannya:

- **Hardware (RTL PuLPissimo, ada di repo yang berbeda):**
  - Jalur TX disambungkan dari uDMA sampai ke pin.
  - MCLK dikeluarkan untuk ADC dan DAC dari clock periferal, yaitu sumber yang sama dengan divider SCK/WS, supaya sefase.
  - Pin SD1 dipakai ulang untuk MCLK channel RX, dan pin `sdio_data0-3` dipakai untuk jalur TX.
- **Software:** pulp-runtime yang dimodifikasi (lihat bagian di bawah) dan program uji tersedia di repo ini.

## Isi repo

| Folder | Keterangan |
|---|---|
| `hello/` | Contoh asli: hello world untuk mengecek toolchain dan runtime |
| `i2s_asli/capture/` | Contoh asli: capture I2S sebelum dimodifikasi (tidak bisa jalan)|
| `i2s/` | Langkah 0/1: RX I2S via driver `i2s.c`. MCLK = 22.5792 MHz (512 × 44.1 kHz), SCK = MCLK/8 = 2.8224 MHz, LRCK = 44.1 kHz (hanya RX)|
| `i2s_loopback/` | Digunakan untuk simulasi RTL. sudah memiliki RX dari dengan model ADC dan TX dengan DAC di `tb_pulp.sv`.|
| `i2s_echo/` | Digunakan untuk berjalan di FPGA. RX dan TX memakai uDMA continuous mode di atas ring buffer L2 yang sama|

## pulp-runtime yang dimodifikasi

Semua program di repo ini butuh pulp-runtime dari branch `i2s`:
https://github.com/galihat/pulp-runtime-galihi2s/tree/i2s



## Catatan FPGA

- Clock: SoC 20 MHz, periferal 22.5792 MHz. Sample rate aktual sekitar 44081 Hz.
- Pmod I2S2 Digilent: Menggunakan PMOD 1 pada ZCU104 (LANGSUNG COLOK SAJA).
- Output dibaca lewat UART (115200 baud, misalnya pakai PuTTY). Program di-load lewat OpenOCD + GDB.
