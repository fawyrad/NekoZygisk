<p align="center"><img src="module/src/banner.jpg" alt="NekoZygisk"></p>

# NekoZygisk

Standalone Zygisk implementation for KernelSU, SukiSU, APatch and Magisk.

## Features

- Zero-IPC fast-path: hidden apps don't wake up the daemon over unix sockets
- NekoWheel toggles for memory and env cleanup (`ANON_MAPS`, `WIPE_ELF`, `VMA_SCRUB`, `ENV_SCRUB`, `FD_SCRUB`, `STRICT_STEALTH`, `KEEP_KSU_UMOUNT`)
- Per-app soft mode (`soft_apps.txt`): turns off `ANON_MAPS`, `WIPE_ELF` and `STRICT_STEALTH` only for games while keeping full hiding on banks/detectors
- Blacklist and whitelist modes
- Anti-bootloop safe mode (triggers after 2 failed boots, can be cleared from WebUI)
- Built-in WebUI for presets, per-app lists, config export/import, module toggles and logcat
- OTA updates via `updateJson`

## Requirements

- Android 10 - 17 (`arm64-v8a` / `armeabi-v7a`)
- KernelSU / SukiSU / APatch / Magisk (disable built-in Zygisk in Magisk)

## Install

1. Flash `NekoZygisk.zip` in your root manager
2. Reboot
3. Open WebUI from the module list if you need to change presets or per-app lists

## Config

Files live in `/data/adb/nekozygisk/` and survive reboots:

- `neko.conf` (global flags)
- `stealth_apps.txt` (hidden apps, or allowed apps in whitelist mode)
- `soft_apps.txt` (per-app soft/gaming overrides)

---

by [@summering](https://t.me/summering)
