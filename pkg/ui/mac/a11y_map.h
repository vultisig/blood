// What macOS is told about one UiA11yNode: role and subrole, where its name goes, what its value
// is, what may be asked of it, and which rows of a list stand in for ones not built yet. Plain C
// and no Apple header, so that Linux tests can print the tree a Mac would show
// (pkg/ui/mac_a11y_tests.blood); a11y_mac.m only turns the answers into objects.
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../ui_host_abi.h"

typedef enum UiAxName {
    UI_AX_NAME_NONE,
    UI_AX_NAME_TITLE,  // AXTitle: what the control itself shows
    UI_AX_NAME_LABEL,  // AXDescription: said for it
    UI_AX_NAME_VALUE   // static text: the text is the value
} UiAxName;

typedef enum UiAxValue {
    UI_AX_VALUE_NONE,
    UI_AX_VALUE_TEXT,   // the node's value bytes
    UI_AX_VALUE_NAME,   // the node's label bytes, as static text has it
    UI_AX_VALUE_STATE,  // 0 off, 1 on, 2 mixed
    UI_AX_VALUE_RANGE,  // range_now, between AXMinValue and AXMaxValue
    UI_AX_VALUE_LEVEL   // a heading's level
} UiAxValue;

// The strings are the values of AppKit's NSAccessibility*Role constants; AXHeading and AXLink are
// what WebKit reports, AppKit having no constant for the first in every SDK we build with.
static inline const char *ui_ax_role(uint8_t role) {
    switch (role) {
        case UI_A11Y_ROLE_GRID:          return "AXGrid";
        case UI_A11Y_ROLE_SCROLL_VIEW:   return "AXScrollArea";
        case UI_A11Y_ROLE_LIST:          return "AXList";
        case UI_A11Y_ROLE_LIST_ITEM:     return "AXRow";
        case UI_A11Y_ROLE_HEADING:       return "AXHeading";
        case UI_A11Y_ROLE_LABEL:         return "AXStaticText";
        case UI_A11Y_ROLE_BUTTON:        return "AXButton";
        case UI_A11Y_ROLE_TEXT_FIELD:
        case UI_A11Y_ROLE_SECURE_FIELD:  return "AXTextField";
        case UI_A11Y_ROLE_SWITCH:
        case UI_A11Y_ROLE_CHECK_BOX:     return "AXCheckBox";
        case UI_A11Y_ROLE_RADIO_BUTTON:
        case UI_A11Y_ROLE_TAB:           return "AXRadioButton";
        case UI_A11Y_ROLE_IMAGE:         return "AXImage";
        case UI_A11Y_ROLE_LINK:          return "AXLink";
        case UI_A11Y_ROLE_TAB_LIST:      return "AXTabGroup";
        case UI_A11Y_ROLE_MENU:          return "AXMenu";
        case UI_A11Y_ROLE_MENU_ITEM:     return "AXMenuItem";
        case UI_A11Y_ROLE_SLIDER:        return "AXSlider";
        case UI_A11Y_ROLE_PROGRESS:      return "AXProgressIndicator";
        case UI_A11Y_ROLE_POP_UP_BUTTON: return "AXPopUpButton";
        default:                         return "AXGroup";
    }
}

static inline const char *ui_ax_subrole(uint8_t role) {
    switch (role) {
        case UI_A11Y_ROLE_LIST_ITEM:    return "AXTableRow";
        case UI_A11Y_ROLE_DIALOG:       return "AXDialog";
        case UI_A11Y_ROLE_SWITCH:       return "AXSwitch";
        case UI_A11Y_ROLE_TAB:          return "AXTabButton";
        case UI_A11Y_ROLE_SECURE_FIELD: return "AXSecureTextField";
        default:                        return NULL;
    }
}

static inline bool ui_ax_has_state(uint8_t role) {
    return role == UI_A11Y_ROLE_SWITCH || role == UI_A11Y_ROLE_CHECK_BOX
        || role == UI_A11Y_ROLE_RADIO_BUTTON || role == UI_A11Y_ROLE_TAB;
}

// Every role a press means something to. The rest refuse it, so that no reader offers it.
static inline bool ui_ax_can_press(uint8_t role) {
    return ui_ax_has_state(role) || role == UI_A11Y_ROLE_BUTTON || role == UI_A11Y_ROLE_LINK
        || role == UI_A11Y_ROLE_MENU_ITEM || role == UI_A11Y_ROLE_POP_UP_BUTTON
        || role == UI_A11Y_ROLE_LIST_ITEM;
}

static inline bool ui_ax_has_range(const UiA11yNode *n) {
    return n->range_max > n->range_min;
}

static inline UiAxName ui_ax_name(uint8_t role, bool has_label, bool has_value) {
    if (!has_label) return UI_AX_NAME_NONE;
    if (role == UI_A11Y_ROLE_LABEL) return has_value ? UI_AX_NAME_LABEL : UI_AX_NAME_VALUE;
    if (role == UI_A11Y_ROLE_HEADING || (ui_ax_can_press(role) && role != UI_A11Y_ROLE_LIST_ITEM)) return UI_AX_NAME_TITLE;
    return UI_AX_NAME_LABEL;
}

// `same` says that the value bytes repeat the label's, which are then said once.
static inline UiAxValue ui_ax_value(const UiA11yNode *n, bool has_label, bool has_value, bool same) {
    uint8_t role = n->role;
    if (role == UI_A11Y_ROLE_SECURE_FIELD) return UI_AX_VALUE_NONE;
    if (ui_ax_has_state(role)) return UI_AX_VALUE_STATE;
    if (ui_ax_has_range(n)) return UI_AX_VALUE_RANGE;
    if (role == UI_A11Y_ROLE_HEADING) return n->level > 0u ? UI_AX_VALUE_LEVEL : UI_AX_VALUE_NONE;
    if (role == UI_A11Y_ROLE_LABEL && (same || !has_value)) return has_label ? UI_AX_VALUE_NAME : UI_AX_VALUE_NONE;
    if ((n->flags & UI_A11Y_FLAG_CHECKED) != 0u && (same || !has_value)) return UI_AX_VALUE_STATE;
    return has_value && !same ? UI_AX_VALUE_TEXT : UI_AX_VALUE_NONE;
}

static inline int ui_ax_state(const UiA11yNode *n, bool mixed) {
    // One of several is on by either word.
    uint8_t on = n->role == UI_A11Y_ROLE_TAB ? UI_A11Y_FLAG_SELECTED : UI_A11Y_FLAG_CHECKED;
    if (n->role == UI_A11Y_ROLE_RADIO_BUTTON) on = UI_A11Y_FLAG_SELECTED | UI_A11Y_FLAG_CHECKED;
    if ((n->flags & on) != 0u) return 1;
    return mixed ? 2 : 0;
}

// A box that only lays things out: nobody should have to step into it. Its children count as its
// parent's.
static inline bool ui_ax_is_layout(const UiA11yNode *n) {
    return ui_ax_role(n->role)[2] == 'G' && n->role != UI_A11Y_ROLE_GRID && n->role != UI_A11Y_ROLE_DIALOG
        && n->role != UI_A11Y_ROLE_EMBED && n->label_len == 0u && n->value_len == 0u && n->help_len == 0u && n->tag_len == 0u
        && n->actions == 0u && !ui_ax_has_range(n);
}

// Plain text and pictures inside a named control are in its name already, and are not read again
// as elements of their own.
static inline bool ui_ax_hides(uint8_t owner, bool owner_named, uint8_t child) {
    return owner_named && ui_ax_can_press(owner) && (child == UI_A11Y_ROLE_LABEL || child == UI_A11Y_ROLE_IMAGE);
}

// Whether node `i` of a whole tree is an element to a reader.
static inline bool ui_ax_is_shown(const UiA11yNode *nodes, uint64_t count, uint64_t i) {
    if (ui_ax_is_layout(&nodes[i])) return false;
    uint64_t up = nodes[i].parent;
    for (uint64_t step = 0u; up != 0u && step < count; step++) {
        const UiA11yNode *p = NULL;
        for (uint64_t k = 0u; k < count && !p; k++) if (nodes[k].id == up) p = &nodes[k];
        if (!p) return true;
        if (!ui_ax_is_layout(p)) return !ui_ax_hides(p->role, p->label_len > 0u, nodes[i].role);
        up = p->parent;
    }
    return true;
}

// ---- the caret ----

// The action that puts a caret, or a selection's end, at a place of a text of `units`.
static inline uint32_t ui_ax_place_event(uint32_t action, uint64_t place, uint64_t units) {
    if (place > units) place = units;
    if (place > UI_A11Y_ACT_ROW_MAX) place = UI_A11Y_ACT_ROW_MAX;
    return action | ((uint32_t)place << UI_A11Y_ACT_ROW_SHIFT);
}

// ---- rows that are not built ----

// Above this many rows only the built ones and their neighbours are listed.
#define UI_AX_ROWS_MAX 20000u

// The rows a list says it has, as positions from 1: every one, or for a very long list the built
// ones `first..last` with one more on each side.
static inline void ui_ax_row_span(uint32_t count, uint32_t first, uint32_t last, uint32_t *from, uint32_t *to) {
    *from = 1u;
    *to = count;
    if (count <= UI_AX_ROWS_MAX || first == 0u || last < first) return;
    *from = first > 1u ? first - 1u : 1u;
    *to = last < count ? last + 1u : count;
}

