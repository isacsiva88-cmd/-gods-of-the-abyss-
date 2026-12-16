EE_BIN = gods.elf
EE_OBJS = main.o
EE_INCS = -I$(GSKIT)/include -I$(PS2SDK)/ports/include
EE_LDFLAGS = -L$(GSKIT)/lib
EE_LIBS = -lgskit -ldmakit -lpad -lm
EE_CFLAGS += -O2 -G0 -Wall

.PHONY: all iso clean

all: $(EE_BIN)

iso: $(EE_BIN)
	command -v xorriso >/dev/null 2>&1 || { echo "ERRO: xorriso nao esta instalado"; exit 1; }
	rm -rf disc
	mkdir -p disc
	cp $(EE_BIN) disc/GODS_000.01
	printf 'BOOT2 = cdrom0:\\GODS_000.01;1\r\nVER = 1.00\r\nVMODE = NTSC\r\n' > disc/SYSTEM.CNF
	xorriso -as mkisofs -iso-level 1 -l -sysid PLAYSTATION -V GODSABYSS -o gods.iso disc

clean:
	rm -rf $(EE_BIN) $(EE_OBJS) disc gods.iso

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
