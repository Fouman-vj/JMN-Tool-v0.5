<p align="center">
  <img src="icon.png" alt="JMN Tool Icon" width="200">
</p>

<h1 align="center">JMN Tool v0.5</h1>

<p align="center">Audio- und VJ-Programm für Linux mit Mixer, Synth, Voice und MIDI.</p>

## Bauen

Benötigt werden CMake, ein C++-Compiler und die Entwicklerpakete der verwendeten Bibliotheken (unter anderem ALSA). Beim ersten Konfigurieren lädt CMake Abhängigkeiten aus dem Internet.

```bash
cmake -S gui -B build-gui -DCMAKE_BUILD_TYPE=Release
cmake --build build-gui -j4
```

## Starten

```bash
./build-gui/jmn_gui
```

## VJ-Clips und Credits

Die Videoclips sind nicht im Repository enthalten. Ihre Quellen und Lizenzen stehen in [`shorts2/credits.txt`](shorts2/credits.txt).

## Lizenz

Copyright (c) 2026 toomad.

Dieses Programm ist freie Software unter der GNU General Public License, Version 3 (GPL-3.0-only), siehe [`LICENSE`](LICENSE). Es wird ohne jede Gewährleistung verbreitet.
Für miniaudio gilt [`third_party/LICENSE.miniaudio`](third_party/LICENSE.miniaudio).
