# SPDX-License-Identifier: (GPL-2.0+ OR MIT)

obj-m += aml-isp5-adap.o
obj-m += aml-isp5-csi.o
obj-m += aml-isp5.o
obj-m += aml-imx415.o
obj-m += aml-ov08a10.o
obj-m += aml-imx585.o
obj-m += aml-imx678.o
obj-m += aml-ov8856.o
obj-m += aml-dw9714.o
ifdef CONFIG_REGULATOR
obj-m += amlogic-wl28661d.o
endif

aml-isp5-adap-y := aml_isp5/driver/adap/c4-adap.o
aml-isp5-csi-y := aml_isp5/driver/csi2/c4-csi.o
aml-isp5-y := $(patsubst $(src)/%.c,%.o,$(wildcard $(src)/aml_isp5/driver/isp5/*.c))
aml-isp5-y += $(patsubst $(src)/%.c,%.o,$(wildcard $(src)/aml_isp5/driver/isp5/hw/*.c))
aml-imx415-y := aml_isp5/driver/sensor/sensor-debugfs.o
aml-imx415-y += aml_isp5/driver/sensor/imx415/imx415.o
aml-ov08a10-y := aml_isp5/driver/sensor/sensor-debugfs.o
aml-ov08a10-y += aml_isp5/driver/sensor/ov08a10/aml_ov08a10.o
aml-imx585-y := aml_isp5/driver/sensor/sensor-debugfs.o
aml-imx585-y += aml_isp5/driver/sensor/imx585/aml_imx585.o
aml-imx678-y := aml_isp5/driver/sensor/sensor-debugfs.o
aml-imx678-y += aml_isp5/driver/sensor/imx678/aml_imx678.o
aml-ov8856-y := aml_isp5/driver/sensor/sensor-debugfs.o
aml-ov8856-y += aml_isp5/driver/sensor/ov8856/ov8856.o
aml-dw9714-y := aml_isp5/driver/lens/lens-debugfs.o
aml-dw9714-y += aml_isp5/driver/lens/dw9714/dw9714.o
amlogic-wl28661d-y := aml_isp5/driver/pmic/wl28661d.o

ccflags-y += -DA9_CHIP -DANDROID_OS
ccflags-y += -Wno-unused-function
ccflags-y += -Wno-unused-variable
ccflags-y += -Wno-unused-parameter
ccflags-y += -Wno-declaration-after-statement
ccflags-y += -Wno-error

ccflags-y += -I$(src)/aml_isp5/driver/adap
ccflags-y += -I$(src)/aml_isp5/driver/csi2
ccflags-y += -I$(src)/aml_isp5/driver/isp5
ccflags-y += -I$(src)/aml_isp5/driver/isp5/hw
ccflags-y += -I$(src)/aml_isp5/driver/sensor
ccflags-y += -I$(src)/aml_isp5/driver/sensor/imx415
ccflags-y += -I$(src)/aml_isp5/driver/sensor/ov08a10
ccflags-y += -I$(src)/aml_isp5/driver/sensor/imx585
ccflags-y += -I$(src)/aml_isp5/driver/sensor/imx678
