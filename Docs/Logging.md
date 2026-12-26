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

**当前 SD 传输方式**：SDIO 4-bit、24 MHz、**纯 DMA**（DMA2 Stream3 RX / Stream6 TX，
`HAL_SD_ReadBlocks_DMA` / `WriteBlocks_DMA`），512 B 块级乒乓。日志任务调用 FatFs 时
DMA 搬运，不阻塞生产者；日志只负责 32 KB 环形缓冲和 4 KB 批量。

> **DMA 收尾 4 word 的根因与修复**：RM0090 31.3.2「SDIO/DMA interface」要求 SDIO DMA 把
> **SDIO 设为流控制器（`DMA_SxCR.PFCTRL=1`）** 并使用 **4-beat 突发**；ST HAL 的
> `HAL_SD_*_DMA` 默认用 DMA 做流控制器（`PFCTRL=0`），在本板上每块收尾会剩 4 个 word：
> 读时 FIFO 里还留 16 B（NDTR=4，`RXDAVL` 置位），写时卡等最后 16 B、数据超时
> （NDTR=4、DCOUNT=16）。修复方法是在 `Core/Src/sdio.c` 的 SDIO RX/TX DMA 初始化中设置
> `Mode = DMA_PFCTRL`、`FIFOMode = ENABLE`、`MemBurst/PeriphBurst = INCR4`，并让 SDIO
> 工作在 4-bit/24 MHz。这样读/写都完整收尾，不需要 CPU 补读/补写尾字，日志也就真正走 DMA。
> 注意：`HAL_SD_ReadBlocks_DMA` 只按 1 块调用（`Board_Sd` 始终一次 512 B），FatFs 的多扇区
> 访问由 `disk_read/disk_write` 逐块循环；SDIO 多块 DMA 模式未启用/未验证。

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

## 6. 上板验证（2026-12-26，1 GB microSD）

- SD 卡：`sdinfo` → `CD=yes init=yes type=SDSC blocks=1966080 size=512`，容量约 960 MB；
  `sdmount` → `f_mount(0:)=0 (OK)`；`sdtest` → `PASS (res=0 written=38 read=38)`。
- DMA 排查与修复：最初 `sdmount` 失败，轮询/IT 模式可读；用临时 `sddma` 诊断（已移除）读到 DMA 启动后
  NDTR=128，但收尾 NDTR=4，SDIO FIFO 中残留 4 个词（`RXDAVL=1`，读 FIFO 得到块尾 16 B）；
  写方向同样 NDTR=4、DCOUNT=16、卡等 16 B。对照 RM0090 31.3.2 后改为 **PFCTRL=1（SDIO 流控制器）
  + 4-beat 突发 + FIFO full**，4-bit/24 MHz 下读写与 FatFs 全部通过；同时保留
  `MX_DMA_Init()` 早于 `MX_SDIO_SD_Init()`、`HAL_SD_MspInit` 先开 DMA2 时钟、DMA 中断优先级
  高于 SDIO 的修正。
- 手动日志（DMA）：`log write dma test` → `LOG0003.BIN` 20 B；`log dump` 解析正确。
- 传感器批量（DMA）：`log bench 300` → `accepted=300`、`dropped=0`，`LOG0003.BIN` 22820 B；
  `log bench 1000` → `accepted=927`、`dropped=5548 B`（约 73 条，4 kHz 突发下环满），
  `LOG0003.BIN` 93272 B。正常 50–500 Hz 传感器速率余量充足。
- 当前构建（去掉临时 `sddma` 诊断后）：`text 89692 / data 41092 / bss 45680`；
  FreeRTOS heap 空闲 19360 B（含 log 任务栈）。

## 7. 已知限制 / 下一步

- **SDIO DMA 约束**：必须保持 `DMA_PFCTRL` + 4-beat 突发（见第 2 节）；若改回
  `DMA_NORMAL`，会重新出现收尾 4 word 缺失。`Board_Sd` 按 1 块（512 B）调用 DMA；多块 DMA
  模式未启用/未验证。
- **时间戳**是上电毫秒，不是日历时间；采集数据时可用会话/文件序号区分。
- **掉电**：每 16 KB / flush 才 `f_sync`，最后几 KB 可能丢；关键事件可主动 `log write`/flush。
- **文件清理**：当前不自动删除旧 `LOG*.BIN`；1 GB 卡写满后需手动删除或加淘汰策略。
- **CPU 占用**：尚未用 DWT 定量测；IT 模式 + 4 KB 批量，后续按阶段 1 要求补测。
- **串口快速粘贴**：USART1 RX 为逐字节中断 + 256 B StreamBuffer，连续快速粘贴长命令可能丢字符；
  手动操作建议正常速度输入，或后续改 DMA/IDLE 接收。
