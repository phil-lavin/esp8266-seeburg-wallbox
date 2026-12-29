.PHONY: help test build flash flash-serial clean-dots clean ping logs restart-server

# Addresses from secrets.ini
setting  = $(shell sed -n 's/^$(1) *= *//p' secrets.ini 2>/dev/null)
JUKEBOX ?= $(call setting,jukebox_host)
BOARD   ?= $(call setting,board_host)
PORT    ?=

help:
	@echo "make test            Run the decoder tests (as shipped and with debug on)"
	@echo "make build           Build the firmware"
	@echo "make flash           Run the tests, then flash over WiFi (OTA) to $(BOARD)"
	@echo "make flash-serial    Flash over the USB-TTL adapter (J2 on Flash, then Reset)."
	@echo "                     PORT=/dev/cu.usbserial-XXXX to choose the port"
	@echo "make ping            Check the board is on the network"
	@echo "make logs            Follow the jukebox server log (selections, plays, errors)"
	@echo "make restart-server  Restart the jukebox server (asks for your sudo password)"
	@echo "make clean-dots      Delete macOS ._ files, which break the build"
	@echo "make clean           Delete the build output"

# On non-APFS drives macOS gives every written file a ._ twin, which the compiler then tries to build
clean-dots:
	@find . -name '._*' -delete

test: clean-dots
	@sh tools/decode_check/run.sh

build: clean-dots
	pio run -e esp07

flash: test
	pio run -e esp07_ota -t upload

flash-serial: test
	pio run -e esp07 -t upload $(if $(PORT),--upload-port $(PORT))

ping:
	@ping -c 3 $(BOARD)

logs:
	ssh $(JUKEBOX) journalctl -u jukebox-api -f -n 20

restart-server:
	ssh -t $(JUKEBOX) sudo systemctl restart jukebox-api

clean:
	pio run -t clean
