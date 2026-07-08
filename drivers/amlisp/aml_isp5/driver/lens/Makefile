M_PATH := $(shell dirname $(lastword $(MAKEFILE_LIST)))

obj-m += dw9714.o
dw9714-objs := lens-debugfs.o dw9714/dw9714.o

LOCAL_INCLUDES := -I$(M_PATH)/ \
                  -I$(M_PATH)/dw9714/

ccflags-y += -DA9_CHIP -DANDROID_OS
ccflags-y += -Wno-unused-function
ccflags-y += -Wno-unused-variable
ccflags-y += $(LOCAL_INCLUDES)
ccflags-y += -Wno-declaration-after-statement -Wno-error
EXTRA_CFLAGS += $(LOCAL_INCLUDES)

all:
	@$(MAKE) -C $(KERNEL_SRC) M=$(M) modules

clean:
	@$(MAKE) -C $(KERNEL_SRC) M=$(M) clean