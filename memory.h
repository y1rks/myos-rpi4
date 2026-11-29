#ifndef MEMORY_H
#define MEMORY_H

#include <stdint.h>

#define PAGE_SIZE 4096u
#define PAGE_COUNT 64u

void memory_init(void);
void *page_alloc(void);
int page_free(void *page);
uint32_t memory_total_pages(void);
uint32_t memory_used_pages(void);
uint32_t memory_free_pages(void);
int memory_self_test(void);

#endif
