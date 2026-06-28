# MelonN3DS for Nintendo 3DS (Experimental Proof of Concept)

> [!WARNING]
> **This is an early proof-of-concept (PoC) prototype. It is SUPER rough and NOT really playable.** 
> Performance is currently very low, hovering around **5 to 15 FPS** in games like *New Super Mario Bros.* This release is shared solely to demonstrate technical feasibility and to allow testing of the core 3DS port.

---

## Hardware Requirements
- **New Nintendo 3DS / New Nintendo 3DS XL / New Nintendo 2DS XL** is **STRICTLY REQUIRED**.
- This emulator will **NOT** run on Old Nintendo 3DS, Old Nintendo 3DS XL, or Old Nintendo 2DS hardware (due to much lower CPU clock speeds and memory limits).

---

## Installation & Setup Instructions

To run Melon3DS on your New 3DS, you must provide your own Nintendo DS BIOS files and structure the SD card correctly.

### 1. File Placement on SD Card
Create or copy the following folder structure on your Nintendo 3DS SD card:

```
[SD Card Root]
├── 3ds/
│   └── Melon3DS.3dsx                <-- Place the executable here
└── Melon3DS/                        <-- Create this folder on the root of your SD card
    ├── bios7.bin                    <-- Place your DS ARM7 BIOS here (Required)
    ├── bios9.bin                    <-- Place your DS ARM9 BIOS here (Required)
    ├── firmware.bin                 <-- Place your DS firmware here (Optional/Recommended)
    ├── roms/
    │   └── test.nds                 <-- Place your NDS game here and rename it to test.nds
    ├── save/                        <-- Used for game save files (.sav)
    ├── states/                      <-- Used for emulator save states
    └── config/                      <-- Used for configuration files
```

### 2. Preparing Files
1. Copy the compiled **`Melon3DS.3dsx`** file into the `/3ds/` folder on your SD card.
2. Copy the **`Melon3DS`** folder structure (included in this release) to the root of your SD card.
3. Put your official Nintendo DS BIOS dumps directly in `sdmc:/Melon3DS/`:
   - Must be named exactly **`bios7.bin`** and **`bios9.bin`**.
4. Put the Nintendo DS ROM you wish to play in the `sdmc:/Melon3DS/roms/` folder:
   - **Important**: Currently, the ROM path is hardcoded. You **MUST** rename your game to **`test.nds`** and place it in the `roms` directory.

### 3. Launching
1. Insert the SD card back into your New Nintendo 3DS.
2. Launch the **Homebrew Launcher** (via your preferred exploit, e.g., Rosalina menu).
3. Find and select **Melon3DS** to launch.

---

## Current Status and Known Issues
- **Performance**: Expect 5–15 FPS. Frame pacing is rough, and audio is slow/choppy.
- **Visuals**: Rendered at native Nintendo DS resolution centered on the 3DS screens.
- **Controls**: Button mappings are active, but custom mappings or touch screen configurations are not yet fully customizable in-app.
- **Logs**: If the emulator crashes or exits, a log file is written to `sdmc:/Melon3DS/melon3ds.log` for troubleshooting.

---

## License and Source Code
This project is open-source and built upon the **melonDS** emulator. 
- **Source Code**: The full source code is available in this GitHub repository. You can clone, modify, and build it yourself.
- **License**: This software is licensed under the **GNU General Public License v3 (GPLv3)**. A copy of the license is included in the root of the source repository.
