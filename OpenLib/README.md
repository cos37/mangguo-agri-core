# 工程内第三方库

本目录是 Mangguo 工程自带的第三方库副本，构建不依赖工程外的 `D:\micor_process_prj\OpenLib`。
CubeMX/Makefile 通过 `Makefile.extra` 中的 `OPENLIB_DIR := OpenLib` 引用本目录。

| 目录 | 版本 / 来源 | 复制内容 | 备注 |
| --- | --- | --- | --- |
| `FatFs/` | STMicroelectronics/stm32-mw-fatfs（FatFs R0.16） | 完整仓库（去掉 `.git`） | 未改源码；配置在 `BSP/Inc/ffconf.h` |
| `lvgl-release-v8.3/` | LVGL 8.3.11 | `src/`、`lvgl.h`、`lv_conf_template.h`、`LICENCE.txt`、`README.md` | 未复制 demos/examples/tests/docs/scripts；配置在 `BSP/Inc/lv_conf.h` |
| `letter-shell/` | Letter (nevermindzzt) | 完整仓库（去掉 `.git`） | `src/shell_ext.h` 补了 `#include <stddef.h>` |
| `FreeRTOS/` | FreeRTOS Kernel V11.1.0 | `include/`、`src/`（原 FreeRTOS-LTS 内核子集），`LICENSE.md` | 工程配置在 `BSP/Inc/FreeRTOSConfig.h`，heap 在 `BSP/Src/FreeRTOS_Heap.c` |

FreeRTOS 内核已从 `BSP/rtos` 移到本目录；BSP 下现在只保留 `Inc/`、`Src/` 和说明文件。

用户外设驱动库（Emm42、HWT101）不放在这里，而是按工程要求放在 `Drivers/Emm42` 和
`Drivers/HWT101`；共享源位于项目外的 `OpenLib\驱动`。

升级库时请把新版本复制到对应目录，并重新执行一次完整构建；不要改回 `../../../OpenLib` 相对路径。
FatFs 源码链接：<https://github.com/STMicroelectronics/stm32-mw-fatfs>。
