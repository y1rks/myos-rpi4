#include "hid_keyboard.h"

static void add_field(struct hid_keyboard *keyboard, unsigned offset, unsigned usage,
                      unsigned count, unsigned width, unsigned variable) {
    struct hid_field *field = &keyboard->fields[keyboard->count++];
    field->offset = (uint16_t)offset;
    field->first_usage = (uint16_t)usage;
    field->count = (uint16_t)count;
    field->width = (uint8_t)width;
    field->variable = (uint8_t)variable;
}

void hid_keyboard_boot(struct hid_keyboard *keyboard) {
    keyboard->count = 0;
    keyboard->report_id = 0;
    add_field(keyboard, 0, 224, 8, 1, 1);
    add_field(keyboard, 16, 0, 6, 8, 0);
}

int hid_keyboard_parse(struct hid_keyboard *keyboard,
                       const volatile uint8_t *descriptor, unsigned length) {
    uint16_t offsets[256];
    for (unsigned i = 0; i < 256; i++) offsets[i] = 0;
    keyboard->count = 0;
    keyboard->report_id = 0;
    unsigned page = 0, width = 0, count = 0, id = 0;
    unsigned usage = 0, usage_min = 0, usage_count = 0;
    unsigned depth = 0, keyboard_depth = 0;
    int has_keys = 0;
    for (unsigned pos = 0; pos < length;) {
        unsigned prefix = descriptor[pos++];
        if (prefix == 0xfe) return 0; /* Long items are outside this layout subset. */
        unsigned size = prefix & 3u;
        if (size == 3) size = 4;
        if (size > length - pos) return 0;
        uint32_t value = 0;
        for (unsigned i = 0; i < size; i++) value |= (uint32_t)descriptor[pos++] << (8 * i);
        switch (prefix & 0xfcu) {
        case 0x04: page = value; break;
        case 0x74: width = value; break;
        case 0x84:
            if (value == 0 || value > 255) return 0;
            id = value;
            break;
        case 0x94: count = value; break;
        case 0xa4: case 0xb4: return 0; /* Global Push and Pop need a state stack. */
        case 0x08:
            if (++usage_count == 1) usage = value;
            break;
        case 0x18: usage_min = value; break;
        case 0xa0:
            depth++;
            if (!keyboard_depth && page == 1 && usage == 6 && value == 1) keyboard_depth = depth;
            break;
        case 0xc0:
            if (!depth) return 0;
            if (depth-- == keyboard_depth) keyboard_depth = 0;
            break;
        case 0x80: {
            if (width > 32 || count > 512 || width * count > 512u - offsets[id]) return 0;
            unsigned variable = (value >> 1) & 1u;
            unsigned first = usage_min ? usage_min : usage;
            if (keyboard_depth && page == 7 && !(value & 1u) && width && count &&
                width <= 8 && first < 256 && (!variable || usage_count <= 1) &&
                (!keyboard->count || keyboard->report_id == id)) {
                if (keyboard->count == HID_MAX_FIELDS) return 0;
                keyboard->report_id = id;
                add_field(keyboard, offsets[id], first, count, width, variable);
                if (!variable || first < 224) has_keys = 1;
            }
            offsets[id] += (uint16_t)(width * count);
            break;
        }
        default: break;
        }
        if ((prefix & 0x0cu) == 0) usage = usage_min = usage_count = 0;
    }
    return depth == 0 && has_keys;
}

int hid_keyboard_decode(const struct hid_keyboard *keyboard,
                         const volatile uint8_t *report, unsigned length,
                         uint8_t keys[HID_KEY_BYTES]) {
    if (keyboard->report_id) {
        if (!length || report[0] != keyboard->report_id) return 0;
        report++;
        length--;
    }
    for (unsigned i = 0; i < HID_KEY_BYTES; i++) keys[i] = 0;
    for (unsigned n = 0; n < keyboard->count; n++) {
        const struct hid_field *field = &keyboard->fields[n];
        unsigned bit = field->offset;
        if (bit + field->count * field->width > length * 8) return 0;
        for (unsigned i = 0; i < field->count; i++) {
            unsigned value = 0;
            for (unsigned b = 0; b < field->width; b++, bit++) {
                value |= ((report[bit / 8] >> (bit % 8)) & 1u) << b;
            }
            if (field->variable && !value) continue;
            unsigned key = field->variable ? field->first_usage + i : value;
            if (key >= 1 && key <= 3) return 0; /* Rollover or device error. */
            if (key && key < 256) keys[key / 8] |= 1u << (key % 8);
        }
    }
    return 1;
}
