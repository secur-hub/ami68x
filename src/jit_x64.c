/* x86-64 back end: placeholder until the code generator is written. */
#include "cpu.h"

void jit_init(void) {}
void *jit_compile(block_t *b) { (void)b; return NULL; }
void jit_stats(void) {}
