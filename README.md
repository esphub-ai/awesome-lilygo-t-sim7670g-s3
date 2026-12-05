# awesome-lilygo-t-sim7670g-s3

EspHub projects and firmware examples for LILYGO T-SIM7670G-S3.

## On EspHub

[EspHub](https://esphub.ai) gives coding agents such as Claude Code, Codex, and Cursor MCP tools to build, wirelessly OTA-flash, roll back, and remotely access ESP32 boards. The projects in this repository are published to the EspHub catalog and can be installed over the air.

- **Board pages:** [LILYGO T-SIM7670G-S3-Standard](https://esphub.ai/boards/lilygo/t-sim7670g-s3-standard)
- **Project pages:** [T-SIM7670G-S3 LTE & GNSS Dashboard](https://esphub.ai/projects/t-sim7670g-s3-lte-gnss-dashboard) · [ESP-Modem Console](https://esphub.ai/projects/esp-modem-console) · [AP to PPPoS 4G LTE Router](https://esphub.ai/projects/ap-to-pppos-4g-lte-router)
- **Browse:** [All LILYGO boards](https://esphub.ai/boards/lilygo) · [All ESP32 boards](https://esphub.ai/boards) · [All projects](https://esphub.ai/projects)

## Supported Boards

| Board ID | Model | SoC | Flash | PSRAM |
|---|---|---|---|---|
| `lilygo/t-sim7670g-s3-standard` | LILYGO T-SIM7670G-S3-Standard | `esp32s3` | 16 MB (Quad) | Quad (2 MB) |

## Projects (3)

| Slug | Name | Boards | EspHub Project ID |
|---|---|---|---|
| [ap-to-pppos](projects/ap-to-pppos) | AP to PPPoS 4G LTE Router | `lilygo/t-sim7670g-s3-standard` | `0af49f10-7afd-4a57-b542-779f2697b737` |
| [lte-gnss-dashboard](projects/lte-gnss-dashboard) | T-SIM7670G-S3 LTE & GNSS Dashboard | `lilygo/t-sim7670g-s3-standard` | `8d748ac6-bfb9-4a02-baba-a2e2bb69664f` |
| [modem-console](projects/modem-console) | ESP-Modem Console | `lilygo/t-sim7670g-s3-standard` | `e27262f1-7307-465f-a228-808220030c6e` |

## Upstream Vendor Example Status (Skipped)

| Upstream Repository | Examples | Status | Reason |
|---|---|---|---|
| `Xinyuan-LilyGO/LilyGo-Modem-Series` | All ~70 examples (`ATdebug`, `GPS_BuiltIn`, `HttpClient`, `MqttClient`, `CameraWebServer`, etc.) | Skipped | Arduino / PlatformIO-Arduino sketches (`.ino`) only; no native ESP-IDF CMake projects exist for the T-SIM7670G-S3 series. |
| `Xinyuan-LilyGO/LilyGo-Modem-Series-MicroPython` | Modem scripts | Skipped | MicroPython only; not native ESP-IDF. |

## Local Validation & Build

```bash
npm run validate
npm test
python3 scripts/build.py --all --out dist
```

## Return to EspHub Bootloader

For an in-app **Return to EspHub Bootloader** action, include `eh_agent.h` and call `eh_enter_bootloader()` after `eh_agent_start()` succeeds. The device restarts on success. If the call returns an error, report it in the application.

- **`lte-gnss-dashboard`:** Click **Return to Bootloader** in the web dashboard header (`POST /api/bootloader`) or call `bootloader_enter` from EspHub.
- **`modem-console`:** Run `bootloader` in the USB-Serial/JTAG console or call `bootloader_enter` from EspHub.
- **`ap-to-pppos`:** Runs `WIFI_MODE_APSTA` with saved EspHub Wi-Fi credentials so `bootloader_enter` works remotely over Wi-Fi STA.
