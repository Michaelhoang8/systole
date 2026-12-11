# systole - build, test and measure the heart-rate monitor firmware.
#
#   make firmware   cross-compile for the Cortex-M3 (build/systole.elf) and print its size
#   make host       detector and device simulator for the build machine
#   make unit       C unit tests
#   make wasm       the same detector for the browser console
#   make score      run the detector over all 48 records and score it
#   make qemu       run the firmware in QEMU on real records and compare with the host build

CORE    := firmware/core
CORE_C  := $(CORE)/qrs.c $(CORE)/app.c $(CORE)/cobs.c $(CORE)/crc16.c
WARN    := -Wall -Wextra -Wshadow -Wconversion -Wno-sign-conversion -Werror
B       := build

ARM_CC  := arm-none-eabi-gcc
ARM_FLAGS := -mcpu=cortex-m3 -mthumb -Os -g -std=c11 $(WARN) -ffreestanding -fno-common \
             -ffunction-sections -fdata-sections -fstack-usage -I$(CORE)
ARM_LD  := -nostdlib -Wl,--gc-sections -Wl,-T,firmware/port/lm3s6965/lm3s6965.ld -Wl,-Map,$(B)/systole.map -lgcc

.PHONY: all firmware host unit wasm score qemu clean
all: firmware host unit wasm

$(B):
	mkdir -p $(B)

PORT_C  := firmware/port/lm3s6965/startup.c firmware/port/lm3s6965/main.c firmware/port/lm3s6965/libc.c

# systole.elf talks over UART0 (the board image); systole-emu.elf carries the
# same bytes over semihosting so QEMU can stream whole recordings quickly.
firmware: $(B)/systole.elf $(B)/systole-emu.elf
$(B)/systole.elf: $(CORE_C) $(PORT_C) firmware/port/lm3s6965/lm3s6965.ld $(CORE)/*.h | $(B)
	$(ARM_CC) $(ARM_FLAGS) -o $@ $(CORE_C) $(PORT_C) $(ARM_LD)
	@mkdir -p $(B)/stack && for f in $(B)/systole.elf-*.su; do mv -f $$f $(B)/stack/$${f#$(B)/systole.elf-}; done
	arm-none-eabi-size $@
$(B)/systole-emu.elf: $(CORE_C) $(PORT_C) firmware/port/lm3s6965/lm3s6965.ld $(CORE)/*.h | $(B)
	$(ARM_CC) $(ARM_FLAGS) -DLINK_SEMIHOST -o $@ $(CORE_C) $(PORT_C) $(ARM_LD:systole.map=systole-emu.map)
	@rm -f $(B)/systole-emu.elf-*.su

host: $(B)/detect $(B)/device
$(B)/detect: $(CORE)/qrs.c firmware/port/host/detect.c $(CORE)/qrs.h | $(B)
	cc -O2 -std=c11 $(WARN) -I$(CORE) -o $@ $(CORE)/qrs.c firmware/port/host/detect.c
$(B)/device: $(CORE_C) firmware/port/host/device.c $(CORE)/*.h | $(B)
	cc -O2 -std=c11 $(WARN) -I$(CORE) -o $@ $(CORE_C) firmware/port/host/device.c

unit: | $(B)
	cc -O1 -g -std=c11 -D_DEFAULT_SOURCE $(WARN) -Wno-conversion -fsanitize=address,undefined -fno-sanitize-recover -I$(CORE) -o $(B)/unit $(CORE_C) tests/unit/*.c -lm
	$(B)/unit

wasm: site/systole.wasm
site/systole.wasm: $(CORE)/qrs.c firmware/port/wasm/wasm.c $(CORE)/qrs.h
	clang --target=wasm32 -O2 -std=c11 $(WARN) -nostdlib -ffreestanding -I$(CORE) \
	    -Wl,--no-entry -Wl,--strip-all -o $@ $(CORE)/qrs.c firmware/port/wasm/wasm.c
	@ls -l $@ | awk '{print $$5 " bytes " $$9}'

score: $(B)/detect
	tools/detect_all.sh $(B)/detect $(B)/det
	python3 tools/score.py $(B)/det --json $(B)/score.json --min-se 0.997 --min-ppv 0.996

qemu: firmware $(B)/device
	python3 tools/on_target.py

clean:
	rm -rf $(B) site/systole.wasm
