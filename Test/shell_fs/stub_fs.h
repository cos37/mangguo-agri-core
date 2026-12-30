/* Test-only controls for the in-memory FatFs stub. */
#ifndef STUB_FS_H
#define STUB_FS_H

#include <stdint.h>
#include "ff.h"

void StubFs_Reset(void);
void StubFs_SetMounted(int mounted);
void StubFs_SetReady(int ready);
void StubFs_SetCapacity(uint32_t bytes);
int StubFs_IsMounted(void);
int StubFs_IsReady(void);

/* One-shot failure injection: the first `skip` matching calls pass, the next
 * one returns `res` and then the injection disarms. skip=0 fails immediately. */
void StubFs_FailOpen(FRESULT res, int skip);
void StubFs_FailRead(FRESULT res, int skip);
void StubFs_FailWrite(FRESULT res, int skip);
void StubFs_FailSync(FRESULT res, int skip);
void StubFs_FailClose(FRESULT res, int skip);
void StubFs_FailStat(FRESULT res, int skip);
void StubFs_FailMkdir(FRESULT res, int skip);
void StubFs_FailGetCwd(FRESULT res, int skip);

/* Direct filesystem setup / assertions (paths may be "0:/x", "/x" or relative). */
int StubFs_SetCwd(const char *path);
int StubFs_AddDir(const char *path);
int StubFs_PutFile(const char *path, const void *data, uint32_t len);
int StubFs_ReadAll(const char *path, void *out, uint32_t out_size, uint32_t *len);
int StubFs_Exists(const char *path);
int StubFs_IsDir(const char *path);
uint32_t StubFs_Size(const char *path);

#endif /* STUB_FS_H */
