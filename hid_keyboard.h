#ifndef HID_KEYBOARD_H
#define HID_KEYBOARD_H

#include <stdint.h>

enum { HID_KEY_BYTES = 32, HID_MAX_FIELDS = 12 };

struct hid_field {
    uint16_t offset;
    uint16_t first_usage;
    uint16_t count;
    uint8_t width;
    uint8_t variable;
};

struct hid_keyboard {
    struct hid_field fields[HID_MAX_FIELDS];
    unsigned count;
    unsigned report_id;
};

void hid_keyboard_boot(struct hid_keyboard *keyboard);
int hid_keyboard_parse(struct hid_keyboard *keyboard,
                       const volatile uint8_t *descriptor, unsigned length);
int hid_keyboard_decode(const struct hid_keyboard *keyboard,
                         const volatile uint8_t *report, unsigned length,
                         uint8_t keys[HID_KEY_BYTES]);

#endif
