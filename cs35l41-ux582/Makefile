# Out-of-tree build of snd-hda-scodec-cs35l41 with ASUS UX582ZM (SSID 10431A8F) support.
KVER ?= $(shell uname -r)
KDIR ?= /lib/modules/$(KVER)/build
M := $(CURDIR)/src/side-codecs

all:
	$(MAKE) -C $(KDIR) M=$(M) modules

clean:
	$(MAKE) -C $(KDIR) M=$(M) clean
