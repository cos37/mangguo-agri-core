# 日志子系统（FatFs + SRAM 环形缓冲）

## 1. 设计目标

- 传感器高频写入不直接碰 SD：生产者只向 SRAM 环形缓冲写二进制记录（短临界区）。
- 低优先级 `log` 任务在空闲/固定周期把缓冲批量写入 FatFs，避免逐条小文件写。
- 支持人工日志（`log write`）和任意二进制传感器记录（`Board_Log_WriteSensor`）。
- 1 GB microSD 可按 4 MB 分段保存大量数据；支持从 SD 回读解析（`log dump` / `Board_Log_ReadFile`）。

## 2. 结构

```text
sensor task / shell
      │ Board_Log_WriteSensor / Board_Log_WriteText
      ▼
32 KB SRAM ring (s_ring)  ──  mutex 保护入队/出队
      │
      ▼
log task (prio 1, stack 2048 words)
      │ 4 KB 批量 (s_io)
      ▼
FatFs f_write → 0:/LOG0001.BIN、LOG0002.BIN …（每 4 MB 自动换文件）
```

| 参数 | 值 | 说明 |
| --- | --- | --- |
| 环形缓冲 | 32768 B | `BSP/Src/Board_Log.c`，主 SRAM，静态分配 |
| 批量写 | 4096 B | 凑满一批或 100 ms 空闲/显式 flush 时落盘 |
| 文件分段 | 4 MB | 到上限关闭并自动开下一个 `LOGxxxx.BIN` |
| 同步 | 每 16 KB / flush | `f_sync`，降低掉电丢数据风险 |
| 最大单条 payload | 2048 B | 更大的数据由调用方分片 |
| 任务栈 | 2048 words | FreeRTOS heap 中分配；初始化后 heap 剩余约 19 KB |

**当前 SD 传输方式**：SDIO 4-bit、24 MHz、**中断/FIFO 模式**（`HAL_SD_ReadBlocks_IT` /
`HAL_SD_WriteBlocks_IT`）。这样日志任务调用 FatFs 时不会阻塞生产者；SDIO 每次 FIFO 中断搬
32 B，批量 4 KB 写入。SDIO DMA（DMA2 Stream3/6）在硬件上能启动并搬完 124/128 个 word，
但收尾总是剩 4 个 word（NDTR=4）然后超时；轮询和中断模式都正常。DMA 通道、时钟和优先级
已配置好，等这个问题解决后只需把 `Board_Sd` 的 `StartRead/StartWrite` 换回
`HAL_SD_*_DMA`，日志模块不需要改。**当前不声称日志使用 DMA。**

## 3. 记录格式

每条记录由 12 字节小端头 + payload 组成，payload 长度由 `length` 给出：

| 偏移 | 类型 | 字段 | 说明 |
| --- | --- | --- | --- |
| 0 | u16 | magic | `0x4C47`（'LG'） |
| 2 | u8 | version | `1` |
| 3 | u8 | type | 1=manual，2=sensor，3=event |
| 4 | u32 | timestamp_ms | `HAL_GetTick()` 上电毫秒（无 RTC） |
| 8 | u16 | length | payload 字节数 |
| 10 | u16 | flags | 传感器记录放 sensor_id；manual 为 0 |

文件只存记录流，不额外存文件头，因此 `log dump` 逐条校验 magic/version 即可读出。

## 4. API

头文件：[BSP/Inc/Board_Log.h](../BSP/Inc/Board_Log.h)

```c
void Board_Log_Init(void);                 // App_Init() 调用一次，创建 log 任务
uint8_t Board_Log_Write(uint16_t type, uint16_t flags,
                        const void *payload, uint16_t len);
uint8_t Board_Log_WriteText(const char *text);
uint8_t Board_Log_WriteSensor(uint16_t sensor_id,
                              const void *payload, uint16_t len);
void Board_Log_RequestFlush(void);
uint8_t Board_Log_FlushWait(uint32_t timeout_ms);
void Board_Log_GetStatus(Board_Log_Status_t *status);
const char *Board_Log_GetCurrentPath(void);
FRESULT Board_Log_ReadFile(const char *path, uint32_t offset,
                           void *buf, uint32_t len, uint32_t *read_count);
```

后续传感器任务接入示例（在自己任务中调用，不要放 ISR）：

