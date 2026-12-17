# APTrack

**APTrack** is a real-time action potential latency and threshold tracking plugin for the [Open Ephys GUI](https://open-ephys.org/gui) (v1.1.0 / Plugin API v10), designed for microneurography experiments and tracking evoked neural responses (such as C- and Aδ-fiber activity-dependent slowing).

<p align="center">
  <img src="Resources/aptrack_overview.png" alt="APTrack running inside Open Ephys GUI v1.1.0 tracking three nerve fiber units in Inferno + Thresh mode" width="100%">
</p>

---

## Key Features

- **Real-Time Evoked-Response Spectrogram & Waterfall Display** — Rolling 60-sweep latency heatmap (or 30-sweep **Waterfall Lines** trace view) with calibrated millisecond Y-axis, sweep-age X-axis, live µV colorbar with detection-threshold marker, 8 colormaps, one-click **Auto** contrast, and **Reset** view.
- **Auxiliary Data Channel Bar** — Stacked colour-grid bar beneath the heatmap displaying up to 8 additional continuous channels (e.g., stimulus intensity, thermal probe temperature) sampled at each stimulation trigger, with per-channel unit conversion (`(raw - offset) × mult`), custom units on hover, independent min/max & **Auto** scaling, show/hide toggles, and Open Ephys XML persistence.
- **Direct Plot Interactions** — Click or drag on the plot to position the search window, drag bracket handles to resize the search half-width, `Ctrl`/`Cmd` + click anywhere to add a new tracked unit, scroll to pan latency, `Ctrl`/`Cmd` + scroll for cursor-anchored zoom, and hover for a live crosshair HUD (`ms | Sweep -N | Peak uV`).
- **Multi-Unit Latency Tracking** — Track multiple nerve fibers simultaneously with color-coded latency trajectories, automatic latency following across sweeps, rolling 10-trial hit probability (`Hit %`), and real-time `SPIKE HIT` / `MISS` / `Idle` feedback.
- **Closed-Loop Stimulus Threshold Tracking (`Track V`)** — Automatically steps stimulus voltage down on hits and up on misses using configurable increase/decrease rates to converge on and report each unit's 50% firing threshold (`50% Thresh`), protected by a >4.0 V safety confirmation prompt.
- **PulsePal & uStepper Protocol Control** — Load multi-step CSV stimulus playlists (duration, voltage, rate, comments) with live step/total countdowns, pause steps (`rate = 0`), automatic Open Ephys message logging, and on-demand hardware reconnection.
- **Timestamp-Aligned Outputs & CSV Export** — Emits sample-accurate native Open Ephys `Spike` events (with signed waveforms and per-unit `sortedId`), structured JSON `TextEvent` messages to the MessageCenter, and one-click **Export CSV** of the full tracked spike history.
- **Session Persistence** — Automatically saves visualizer settings to `LastLfpLatencyPluginComponents.cfg` and offers to restore them on launch.

---

## Visualization Modes

APTrack provides 8 display styles selectable from the spectrogram toolbar or the **Options** menu:

| Mode | Description |
| :--- | :--- |
| **WHOT** | Dark grayscale background with green (above detection threshold) and red (above high threshold) highlights |
| **BHOT** | Light grayscale background with green and red threshold highlights |
| **Gray (Dark)** / **Gray (Light)** | Linear grayscale without threshold color overrides |
| **Waterfall Lines** | 30-sweep vertical trace waterfall with red threshold crossings and overlaid spike trajectories |
| **Viridis** / **Inferno** | Perceptually uniform continuous colormaps |
| **Inferno + Thresh** | Inferno colormap with cyan (above detection threshold) and red (above high threshold) highlights |

<p align="center">
  <img src="Resources/aptrack_whot.png" alt="APTrack visualizer in WHOT colormap mode" width="100%">
  <br>
  <em>APTrack dark UI in <b>WHOT</b> mode tracking three fibers simultaneously, with Unit #2 selected and voltage-tracked (<code>V</code> badge).</em>
</p>

<p align="center">
  <img src="Resources/aptrack_waterfall.png" alt="APTrack Waterfall Lines trace mode" width="85%">
  <br>
  <em><b>Waterfall Lines</b> mode displaying 30 sweeps of raw traces alongside overlaid latency trajectories.</em>
</p>

---

## Installation

### Option 1: Prebuilt Binaries (Recommended)

Prebuilt binaries for **Open Ephys GUI v1.1.0 (Plugin API v10)** are published on the [GitHub Releases](https://github.com/Microneurography/APTrack/releases) page for Windows, Linux, and macOS:

1. Install [Open Ephys GUI v1.1.0](https://github.com/open-ephys/plugin-GUI/releases/tag/v1.1.0).
2. Download the APTrack release asset for your platform and copy it into the Open Ephys plugins folder:
   - **Windows**: Copy `*.dll` into `<open-ephys>/plugins/`
   - **Linux**: Copy `*.so` into `<open-ephys>/plugins/`
   - **macOS**: Extract `OE-plugin-latency-tracker.bundle.tar.gz` into `~/Library/Application Support/open-ephys/plugins-api10/`

### Option 2: Quick Start in Open Ephys GUI

1. Launch **Open Ephys GUI**. **APTrack** appears under **SINKS** in the left Processors list.
2. Add a data source (e.g., Acquisition Board or File Reader) and drag **APTrack** onto the signal chain.
3. Click the **Tab** button (`>`) on the APTrack processor header to open the visualizer.
4. If a previous configuration exists (`LastLfpLatencyPluginComponents.cfg`), choose whether to restore it.
5. If no PulsePal is connected (e.g., offline replay with File Reader), click **Continue without PulsePal**.
6. Click **Options** (top right) to assign your **Data Channel**, **Trigger Channel**, and **Trigger Threshold**, then start acquisition.

---

## Feature Guide

### Spectrogram Toolbar & Controls

- **Status Bar (top left)**: Trigger indicator LED (flashes green on each detected stimulus), current **Sweep #**, and a live **`SPIKE HIT` / `MISS` / `Idle`** pill for the active or voltage-tracked unit.
- **Display Tools (top right)**: Colormap selector, **Auto** contrast (automatically fits `Low`, `Det`, and `High` µV thresholds and scale preset to the visible signal), and **Reset** (restores default `0 ms` start latency and window span).
- **Time Window Sliders (bottom left)**:
  - **Start Latency (ms)**: Offset from the stimulus trigger where the spectrogram bottom begins.
  - **Window Span (ms)**: Total vertical latency range displayed in the spectrogram.
  - **Search Window (ms)**: Half-width around the target latency used when detecting/following a spike.
- **Image Threshold & Range (bottom middle)**:
  - 3-handle slider and editable numeric inputs for **Low µV** (black floor), **Det µV** (spike detection threshold, synced with the selected unit), and **High µV** (saturation ceiling).
  - **Range** presets: `0-10 uV`, `0-100 uV`, `0-500 uV`, and `0-1000 uV`.

### Auxiliary Data Channel Bar

Display up to 8 additional continuous channels (such as stimulus intensity or thermal probe temperature) sampled at each stimulation trigger as a colour-coded grid directly beneath the heatmap, aligned per sweep:

<p align="center">
  <img src="Resources/aptrack_aux_hover.png" alt="APTrack auxiliary data channel colour-grid bar beneath the latency heatmap with hover readout pill" width="100%">
  <br>
  <em>Auxiliary data channel bar showing stepped stimulus intensity (<b>Stim</b>, Viridis) and thermal probe temperature (<b>Temp</b>, Thermal) aligned to each sweep, with hover readout pill displaying converted units.</em>
</p>

<p align="center">
  <img src="Resources/aptrack_aux_config.png" alt="APTrack Aux Channels configuration popover" width="100%">
  <br>
  <em>Click <b>Aux</b> in the spectrogram toolbar (or click any row label) to configure channels, per-channel show/hide, linear unit conversion (<code>(raw - offset) * mult</code>), display units, independent Min/Max or <b>Auto</b> scaling, and colour scales. All settings are saved and restored with Open Ephys XML configs.</em>
</p>

### Direct Plot Interactions

| Action | Effect |
| :--- | :--- |
| **Hover** | Shows crosshair and live HUD (`latency ms \| Sweep -N \| Peak uV`) |
| **Click / Drag** | Moves the active search bracket (and selected unit latency) |
| **Drag top/bottom bracket handles** | Resizes the search window half-width directly on the plot |
| **`Ctrl` / `Cmd` + Click** | Adds a new tracked spike group at the clicked latency |
| **Click an inactive unit bracket** | Selects that spike group |
| **Mouse wheel** | Pans start latency up/down |
| **`Ctrl` / `Cmd` + Mouse wheel** | Cursor-anchored vertical zoom (adjusts window span & start latency) |
| **`Shift` + Drag** (or Middle / Right-drag) | Pans the latency viewport vertically |
| **Click / Drag on colorbar** | Moves the cyan detection threshold (`Det`) between `Low` and `High` µV |

### Options Popover

<p align="center">
  <img src="Resources/aptrack_options.png" alt="APTrack Options popover showing channel selection, ROI readout, and trigger threshold" width="320">
</p>

Click **Options** in the top-right panel to configure:

- **Color Style Combination**: Synced with the spectrogram toolbar colormap selector.
- **Extended Scale**: Toggles between `0-10 uV` (useful for low-amplitude/replayed signals) and `0-100 uV` ranges.
- **Trigger Channel & Data Channel**: Selects the input channels for stimulus trigger detection and neural data (supports cross-stream trigger/data timestamp alignment).
- **ROI Spike Location & Value**: Displays the current search-window latency (ms) and peak amplitude (µV).
- **Trigger Threshold**: Voltage threshold (default `2.5`) used to detect stimulus trigger pulses on the trigger channel (with a 200 ms refractory period).

### Multi-Spike & Threshold Tracking

The table beneath the spectrogram manages all tracked units:

| Column | Description |
| :--- | :--- |
| **#** | Color-coded unit index (matches the trajectory line and right-edge bracket) |
| **Latency** | Current tracked latency in milliseconds (auto-updates on each hit) |
| **Hit %** | Firing probability over the last 10 sweeps, e.g., `80% (8/10)` |
| **Det. (uV)** | Detection threshold (µV) for that unit |
| **Select** | Makes this unit active for editing latency, search width, and detection threshold |
| **Track V** | Enables closed-loop stimulus voltage tracking for this unit (adds a `V` badge on the plot) |
| **50% Thresh** | Estimated stimulus voltage (V) at 50% firing probability over the rolling 10-trial window |
| **Del (`X`)** | Removes the spike group from the table |

- **Add a unit**: `Ctrl`/`Cmd` + click on the spectrogram at a fiber's latency, or position the search bracket and click **`+ Add Spike`**.
- **Closed-loop threshold tracking (`Track V`)**: When enabled on a unit, APTrack decreases the PulsePal stimulus voltage by the **Decrease Rate** after each hit and increases it by the **Increase Rate** after each miss (configured in the right-hand stimulus panel). When the unit hits 5/10 trials in the rolling window, the mean stimulus voltage is recorded as **50% Thresh**.
- **High-voltage safety guard**: Setting **Stimulus Voltage** above **4.0 V** (range `0–10 V`, bounded by `Stimulus Voltage Min` and `Max`) prompts for explicit confirmation before applying the voltage.

### PulsePal / uStepper Integration

The controller card on the right panel drives stimulus paradigms via [PulsePal](https://sanworks.io/shop/viewproduct?productID=1102) (and supports uStepper reconnection):

- **`F`**: Load a stimulus protocol CSV file (see [`Resources/example_playlist.csv`](Resources/example_playlist.csv)).
- **`>` / `[ ]`**: Start or stop the loaded protocol; displays current step summary, total time left, step time left, and step comment.
- **`Connect`**: Reconnects PulsePal / uStepper; the status LED turns green when connected.

Expected CSV playlist format:

| Duration (s) | Voltage (V)\* | Rate (Hz) | Comment |
| :---: | :---: | :---: | :--- |
| `60` | `1` | `0.5` | first phase stimulation |
| `60` | `1` | `1` | faster stimulation |
| `10` | `1` | `0` | a 10s pause (`Rate = 0` aborts pulse trains) |

*\*The `Voltage` column is parsed for compatibility/logging; active stimulation voltage is controlled from the APTrack Stimulus Voltage slider.*

When a protocol step runs, it is logged to Open Ephys messages, and PulsePal outputs:
- **Channel 1**: 0.5 ms square pulse at the APTrack stimulus voltage (delayed by 5 ms for relay switching).
- **Channel 2**: 0.5 ms, 10 V trigger feedback pulse to the acquisition system (synchronized with Channel 1).
- **Channel 3**: 10.5 ms, 10 V relay control pulse starting 5 ms before the stimulus pulse.

### Data Outputs & CSV Export

APTrack records tracked spike detections in three synchronized ways:

1. **Native Open Ephys Spike Events**: Creates a per-stream `SpikeChannel` and emits `Spike` objects with exact recording `spikeSampleNumber`, `spikeTimestamp`, signed waveform snippet, detection threshold, and `sortedId = spikeGroup + 1` (compatible with Open Ephys Record Node and Spike Viewer).
2. **Open Ephys MessageCenter JSON Events**: Emits timestamp-aligned `TextEvent` JSON payloads containing `spikeSampleLatency`, `windowSize`, `threshold`, `stimulusVoltage`, `spikePeakValue`, `spikeSampleNumber`, `triggerSampleNumber`, `spikeTimestamp`, `triggerTimestamp`, `sampleRate`, `streamId`, `trackIndex`, and `spikeGroup`.
3. **One-Click CSV Export (`Export CSV`)**: Saves all tracked detections with columns:
   ```
   spikeGroup,trackIndex,spikeSampleNumber,triggerSampleNumber,spikeTimestamp_s,triggerTimestamp_s,spikeSampleLatency_samples,spikeLatency_ms,spikePeakValue_uV,threshold_uV,stimulusVoltage_V,sampleRate_Hz,streamId
   ```

---

## Keyboard Shortcuts

Click the spectrogram area to focus it, then use:

| Key | Action |
| :--- | :--- |
| `F1` – `F4` | Select spike groups 1 – 4 |
| `Esc` | Deselect active spike group |
| `Left` / `Right` (or Numpad `4` / `6`) | Decrease / increase search bracket latency |
| `Up` / `Down` (or Numpad `8` / `2`) | Increase / decrease start latency |
| `+` / `-` (or Numpad `+` / `-`) | Increase / decrease window span (zoom out / in) |
| `Page Up` / `Page Down` (or Numpad `9` / `3`) | Increase / decrease high image threshold |
| `Home` / `End` (or Numpad `7` / `1`) | Increase / decrease low image threshold |

---

## Building from Source

APTrack targets **Open Ephys GUI v1.1.0** (Plugin API v10, JUCE 8, C++17).

### Directory Layout

Clone `open-ephys/plugin-GUI` (`v1.1.0`) alongside your plugins directory (or pass `-DGUI_BASE_DIR=/path/to/plugin-GUI` to CMake):

```bash
mkdir open-ephys-workspace && cd open-ephys-workspace
git clone --branch v1.1.0 https://github.com/open-ephys/plugin-GUI.git
mkdir -p OEPlugins && cd OEPlugins
git clone https://github.com/Microneurography/APTrack.git
```

### Linux

```bash
# 1. Install Open Ephys GUI dependencies and configure plugin-GUI
cd plugin-GUI/Resources/Scripts
sudo bash ./install_linux_dependencies.sh
mkdir -p ../../Build && cd ../../Build
cmake -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release ..

# 2. Build APTrack
cd ../../OEPlugins/APTrack
mkdir -p Build && cd Build
cmake -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release ..
cmake --build . --config Release --parallel
```

Copy the resulting `Build/APTrack.so` into your Open Ephys GUI `plugins/` directory.

### Windows (Visual Studio 2022)

1. Configure `plugin-GUI` in `plugin-GUI/Build` (`cmake -G "Visual Studio 17 2022" -A x64 ..`) and either build the GUI in **Release** mode or extract `open-ephys-v1.1.0-windows.zip` into `plugin-GUI/Build/Release/` so `open-ephys.lib` is present.
2. Build APTrack:
   ```bash
   cd OEPlugins/APTrack
   mkdir Build && cd Build
   cmake -G "Visual Studio 17 2022" -A x64 ..
   cmake --build . --config Release --parallel
   ```
3. Copy `Build/Release/APTrack.dll` into your Open Ephys GUI `plugins/` directory.

### macOS

```bash
# 1. Configure plugin-GUI
cd plugin-GUI && mkdir -p Build && cd Build
cmake -DCMAKE_BUILD_TYPE=Release ..

# 2. Build APTrack
cd ../../OEPlugins/APTrack
mkdir -p Build && cd Build
cmake -DCMAKE_BUILD_TYPE=Release -G "Unix Makefiles" ..
cmake --build . --config Release --parallel
```

Copy `Build/APTrack.bundle` into `~/Library/Application Support/open-ephys/plugins-api10/` (or run `cmake --install .`).

### CI / GitHub Actions

GitHub Actions workflows in [`.github/workflows/`](.github/workflows) automatically build APTrack for Linux, Windows, and macOS on manual `workflow_dispatch` runs and attach release binaries whenever a `v*` or `V*` tag is pushed.

---

## License & Copyright

```text
------------------------------------------------------------------

APTrack, a plugin for the Open-Ephys GUI

Copyright (C) 2019-2023 Eli Lilly and Company, University of Bristol, Open Ephys
Authors: Aidan Nickerson, Grace Stangroome, Merle Zhang, James O'Sullivan, Manuel Martinez

------------------------------------------------------------------

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <http://www.gnu.org/licenses/>.
```