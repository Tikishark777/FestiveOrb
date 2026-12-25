#!/usr/bin/env python3
"""Copy the ESP32 PlatformIO artifacts into the browser installer site."""
from pathlib import Path
import shutil

root = Path(__file__).resolve().parent.parent
build = root / '.pio/build/esp32dev'
target = root / 'web-installer'
target.mkdir(exist_ok=True)
for name in ('firmware.bin', 'bootloader.bin', 'partitions.bin', 'boot_app0.bin'):
    source = build / name
    if not source.exists() and name == 'boot_app0.bin':
        for alternative in (
            Path.home() / '.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin',
            Path.home() / '.platformio/packages/framework-arduinoespressif32/tools/boot_app0.bin',
        ):
            if alternative.exists():
                source = alternative
                break
    if not source.is_file():
        raise SystemExit(f'ERROR: firmware build did not create {name}')
    shutil.copy2(source, target / name)
    print('Staged', name)
