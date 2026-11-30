# Datasheets and manufacturer documents — links

[← README](../../README.md) · [Hardware](../hardware.md)

Manufacturer documents (datasheets, manuals, certificates, product pictures) are **not stored in this
repository**: they belong to their authors. This page links to the original sources instead.
A local copy for development can be kept in `Firmware/docs/<part>/` (ignored by Git).

## Field devices

| Part | Used as | Links |
|---|---|---|
| Panda **PWM-S** ultrasonic water meter, RS485 | water meter (Modbus RTU) | [product page](https://www.panda-meter.com/pwm-s-residential-ultrasonic-water-meter-dn15-dn25-product/) · [brochure (PDF)](https://www.panda-meter.com/uploads/Panda-PWM-S-Residential-Ultrasonic-Water-Meter-DN15-DN25.pdf) |
| Caleffi **644** motorised ball valve, 24 V AC | main shut-off valve | [product page (BIM)](https://bim.caleffi.com/it-it/prodotto/valvola-a-sfera-a-due-vie-motorizzata-644246) · technical sheets on [caleffi.com](https://www.caleffi.com/) (search the product code) |

## Board components

| Ref | Part | Links |
|---|---|---|
| U1 | Waveshare **ESP32-S3-DEV-KIT-N16R8-U** (SKU 34549) | [product page](https://www.waveshare.com/esp32-s3-dev-kit-n8r8.htm?sku=34549) · [schematic (PDF)](https://files.waveshare.com/wiki/ESP32-S3-DEV-KIT-N8R8/ESP32-S3-DEV-KIT-N8R8-schematic.pdf) |
| U1 | Espressif **ESP32-S3-WROOM-1U** module | [datasheet (PDF)](https://documentation.espressif.com/esp32-s3-wroom-1_wroom-1u_datasheet_en.pdf) |
| U1 | Espressif **ESP32-S3** SoC | [datasheet (PDF)](https://www.espressif.com/sites/default/files/documentation/esp32-s3_datasheet_en.pdf) |
| U2 | Waveshare **TTL TO RS485 (C)**, isolated | [product page](https://www.waveshare.com/ttl-to-rs485-c.htm) · [wiki](https://www.waveshare.com/wiki/TTL_TO_RS485_(C)) |
| PS1 | Traco Power **TEL 8-2411WI**, isolated DC/DC | [datasheet](https://tracopower.com/tel8wi-datasheet) |
| K1, K2 | Fujitsu/Takamisawa **VE-12H-K**, 12 V relay (series discontinued) | [part overview and datasheets](https://octopart.com/part/fujitsu/VE-12H-K) |
| U3 | Texas Instruments **ULN2003A** | [datasheet (PDF)](https://www.ti.com/lit/ds/symlink/uln2003a.pdf) |
| U4–U7 | Sharp **PC817** optocoupler | [datasheet (PDF)](https://global.sharp/products/device/lineup/data/pdf/datasheet/pc817xnnsz_e.pdf) |
| RV1, RV2 | TDK/EPCOS **SIOV S14K30** (B72214S0300K101) | [distributor page with datasheet](https://www.tme.eu/it/details/siov-s14k30/varistori-tht/tdk/b72214s0300k101/) |

## Earlier choices (reference only)

| Part | Note | Links |
|---|---|---|
| Traco **TDN 5-2411WI** | DC/DC used before the TEL 8-2411WI | [datasheet (PDF)](https://www.tracopower.com/products/tdn5wi.pdf) |
| Omron **G5RL-1-E / G5RL-1A-E** 5 V | relays used before the VE-12H-K | [G5RL-1-E](https://www.tme.eu/en/details/g5rl-1-e-hr-5dc/miniature-electromagnetic-relays/omron-electronic-components/g5rl-1-e-hr-5vdc/) · [G5RL-1A-E](https://www.tme.eu/en/details/g5rl-1a-e-hr-5dc/miniature-electromagnetic-relays/omron-electronic-components/g5rl-1a-e-hr-5vdc/) |

Links checked on 2026-11-30. Manufacturers move files: if a link breaks, search the part number on the
manufacturer's site.
