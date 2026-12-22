# The romfs packer, tools/dgx_romfs.py, and the reader of include/dgx_romfs.h against its images, on the computer and with
# a partition of a chip: make -C test/romfs
ROOT := ../..
include $(ROOT)/host/dgx_host.mk
ifeq ($(origin CC),default)
CC := gcc
endif
CFLAGS ?= -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer
# -Wno-format: ESP32 logs print size_t with %u, which is 32-bit only there.
CFLAGS += $(DGX_HOST_CFLAGS) -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-format
BUILD  := build
PACKER := $(ROOT)/tools/dgx_romfs.py
IMAGES := $(addprefix $(BUILD)/, pack.romfs large.romfs noblock.romfs names.romfs big.romfs genromfs.romfs)

all: packer reader partition kit

packer:
	python3 test_romfs.py

# the kit for making packs without ESP-IDF, tools/dgx_kit.py, and its command, tools/dgx_pack.py
kit:
	python3 test_kit.py

reader: $(BUILD)/test_romfs_read $(IMAGES)
	./$<

$(BUILD)/test_romfs_read: test_romfs_read.c $(DGX_HOST_SRCS_ROMFS) $(wildcard $(ROOT)/include/*.h) $(ROOT)/test/host/check.h | $(BUILD)
	$(CC) $(CFLAGS) $(DGX_HOST_CPPFLAGS) -I$(ROOT)/test/host -o $@ test_romfs_read.c $(DGX_HOST_SRCS_ROMFS)

partition: $(BUILD)/test_romfs_partition $(BUILD)/pack.romfs $(BUILD)/large.romfs $(BUILD)/noblock.romfs
	./$<

# romfs_partition.c as a chip has it is included by the test, and esp_partition.h of this directory stands for ESP-IDF's
$(BUILD)/test_romfs_partition: test_romfs_partition.c esp_partition.h $(DGX_HOST_SRCS_ROMFS) $(wildcard $(ROOT)/include/*.h) $(ROOT)/test/host/check.h | $(BUILD)
	$(CC) $(CFLAGS) $(DGX_HOST_CPPFLAGS) -I. -I$(ROOT)/src -I$(ROOT)/test/host -o $@ test_romfs_partition.c $(ROOT)/src/romfs/romfs.c

# byte i of a file of n bytes is (i * 7 + n) & 255, so that the test knows the contents
$(BUILD)/tree.stamp: Makefile | $(BUILD)
	rm -rf $(BUILD)/tree
	mkdir -p $(BUILD)/tree/d/e
	cd $(BUILD)/tree && python3 -c 'for p, n in (("a.txt", 3), ("empty", 0), ("d/b.bin", 600), ("пример.txt", 12)): open(p, "wb").write(bytes((i * 7 + n) & 255 for i in range(n)))'
	touch $@

$(BUILD)/pack.romfs: $(BUILD)/tree.stamp $(PACKER)
	python3 $(PACKER) pack $(BUILD)/tree $@ --volume res --version 1.4 --align 64 --program "panel43 2"

$(BUILD)/noblock.romfs: $(BUILD)/tree.stamp $(PACKER)
	python3 $(PACKER) pack $(BUILD)/tree $@ --volume res --align 64 --no-block

$(BUILD)/names.romfs: $(BUILD)/tree.stamp $(PACKER)
	python3 $(PACKER) pack - $@ --volume abcdefghijklmnopqrstuvwxyz01234 --add n/$$(printf 'q%.0s' $$(seq 127))=$(BUILD)/tree/d/b.bin

# as genromfs lays it out, without genromfs
$(BUILD)/genromfs.romfs: $(BUILD)/tree.stamp test_romfs.py
	python3 -c 'import test_romfs; open("$@", "wb").write(test_romfs.genromfs_image("$(BUILD)/tree"))'

# a pack of several blocks of 64 KB, of bytes in no pattern; its size is not a multiple of 16, for its version
$(BUILD)/large.romfs: $(PACKER) Makefile | $(BUILD)
	python3 -c 'import random; open("$(BUILD)/large.bin", "wb").write(bytes(random.Random(1).choices(range(256), k=150000)))'
	python3 $(PACKER) pack - $@ --volume large --version 2.0.1 --add large=$(BUILD)/large.bin

# a file larger than the buffer of stdio
$(BUILD)/big.romfs: $(PACKER) Makefile | $(BUILD)
	python3 -c 'open("$(BUILD)/big.bin", "wb").write(bytes(100000))'
	python3 $(PACKER) pack - $@ --volume big --add big=$(BUILD)/big.bin

$(BUILD):
	mkdir -p $@

clean:
	rm -rf $(BUILD)

.PHONY: all packer kit reader partition clean