// Where an unbuilt row would be, counted in rows of the built one's height from the built one.
static inline float ui_ax_row_y(uint32_t pos, uint32_t built, float built_y, float row_h) {
    float h = isfinite(row_h) && row_h > 0.0f ? row_h : 0.0f;
    return built_y + ((float)pos - (float)built) * h;
}

// `mods` of the event that asks for the row at `pos`; 0 for one that cannot be asked for.
static inline uint32_t ui_ax_row_event(uint32_t pos) {
    if (pos == 0u || pos - 1u > UI_A11Y_ACT_ROW_MAX) return 0u;
    return UI_A11Y_ACT_REVEAL_ROW | ((pos - 1u) << UI_A11Y_ACT_ROW_SHIFT);
}

// ---- the tree as text ----

static inline bool ui_ax_slice(const uint8_t *t, uint64_t total, uint32_t at, uint32_t len, const uint8_t **out) {
    if (!t || len == 0u || (uint64_t)at > total || (uint64_t)len > total - at) return false;
    *out = t + at;
    return true;
}

static inline void ui_ax_put(FILE *f, const char *key, const uint8_t *s, uint32_t len) {
    fprintf(f, " %s=\"", key);
    for (uint32_t i = 0u; i < len; i++) fputc(s[i] == '\n' ? ' ' : s[i], f);
    fputc('"', f);
}

// One line for one node, in the words of the macOS accessibility interface. The scripted check on
// a Mac prints the same line from what the system reports, so the two can be compared.
static inline void ui_ax_print(FILE *f, const UiA11yNode *n, const uint8_t *text, uint64_t text_len) {
    const uint8_t *label = NULL, *value = NULL, *help = NULL;
    bool has_label = ui_ax_slice(text, text_len, n->label_at, n->label_len, &label);
    bool has_value = ui_ax_slice(text, text_len, n->value_at, n->value_len, &value);
    bool has_help = ui_ax_slice(text, text_len, n->help_at, n->help_len, &help);
    bool same = has_label && has_value && n->label_len == n->value_len && memcmp(label, value, n->label_len) == 0;
    bool mixed = has_value && n->value_len == 5u && memcmp(value, "mixed", 5u) == 0;
    const char *sub = ui_ax_subrole(n->role);
    fprintf(f, "%s", ui_ax_role(n->role));
    if (sub) fprintf(f, "/%s", sub);
    switch (ui_ax_name(n->role, has_label, has_value && !same)) {
        case UI_AX_NAME_TITLE: ui_ax_put(f, "title", label, n->label_len); break;
        case UI_AX_NAME_LABEL: ui_ax_put(f, "label", label, n->label_len); break;
        default: break;
    }
    switch (ui_ax_value(n, has_label, has_value, same)) {
        case UI_AX_VALUE_TEXT:  ui_ax_put(f, "value", value, n->value_len); break;
        case UI_AX_VALUE_NAME:  ui_ax_put(f, "value", label, n->label_len); break;
        case UI_AX_VALUE_STATE: fprintf(f, " value=%d", ui_ax_state(n, mixed)); break;
        case UI_AX_VALUE_RANGE: fprintf(f, " value=%g min=%g max=%g", (double)n->range_now, (double)n->range_min, (double)n->range_max); break;
        case UI_AX_VALUE_LEVEL: fprintf(f, " value=%u", n->level); break;
        default: break;
    }
    if (has_help) ui_ax_put(f, "help", help, n->help_len);
    const uint8_t *tag = NULL;
    if (ui_ax_slice(text, text_len, n->tag_at, n->tag_len, &tag)) ui_ax_put(f, "id", tag, n->tag_len);
    if (n->set_size > 0u) fprintf(f, " index=%u", n->pos_in_set > 0u ? n->pos_in_set - 1u : 0u);
    if ((n->flags & UI_A11Y_FLAG_SELECTED) != 0u) fprintf(f, " selected");
    if ((n->flags & UI_A11Y_FLAG_EXPANDED) != 0u) fprintf(f, " expanded");
    if ((n->flags & UI_A11Y_FLAG_DISABLED) != 0u) fprintf(f, " disabled");
    else {
        if (ui_ax_can_press(n->role)) fprintf(f, " AXPress");
        if ((n->actions & UI_A11Y_CAN_INCREMENT) != 0u) fprintf(f, " AXIncrement");
        if ((n->actions & UI_A11Y_CAN_DECREMENT) != 0u) fprintf(f, " AXDecrement");
        if ((n->actions & UI_A11Y_CAN_SHOW_MENU) != 0u) fprintf(f, " AXShowMenu");
    }
    fputc('\n', f);
}
