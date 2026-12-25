# systole

<img src="docs/media/demo.webp" alt="A heart monitor with a glowing heart-rate display beside a scrolling heart trace, with each beat it counts marked underneath" width="100%">

**The software inside a heart-rate monitor, small enough for a tiny chip. On 48 real hospital recordings it finds 99.74% of the 109,494 beats that heart doctors marked by hand.**

### [Watch it work](https://michaelhoang8.github.io/systole/) · [Shake it](https://michaelhoang8.github.io/systole/shake.html)

The page plays real recordings onto heart-trace paper, with the doctors' marks above and the monitor's beats below. Missed beats are circled and extra ones crossed, as they happen. It's the same C code the chip runs: 3.2 KB of it there, and compiled again for your browser.

## Results

Scored beat by beat against the [MIT-BIH Arrhythmia Database](https://physionet.org/content/mitdb/1.0.0/), the standard test set for beat detectors, following ANSI/AAMI EC57. A marked beat counts as found if the firmware reports one within 150 ms, and episodes of ventricular flutter are left out of scoring, as the standard requires.

| | Beats | Missed | Extra | Found (sensitivity) | Real (positive predictivity) |
|---|---:|---:|---:|---:|---:|
| All 48 records | 109,494 | 281 | 353 | **99.74%** | **99.68%** |
| 44 records without pacemakers | 100,733 | 272 | 336 | 99.73% | 99.67% |

For comparison, Pan & Tompkins' 1985 paper reports detecting 99.3% of QRS complexes on this database, and a 2018 re-evaluation of their original algorithm on the same 109,494 beats measured 99.73% sensitivity and 99.33% positive predictivity ([JMIR mHealth and uHealth, 2018](https://pmc.ncbi.nlm.nih.gov/articles/PMC5996177/), Table 1). The hardest record here is 108 (tall P waves and noise): 97.6% found and 89.7% real.

| On the chip | |
|---|---|
| Target | TI Stellaris LM3S6965, Arm Cortex-M3 (256 KB flash, 64 KB RAM), run in QEMU |
| Flash | **3,264 bytes** (1.3%) |
| RAM | 2,820 bytes of variables + 4 KB reserved for the stack. The deepest stack ever touched was **584 bytes** |
| Work per sample | **112–223 instructions** (median 171), counted by QEMU. At 360 samples a second that is under 0.2% of a 50 MHz Cortex-M3 |
| Run-time allocation | None. No heap, no C library, no operating system |

## Shake it

<img src="docs/media/shake.webp" alt="A pink diner page with a milkshake that shakes. As a slider moves up, the heart trace gets messier and made-up beats appear" width="100%">

Ordinary recordings are the easy part. [This page](https://michaelhoang8.github.io/systole/shake.html) adds the real wobble of a loose sticker, tense muscles or breathing, and you choose how much. Over the standard half-hour tests:

| Wobble, next to a heartbeat | Beats found, of 1,856 | Beats made up |
|---|---:|---:|
| A sixteenth as strong | 1,856 | 0 |
| An eighth | 1,856 | 1 |
| A quarter | 1,855 | 370 |
| Half | 1,811 | 1,124 |
| The same | 1,694 | 1,623 |
| Twice | 1,345 | 1,841 |

So it hardly misses. It makes things up, and that looks like a racing heart in someone who's only fidgeting.

A good monitor should say “hold still” instead of showing that number. I tried a [published set of checks](https://doi.org/10.1109/JBHI.2014.2338351) without changing its limits. In the shaken recordings it caught 498 of the 499 ten-second stretches with a wrong count. But in the 48 ordinary recordings it also said “hold still” for 20% of the counts that were right, mostly for people whose hearts beat unevenly. It's good at spotting a loose sticker, and it shouldn't be used to wave away an odd rhythm.

## Screenshots

<img src="docs/media/hero.png" alt="The monitor and the ECG strip playing record 106" width="100%">

| | |
|---|---|
| <img src="docs/media/stages.png" alt="The band-passed signal, the integrator crossing its adaptive threshold, and the decisions"> | <img src="docs/media/scores.png" alt="A tile per record with its score"> |
| <img src="docs/media/chip.png" alt="Memory use, cost per sample and the firmware's data flow"> | <img src="docs/media/wire.png" alt="One beat frame, byte by byte, before and after COBS decoding"> |

## How it works

```
                 ┌──────────── firmware/core (portable C11, integer only) ────────────┐
UART0 ─▶ IRQ ─▶ ring ─▶ COBS + CRC-16 ─▶ qrs_step(sample) ─▶ beat queue ─▶ frame ─▶ UART0
 (main.c)   (ring.h)   (cobs.c, crc16.c)      (qrs.c)                       (app.c)
```

**The detector** (`firmware/core/qrs.c`) follows the classic Pan–Tompkins design. I re-derived it for 360 Hz and wrote it in integer arithmetic:
* band-pass with two integer filters (about 5–11 Hz);
* a five-point derivative;
* squaring, clamped so it can never overflow;
* a 150 ms moving-window integrator.

Each hump in the integrator is compared with adaptive signal and noise levels:
* peaks within 200 ms of a beat are ignored;
* low-slope peaks within 360 ms are treated as T waves;
* after a gap of 166% of the usual beat-to-beat (RR) interval, the strongest rejected peak is taken after all (search-back).

It learns its levels in the first 2 seconds and learns again after 8 silent seconds. Its whole state is a 1,572-byte struct.

**The firmware** (`firmware/port/lm3s6965/`):
* Startup: a vector table, a reset handler that copies `.data`, zeroes `.bss` and paints the stack, and a linker script for the chip's memory map.
* Serial input: an interrupt-driven UART driver that only copies bytes into a lock-free single-producer, single-consumer ring buffer.
* Main loop: decodes frames and runs the detector, sleeping in `WFI` whenever the ring is empty.
* SysTick: interrupts at 1 kHz, acting as a wake-up safety net and as a 32-bit clock that measures the detector.

**The protocol** (`firmware/core/proto.h`) carries the samples in and the beats out as COBS-framed packets with a sequence number and a CRC-16. The firmware counts corrupt frames, lost frames and receive overruns, and reports them on request.

**The same code, four builds:**

| Build | What it is for |
|---|---|
| `build/systole.elf` | the board image: serial over UART0 |
| `build/systole-emu.elf` | the same firmware with the serial link moved to semihosting, so QEMU can stream whole half-hour recordings quickly |
| `build/device`, `build/detect` | the firmware's logic built for a PC, used for scoring and as the reference |
| `site/systole.wasm` | the detector for the browser console |

`tools/on_target.py` streams all 48 records through the emulated board. The beats it reports must match the PC build byte for byte. It also runs a minute of three records through the real UART interrupt path.

## Tests

Everything below runs in GitHub Actions on every push. The console is published only if it all passes.

* **15 C unit tests**, built with AddressSanitizer and UndefinedBehaviorSanitizer:
  * CRC check value; COBS round trips, 254-byte runs and malformed input; ring order, wrap-around and overrun;
  * the detector on synthetic signals: every beat in a steady rhythm, heart rate reads 75.0, a weak beat recovered, nothing on a flat line, baseline wander, full-scale input;
  * the protocol: corrupt, missing and oversized frames are counted.
* **The 48-record score**, which fails the build below 99.7% sensitivity or 99.6% precision.
* **Firmware in QEMU** must match the PC build on every record, plus three UART runs with zero corrupt, lost or overrun frames.
* **The WebAssembly build** must match the PC build on every record.
* **Shake it**: the noise test and the “hold still” checks run again from the original recordings, 5 tests of the maths behind them, and a browser uses the page at computer and phone size.
* **13 Python tests**: the EC57 matcher, the host's COBS and CRC code, every record's header checksums, and the published total of 109,494 beats.
* **All C code compiles with `-Wall -Wextra -Wconversion -Werror`.**

## Run it yourself

```bash
sudo apt install gcc-arm-none-eabi qemu-system-arm clang lld
pip install numpy pytest wasmtime

tools/fetch_mitdb.sh                          # 48 records from PhysioNet (~100 MB)
python tools/mitdb.py verify data/mitdb       # every signal against its header checksum
python tools/mitdb.py export data/mitdb data/raw

make firmware host unit wasm                  # cross-compile, build, unit tests
make score                                    # all 48 records against the annotations
python tools/on_target.py                     # the firmware in QEMU vs the PC build (~3 min)
python tools/shake.py && node tools/still.mjs     # the shaken recordings (~40 MB more)
python tools/site_data.py && python -m http.server -d site
```

## Honest scope

* **Not run on physical silicon.** The firmware runs on an emulated Cortex-M3 in QEMU. Instruction counts come from QEMU's instruction counter, not a cycle counter: on a real Cortex-M3 most instructions take one cycle, but loads, branches and divisions take more.
* **The emulator image swaps the serial link.** QEMU's model of this UART is slow for long streams, so full recordings go through `systole-emu.elf`, which reads and writes the identical protocol bytes over semihosting. The UART path itself is tested on one-minute stretches, paced to avoid the emulator's buffer overruns. Separately, QEMU didn't wake from `WFI` for an interrupt that was pending while masked, so the idle loop uses a 1 kHz SysTick wake-up instead of the tighter idiom. Both choices are commented in `main.c`.
* **No separate test set.** I developed and tuned the detector while looking at the same 48 records it is scored on, as most published detectors on this database are. Its parameters are the textbook ones and were not fitted per record, but a fresh database would be a fairer test.
* **It detects beats; it doesn't diagnose.** It finds QRS complexes and heart rate on one lead. Telling normal beats from abnormal ones is a different, harder problem.
* **Not a medical device.** It has not been validated for clinical use.

## Data and credits

MIT-BIH Arrhythmia Database: Moody GB, Mark RG, *The impact of the MIT-BIH Arrhythmia Database*, IEEE Eng in Med and Biol 20(3):45–50 (2001), via [PhysioNet](https://physionet.org/content/mitdb/1.0.0/) (Goldberger et al., 2000), Open Data Commons Attribution License 1.0. The detector follows Pan J, Tompkins WJ, *A Real-Time QRS Detection Algorithm*, IEEE Trans Biomed Eng 32(3):230–236 (1985); the C implementation is my own. Shaken recordings: Moody GB, Muldrow WE, Mark RG, *A noise stress test for arrhythmia detectors*, Computers in Cardiology 11:381–384 (1984), via [PhysioNet](https://physionet.org/content/nstdb/1.0.0/). “Hold still” checks: Orphanidou C and others, *Signal-Quality Indices for the Electrocardiogram and Photoplethysmogram*, IEEE J Biomed Health Inform 19(3):832–838 (2015). Type: IBM Plex Sans Condensed, Pacifico and Josefin Sans, SIL Open Font License (licences in `site/fonts`).
