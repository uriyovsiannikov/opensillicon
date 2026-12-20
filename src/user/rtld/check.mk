RTLD_TEST := $(BUILD_DIR)/rtld-check
RTLD_HELLO := $(BUILD_DIR)/pkg/hello-system-stage/usr/bin/hello
.PHONY: rtld-check
rtld-check: check-ovmf $(BUILD_DIR)/kernel.elf $(BUILD_DIR)/initramfs.cpio \
		$(BUILD_DIR)/populate_root $(RUNTIME_FILES) $(RTLD_HELLO)
	mkdir -p $(RTLD_TEST)
	$(CC) $(LIBC_CFLAGS) -DDRIVER $(USER_C_LDFLAGS) $(LIBC_BUILD_DIR)/crt1.o \
		src/user/rtld/test.c $(LIBC_ARCHIVE) -o $(RTLD_TEST)/init
	$(CC) $(LIBC_CFLAGS) -DLIBRARY -shared -nostdlib -Wl,--hash-style=both,-soname,libfixture.so.1 \
		src/user/rtld/test.c $(SHARED_LIBC) -o $(RTLD_TEST)/libfixture.so.1
	$(CC) $(LIBC_CFLAGS) -fno-pic -fno-pie $(DYNAMIC_EXEC_FLAGS) $(DYNAMIC_CRT) \
		src/user/rtld/test.c $(RTLD_TEST)/libfixture.so.1 $(SHARED_LIBC) -o $(RTLD_TEST)/exec
	readelf -r $(RTLD_TEST)/exec | grep R_X86_64_COPY
	python3 src/tools/packers/mksilliconfs.py $(RTLD_TEST)/root.img --blocks 8192 --inodes 256
	$(BUILD_DIR)/populate_root $(RTLD_TEST)/root.img $(RTLD_TEST)/init $(RTLD_HELLO) \
		--runtime $(RUNTIME_FILES) \
		--libc $(RTLD_TEST)/exec --test-library $(RTLD_TEST)/libfixture.so.1
	python3 src/user/rtld/check.py
