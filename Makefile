# make                    -> builds the sketch (default: thumby_keyboard)
# make flash              -> builds and copies to the Thumby (put it into the bootloader
#                            first: switch off, hold D-pad down, switch on)
# make flash SKETCH=hello -> another sketch
SKETCH ?= thumby_keyboard
CLI    := tools/bin/arduino-cli --config-file arduino-cli.yaml
FQBN   := rp2040:rp2040:rpipico
DRIVE  ?= $(firstword $(wildcard /run/media/$(USER)/RPI-RP2 /media/$(USER)/RPI-RP2))
OUT    := build/$(SKETCH)

.PHONY: build flash
build:
	$(CLI) compile -b $(FQBN) --libraries libraries --warnings default --output-dir $(OUT) $(SKETCH)

flash: build
	@test -f "$(DRIVE)/INFO_UF2.TXT" || { echo "No RPI-RP2 drive found"; exit 1; }
	cp $(OUT)/$(SKETCH).ino.uf2 "$(DRIVE)/"
	sync
