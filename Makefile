# G614JVRkey.kext: a Lilu plugin, plain clang against acidanthera's MacKernelSDK and Lilu's plugin SDK (no Xcode project).
# MKSDK = a MacKernelSDK checkout, LILU = a Lilu.kext DEBUG build (its Contents/Resources holds the plugin SDK).
MKSDK    ?= MacKernelSDK
LILU     ?= Lilu.kext
SDK      ?= $(shell xcrun --sdk macosx --show-sdk-path)
# Apple's clang: another clang (Homebrew's LLVM) registers the kext's global destructors through __cxa_atexit, which the kernel
# does not export, and the kext then fails to link at load.
CC       = $(shell xcrun -f clang)
CXX      = $(shell xcrun -f clang++)
OUT      ?= build
VERSION  := 1.0.2
# the objects depend on this Makefile, so a VERSION change rebuilds them all
KEXT     := $(OUT)/G614JVRkey.kext
DEFS     := -DPRODUCT_NAME=G614JVRkey -DMODULE_VERSION=$(VERSION) -D__KERNEL__ -DKERNEL -DKERNEL_PRIVATE -DDRIVER_PRIVATE -DAPPLE -DNeXT
INC      := -nostdinc -I$(MKSDK)/Headers -I$(LILU)/Contents/Resources
CFLAGS   := -arch x86_64 -mkernel -fno-builtin -fno-common -mmacosx-version-min=10.15 $(INC) $(DEFS) -O2
CXXFLAGS := -arch x86_64 -mkernel -fno-builtin -fno-common -fno-exceptions -fno-rtti -fapple-kext -mmacosx-version-min=10.15 \
            $(INC) $(DEFS) -std=gnu++17 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-inconsistent-missing-override
LDFLAGS  := -arch x86_64 -isysroot $(SDK) -L$(MKSDK)/Library/x86_64 -Xlinker -kext -nostdlib -lkmodc++ -lkmod -lcc_kext \
            -mmacosx-version-min=10.15

all: $(KEXT)

$(OUT)/G614JVRkey.o: G614JVRkey/G614JVRkey.cpp Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/plugin_start.o: $(LILU)/Contents/Resources/Library/plugin_start.cpp Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/G614JVRkey_info.o: G614JVRkey/G614JVRkey_info.c Makefile
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@

$(KEXT): $(OUT)/G614JVRkey.o $(OUT)/plugin_start.o $(OUT)/G614JVRkey_info.o G614JVRkey/Info.plist
	rm -rf $(KEXT); mkdir -p $(KEXT)/Contents/MacOS
	$(CXX) $(LDFLAGS) $(OUT)/G614JVRkey.o $(OUT)/plugin_start.o $(OUT)/G614JVRkey_info.o -o $(KEXT)/Contents/MacOS/G614JVRkey
	cp G614JVRkey/Info.plist $(KEXT)/Contents/Info.plist
	chmod -R 755 $(KEXT)
	shasum -a 256 $(KEXT)/Contents/MacOS/G614JVRkey

clean:
	rm -rf $(OUT)
.PHONY: all clean
