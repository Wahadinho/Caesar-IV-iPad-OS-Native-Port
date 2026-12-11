# Build the Mac game from the project folder: make -f port/Makefile. Translated code is compiled separately (port/lift_cc.sh).
PC := third_party/pcrecomp/runtime
W := $(PC)/win32hle
O := work/port/obj
G := work/port/gen
DLLS ?= granny2 d3dx9_29 mss32 mssmp3 binkw32
MT := third_party/mtld3d/windows/target/native/aarch64-apple-darwin/release
CF := -arch arm64 -std=gnu11 -O2 -g -Wall -Wno-unused-function -Wno-pointer-sign -Wno-comment -fwrapv -fno-strict-aliasing -DRECOMP_MEM_BASE=0x100000000000ull -DEH32_STANDALONE -I$(PC)/recomp32 -I$(W) -Iport -Iwork/port -I$(shell xcrun --show-sdk-path)/usr/include/libxml2
OURS := main.o gdi.o wide.o misc.o crt.o audio.o d3d9.o xml.o script.o dinput8.o coreaudio.o
THEIRS := guest_mem.o hle_path.o kernel32.o kernel32_ext.o user32.o winmm.o ole32.o advapi32.o wsock32.o pe_loader.o storage.o dinput.o dsound.o
PATCHED := host_lite.o module.o kernel32_crt.o
OBJ := $(addprefix $(O)/,$(OURS) $(THEIRS) $(PATCHED) eh_mac.o tables.o)
LIFTED ?= work/lift/obj1
GAME = $(wildcard $(LIFTED)/recomp_0*.o) $(foreach d,$(DLLS),$(wildcard work/lift/dll/$(d)/obj/*.o))
work/port/caesar4: $(OBJ) $(GAME) $(MT)/libd3d9.dylib
	cp -f $(MT)/libd3d9.dylib work/port/ && install_name_tool -id @executable_path/libd3d9.dylib work/port/libd3d9.dylib 2>/dev/null && codesign -f -s - work/port/libd3d9.dylib 2>/dev/null
	echo $(OBJ) $(GAME) | tr ' ' '\n' > $(O)/link.txt
	xcrun clang -arch arm64 -Wl,-no_compact_unwind -Wl,-stack_size,0x10000000 -o $@ -filelist $(O)/link.txt work/port/libd3d9.dylib -framework AppKit -framework QuartzCore -framework CoreText -framework CoreGraphics -framework AudioToolbox -lxml2
$(O)/%.o: port/%.c port/port.h | $(G)/stamp
	xcrun clang $(CF) -c $< -o $@
$(O)/%.o: port/%.m port/port.h | $(G)/stamp
	xcrun clang $(CF) -fobjc-arc -c $< -o $@
$(addprefix $(O)/,$(THEIRS)): $(O)/%.o: $(W)/%.c | $(G)/stamp
	xcrun clang $(CF) -w -c $< -o $@
$(addprefix $(O)/,$(PATCHED) tables.o): $(O)/%.o: $(G)/%.c | $(G)/stamp
	xcrun clang $(CF) -w -c $< -o $@
$(O)/eh_mac.o: tools/host/eh_mac.c | $(G)/stamp
	xcrun clang $(CF) -w -c $< -o $@
$(O)/d3d9.o: $(G)/d3d9_gen.inc
$(G)/d3d9_gen.inc: port/gen_d3d9.py | $(G)/stamp
	python3 $< $@
$(G)/tables.c: port/link_tables.py $(wildcard work/lift/dll/*.entries.json) work/lift/gen2/recomp_dispatch.c $(G)/dlls.txt | $(G)/stamp
	python3 $< $@ $(DLLS)
$(addprefix $(G)/,$(PATCHED:.o=.c)): $(G)/stamp
	@touch $@
$(G)/stamp: port/patch_runtime.py
	mkdir -p $(O) $(G) && python3 $< $(G) && python3 tools/host/make_eh_mac.py && touch $@
$(G)/dlls.txt: FORCE | $(G)/stamp
	@echo "$(DLLS)" | cmp -s - $@ || echo "$(DLLS)" > $@
.PHONY: FORCE
.SECONDARY:
