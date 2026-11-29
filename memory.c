#include <stdint.h>
#include "memory.h"

// A small, 4 KiB-aligned pool reserved INSIDE the kernel image's .bss.
// This keeps our first allocator from overwriting firmware, device tree,
// the kernel, or other reserved RAM regions.
static uint8_t page_pool[PAGE_SIZE * PAGE_COUNT]
    __attribute__((aligned(PAGE_SIZE)));
static uint8_t page_used[PAGE_COUNT];
static uint32_t used_count;

void memory_init(void) {
    for (uint32_t i = 0; i < PAGE_COUNT; i++) {
        page_used[i] = 0;
    }
    used_count = 0;
}

void *page_alloc(void) {
    for (uint32_t i = 0; i < PAGE_COUNT; i++) {
        if (!page_used[i]) {
            page_used[i] = 1;
            used_count++;
            return &page_pool[i * PAGE_SIZE];
        }
    }
    return 0;  // pool exhausted
}

// Returns 1 if the page was released, 0 for an invalid or double free.
int page_free(void *page) {
    if (page == 0) return 0;

    uintptr_t base = (uintptr_t)&page_pool[0];
    uintptr_t addr = (uintptr_t)page;
    if (addr < base || addr >= base + sizeof(page_pool)) return 0;

    uintptr_t offset = addr - base;
    if (offset % PAGE_SIZE != 0) return 0;

    uint32_t index = (uint32_t)(offset / PAGE_SIZE);
    if (!page_used[index]) return 0;

    page_used[index] = 0;
    used_count--;
    return 1;
}

uint32_t memory_total_pages(void) { return PAGE_COUNT; }
uint32_t memory_used_pages(void) { return used_count; }
uint32_t memory_free_pages(void) { return PAGE_COUNT - used_count; }

int memory_self_test(void) {
    uint32_t before = used_count;
    uint8_t *a = (uint8_t *)page_alloc();
    uint8_t *b = (uint8_t *)page_alloc();
    int ok = (a != 0 && b != 0 && a != b);

    if (ok) {
        if (((uintptr_t)a % PAGE_SIZE) != 0 ||
            ((uintptr_t)b % PAGE_SIZE) != 0) ok = 0;
    }

    if (ok) {
        volatile uint8_t *va = (volatile uint8_t *)a;
        volatile uint8_t *vb = (volatile uint8_t *)b;
        for (uint32_t i = 0; i < PAGE_SIZE; i++) {
            va[i] = (uint8_t)(i ^ 0x5Au);
            vb[i] = (uint8_t)(i ^ 0xA5u);
        }
        for (uint32_t i = 0; i < PAGE_SIZE; i++) {
            if (va[i] != (uint8_t)(i ^ 0x5Au) ||
                vb[i] != (uint8_t)(i ^ 0xA5u)) {
                ok = 0;
                break;
            }
        }
    }

    if (a) {
        if (!page_free(a)) ok = 0;
        // Reject a double-free.
        if (page_free(a)) ok = 0;
    }
    if (b && !page_free(b)) ok = 0;

    // The allocator should reuse the lowest-index free page.
    if (a) {
        void *again = page_alloc();
        if (again != a) ok = 0;
        if (again && !page_free(again)) ok = 0;
    }

    if (used_count != before) ok = 0;
    return ok;
}
