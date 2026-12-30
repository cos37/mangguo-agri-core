/* Test-only console + LetterShell capture for the host harness. */
#ifndef STUB_CONSOLE_H
#define STUB_CONSOLE_H

#include <stddef.h>

void StubConsole_Init(void);
void StubConsole_Reset(const char *input);
void StubConsole_SetInput(const char *input);
void StubConsole_ClearOutput(void);
const char *StubConsole_Output(void);
size_t StubConsole_OutputLen(void);

#endif /* STUB_CONSOLE_H */