```c
typedef struct { uint32_t tick; int16_t ax, ay, az, gx, gy, gz; } ImuSample_t;
ImuSample_t s;
s.tick = HAL_GetTick();
/* ... 填 s ... */
if (!Board_Log_WriteSensor(0x10U, &s, sizeof(s))) {
    /* 环形缓冲满：记录被丢弃，状态里的 dropped_bytes 增加 */
}
```

`Board_Log_Write*` 在任务上下文调用；环形缓冲满时**丢弃新记录并返回 0**（不阻塞传感器任务），
`dropped_bytes` 累加。手动 `log write` 会调用 `FlushWait(2000)` 立即落盘。

## 5. Shell 命令

| 命令 | 作用 |
| --- | --- |
| `log` / `log info` | 查看挂载、当前文件、文件大小、缓冲/已写/丢弃字节、记录数 |
| `log write <text...>` | 写一条 manual 文本日志并 flush |
| `log flush` | 强制把所有缓冲写入 SD 并 sync |
| `log ls` | 列出根目录的 `LOGxxxx.BIN` 及大小 |
| `log dump [file] [max]` | 回读并解析记录（默认当前文件，最多 32 条）；manual 显示文本，sensor 显示前 32 B 十六进制 |
| `log bench [count]` | 生成 count 条 64 B 传感器记录（sensor_id=0x1234），用于吞吐/丢包验证 |

示例：

```text
letter:/$ log write hello mangguo
log write: queued=yes flushed=yes
log: mount=yes file=0:/LOG0001.BIN size=17 buffered=0 written=17 dropped=0 records=1 flush=idle

letter:/$ log dump
log dump: 0:/LOG0001.BIN
#0 t=5734ms type=manual id=0x0000 len=5: test1
log dump: 1 record(s) shown
```

## 6. 上板验证（2026-12-25，1 GB microSD）

- SD 卡：`sdinfo` → `CD=yes init=yes type=SDSC blocks=1966080 size=512`，容量约 960 MB；
  `sdmount` → `f_mount(0:)=0 (OK)`；`sdtest` → `PASS (res=0 written=45 read=45)`。
- 首次加入 1 GB 卡时 `sdmount` 失败。排查发现：轮询读扇区正常；SDIO DMA 在 4-bit/24MHz
  与 1-bit/8MHz 下都在 NDTR=4 处超时；改用中断/FIFO 模式后 4-bit/24MHz 正常挂载和读写。
  同时修正了 `MX_DMA_Init()` 早于 `MX_SDIO_SD_Init()` 的初始化顺序，并在
  `HAL_SD_MspInit` 里先开 DMA2 时钟（否则 DMA 流寄存器写入被忽略）。
- 手动日志：`log write test1` → `LOG0001.BIN` 17 B；`log dump` 解析正确。
- 传感器批量：`log bench 1000` → `accepted=985`、`dropped=1140 B`（约 15 条）、
  `LOG0002.BIN` 74860 B；说明 32 KB 环形缓冲能吸收突发，4 kHz 级别的持续写入会丢少量记录
  （正常传感器 50–500 Hz 级别余量充足）。
- 当前构建：`text 89236 / data 41092 / bss 45680`；FreeRTOS heap 空闲 19360 B（含 log 任务栈）。

## 7. 已知限制 / 下一步

- **SDIO DMA 未用于日志**：见第 2 节。若必须用 DMA，需要继续定位 SDIO FIFO 最后 4 word
  未搬完的问题；日志模块对此无耦合。
- **时间戳**是上电毫秒，不是日历时间；采集数据时可用会话/文件序号区分。
- **掉电**：每 16 KB / flush 才 `f_sync`，最后几 KB 可能丢；关键事件可主动 `log write`/flush。
- **文件清理**：当前不自动删除旧 `LOG*.BIN`；1 GB 卡写满后需手动删除或加淘汰策略。
- **CPU 占用**：尚未用 DWT 定量测；IT 模式 + 4 KB 批量，后续按阶段 1 要求补测。
- **串口快速粘贴**：USART1 RX 为逐字节中断 + 256 B StreamBuffer，连续快速粘贴长命令可能丢字符；
  手动操作建议正常速度输入，或后续改 DMA/IDLE 接收。
