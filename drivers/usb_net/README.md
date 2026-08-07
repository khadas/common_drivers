# QMI WWAN Q 驱动移植说明

## 移植概述

将 `qmi_wwan_q.c` 从 GKI 内核树 (`common/drivers/net/usb/`) 移植到 DDK 外置模块 (`common_drivers/drivers/usb_net/`)，以支持 GKI 2.0 编译。

## 文件变更清单

### 1. 新建文件

| 文件 | 说明 |
|------|------|
| `drivers/usb_net/qmi_wwan_q.c` | 从 `common/drivers/net/usb/qmi_wwan_q.c` 复制并修改 |
| `drivers/usb_net/Kconfig` | Kconfig 配置菜单 |
| `drivers/usb_net/Makefile` | Makefile 编译规则 |
| `drivers/usb_net/BUILD.bazel` | Bazel 构建规则 |

### 2. 修改的现有文件

| 文件 | 修改内容 |
|------|----------|
| `drivers/Kconfig` | 添加 `source "$(COMMON_DRIVERS_DIR)/drivers/usb_net/Kconfig"` |
| `drivers/Makefile` | 添加 `obj-$(CONFIG_AMLOGIC_USB_NET) += usb_net/` |
| `arch/arm64/configs/amlogic_gki.fragment` | 添加 `CONFIG_AMLOGIC_USB_NET=y` 和 `CONFIG_AMLOGIC_USB_NET_QMI_WWAN_Q=m` |
| `modules.bzl` | 在 `AMLOGIC_COMMON_MODULES` 和 `AMLOGIC_UPGRADE_COMMON_MODULES` 中添加模块定义 |

## 命名空间修改

为避免与 GKI 内核中的原生驱动冲突，所有符号添加 `amlogic_` 前缀：

| 原始名称 | 修改后名称 |
|----------|-----------|
| `qmi_wwan_probe` | `amlogic_qmi_wwan_probe` |
| `qmi_wwan_disconnect` | `amlogic_qmi_wwan_disconnect` |
| `qmi_wwan_suspend` | `amlogic_qmi_wwan_suspend` |
| `qmi_wwan_resume` | `amlogic_qmi_wwan_resume` |
| `qmi_wwan_reset_resume` | `amlogic_qmi_wwan_reset_resume` |
| `qmi_wwan_driver_init` | `amlogic_qmi_wwan_driver_init` |
| `qmi_wwan_driver_exit` | `amlogic_qmi_wwan_driver_exit` |
| `qmi_wwan_state` | `amlogic_qmi_wwan_state` |
| `qmi_wwan_driver` | `amlogic_qmi_wwan_driver` |
| `qmi_wwan_sysfs_attrs` | `amlogic_qmi_wwan_sysfs_attrs` |
| `qmi_wwan_sysfs_attr_group` | `amlogic_qmi_wwan_sysfs_attr_group` |
| `qmap_qmi_wwan_probe` | `amlogic_qmap_qmi_wwan_probe` |
| `qmap_qmi_wwan_disconnect` | `amlogic_qmap_qmi_wwan_disconnect` |
| `driver_name` | `"amlogic_qmi_wwan_q"` |
| 模块名 | `amlogic-qmi-wwan-q.ko` |

## 编译配置

在 `amlogic_gki.fragment` 中添加：
```
CONFIG_AMLOGIC_USB_NET=y
CONFIG_AMLOGIC_USB_NET_QMI_WWAN_Q=m
```

## 依赖关系

- 依赖 `usbnet` 子系统（GKI 内核提供）
- 依赖 `cdc-wdm` 子系统（GKI 内核提供）
- 通常与 `amlogic-option.ko` 配合使用

## 使用说明

1. 编译模块：
   ```bash
   make modules
   # 或
   bazel build //common_drivers/drivers/usb_net:amlogic-qmi-wwan-q
   ```

2. 加载模块：
   ```bash
   insmod amlogic-qmi-wwan-q.ko
   ```

3. 验证加载：
   ```bash
   dmesg | grep qmi_wwan
   ls /sys/bus/usb/drivers/amlogic_qmi_wwan_q/
   ```

## 注意事项

- 确保 GKI 内核配置中启用了 `CONFIG_USB_NET_DRIVERS=y`
- 如果原生 `qmi_wwan` 驱动也启用了，确保两者使用不同的 USB ID 匹配表
- 与 `amlogic-option.ko` 配合使用时，确保 USB 设备的 interface 分配正确
