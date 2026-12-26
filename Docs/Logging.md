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
| `lograte [hz] [seconds]` | 按指定频率持续写 64 B 传感器记录并 flush，结束时打印各任务 CPU% |
| `cpu [ms]` | 采样 `ms` 窗口（默认 1000，最大 10000）内各任务 CPU 占用与总 CPU busy% |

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
- 当前构建（含 `cpu`/`lograte` 与 FreeRTOS run-time stats）：`text 91736 / data 41092 /
  bss 46568`；FreeRTOS heap 空闲 19248 B（含 log 任务栈）。

## 6.1 CPU 占用与 100 Hz 控制余量

### 测量方法

- FreeRTOS **run-time stats** 开启（`configGENERATE_RUN_TIME_STATS=1`、`configUSE_TRACE_FACILITY=1`），
  时基用 **DWT CYCCNT**（168 MHz，[BSP/Src/Board_Perf.c](../BSP/Src/Board_Perf.c)），
  不用额外定时器；`cpu` / `lograte` 命令用 `uxTaskGetSystemState` 前后快照做差值。
- `lograte 100 5`：shell 任务按 **100 Hz** 调 `Board_Log_WriteSensor`（64 B payload），
  持续 5 s 后 flush；统计窗口 5 s，包含生产者和 `log` 任务以及 SDIO/DMA 中断时间。
- 基线：`cpu 2000` 空载，`CPU busy = 0.1%`（IDLE 99.9%）。

### 实测结果（2026-12-26，1 GB 卡，4-bit 24 MHz DMA）

| 场景 | 记录数/5s | 数据量/5s | shell | log | IDLE | **CPU busy** |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 空载（`cpu 2000`） | 0 | 0 | 0.0% | 0.0% | 99.9% | **0.1%** |
| `lograte 100 5` | 500 | 38 KB | 0.1% | 0.2% | 99.5% | **0.5%** |
| `lograte 500 5` | 2500 | 228 KB | 0.7% | 1.1% | 98.0% | **2.0%** |

记录均为 64 B payload + 12 B 头 = 76 B；100 Hz 对应 7.6 KB/s，500 Hz 对应 38 KB/s。
500 Hz 场景无丢包（`accepted=2500 dropped=0`）；`lograte` 的 CPU 统计包含 shell 生产者，
真实传感器任务按同样 `Board_Log_WriteSensor` 调用时开销同量级。

### 与串口反馈对比

以 100 Hz、64 B/条为例：

- **串口 115200 8N1**：11,520 B/s 上限。64 B 数据帧占用 64×10/115200 ≈ **5.6 ms/条**
  （100 Hz 周期 10 ms），即 **约 56% 的串口带宽**；加上 12 B 记录头为 76 B → 6.6 ms/条、
  **约 66% 带宽**。若用 ASCII 十六进制（每字节 2 字符）则 128 B/条 → 11.1 ms，**超过 10 ms 周期**。
- **串口 DMA**（当前 `Board_Console_Write`）：CPU busy 本身不高，但发送任务每帧要等
  TX DMA 完成（约 5.6–6.6 ms），**阻塞任务**且占掉大半串口；**串口阻塞/轮询发送**则直接
  是约 56–66% 的 CPU 忙等。
- **DMA 日志**：100 Hz 总 CPU 仅 **0.5%**（log 任务 0.2%），不占串口、不阻塞传感器/控制任务；
  500 Hz 也仅 **2.0%**。

结论：DMA 日志在 100 Hz 下 CPU 占用约 **0.5%**，比串口阻塞发送（约 56%）低两个数量级；
即使和“串口 DMA”比，CPU busy 都低，但串口受带宽/阻塞限制，无法承载全量传感器数据。

### 对 100 Hz LQR / EKF 的影响

- 100 Hz 控制周期 10 ms；日志 0.5% CPU 平均约 50 µs/10 ms，剩余 99.5% 空闲。
- `log` 任务优先级 **1**（最低）；`shell` 3、`canrx` 2、`log` 1；后续把 LQR/EKF 任务放在
  优先级 **≥4**，日志无法抢占控制/EKF 任务。
- SDIO/DMA 中断优先级 5/6，单次中断很短；FatFs/`f_sync` 在低优先级 `log` 任务里执行，
  不占用控制任务栈、不持有控制所需锁。**控制任务中不要调用 `FlushWait`/`f_sync`**，
  只调用 `Board_Log_WriteSensor`（短拷贝，满则丢弃）或把数据交给独立低优先级任务。
- 建议：控制/EKF 用 `vTaskDelayUntil` 定 100 Hz；日志批量/`f_sync` 放在 `log` 任务；
  若控制周期抖动敏感，可用 `cpu` 实测接入后各任务占用并调整优先级。当前测量说明
  0.5% 的日志开销不会成为 100 Hz LQR/EKF 的瓶颈。

## 7. 已知限制 / 下一步

- **SDIO DMA 约束**：必须保持 `DMA_PFCTRL` + 4-beat 突发（见第 2 节）；若改回
  `DMA_NORMAL`，会重新出现收尾 4 word 缺失。`Board_Sd` 按 1 块（512 B）调用 DMA；多块 DMA
  模式未启用/未验证。
- **时间戳**是上电毫秒，不是日历时间；采集数据时可用会话/文件序号区分。
- **掉电**：每 16 KB / flush 才 `f_sync`，最后几 KB 可能丢；关键事件可主动 `log write`/flush。
- **文件清理**：当前不自动删除旧 `LOG*.BIN`；1 GB 卡写满后需手动删除或加淘汰策略。
- **CPU 占用**：已用 DWT run-time stats 实测（见 6.1）；`cpu`/`lograte` 保留作后续调优工具。
- **串口快速粘贴**：USART1 RX 为逐字节中断 + 256 B StreamBuffer，连续快速粘贴长命令可能丢字符；
  手动操作建议正常速度输入，或后续改 DMA/IDLE 接收。
