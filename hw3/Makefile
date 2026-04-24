obj-m += kfetch_mod_314581019.o

# 指向提供的 devkit 路徑 (假設已解壓縮在當前目錄的 linux-6.8-riscv-devkit)
KDIR ?= $(PWD)/linux-v6.8-devkit

all:
	$(MAKE) ARCH=riscv CROSS_COMPILE=riscv64-linux-gnu- -C $(KDIR) M=$(PWD) modules

clean:
	$(MAKE) ARCH=riscv CROSS_COMPILE=riscv64-linux-gnu- -C $(KDIR) M=$(PWD) clean