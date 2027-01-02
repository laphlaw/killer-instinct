/* Command recognition and the permission tables, declared in commands.h. */

#include "core/combat/commands.h"
#include <stddef.h>

enum { ARCADE_EYEDOL = 11 };

typedef struct {
    uint32_t address;
    unsigned offset, length;
} CmdProgram;

typedef struct {
    unsigned mask, release, hold, first, count;
} CmdGroup;

typedef struct {
    unsigned first, count;
} CmdTable;

#include "build/generated/command_data.h"

bool ki_commands_read_permission_byte(uint32_t address, uint8_t *value) {
    if (!value) {
        return false;
    }
    for (unsigned i = 0; i < sizeof(cmd_permission_segments) / sizeof(*cmd_permission_segments);
         ++i) {
        const CmdPermissionRawSegment *s = &cmd_permission_segments[i];
        uint32_t offset = address - s->address;
        if (offset < s->length) {
            *value = cmd_permission_bytes[s->offset + offset];
            return true;
        }
    }
    return false;
}

static bool decode(unsigned token, int facing, bool search, unsigned *want, unsigned *mask) {
    static const unsigned directions[2][10] = {{0, 64, 576, 512, 640, 128, 384, 256, 320, 0},
                                               {0, 64, 320, 256, 384, 128, 640, 512, 576, 0}};
    if (token >= 64) {
        *want = token & 63;
        *mask = search || token < 128 ? 63 : *want;
        return true;
    }
    /* The scoped tables never use token10 or indices beyond19, which would read
     * adjacent original data/code. Do not invent directions for those bytes. */
    if (token == 10 || token >= 20) {
        return false;
    }
    *want = directions[facing <= 0][token > 10 ? token - 10 : token];
    *mask = token > 10 ? *want : 0x3c0;
    return true;
}

static bool predicate(const KiCommandContext *c, unsigned op, unsigned a, unsigned b) {
    const KiCommandActor *s = &c->self, *o = &c->opponent;
    switch (op) {
    case 0xe0:
        return o->character < sizeof(cmd_radius) &&
               (c->distance_q8 >> 8) - (int)cmd_radius[o->character] < (int)a;
    case 0xea:
        return o->character < sizeof(cmd_radius) &&
               (c->distance_q8 >> 8) - (int)cmd_radius[o->character] > (int)a;
    case 0xe2:
        if (s->state_dc == 3 || (s->state_dc == 2 && b == 2) ||
            (s->state_dc && s->state_dc != 2 && !b)) {
            return false;
        }
        return ((o->flags & 16) ? (unsigned)s->hits + s->links : 0) >= a;
    case 0xe3:
        return s->hit_action && (s->hit_action == a || s->hit_action == b);
    case 0xe4:
        return (o->flags & 1) != 0;
    case 0xe5:
        return s->charge_count >= a;
    case 0xe6:
        return s->action && (s->action == a || s->action == b);
    case 0xe7:
        return (((uint32_t)o->shadow_height_q8 - 1u) & 0x80000000u) != 0;
    case 0xe8:
        return ((s->flags & 16) ? (unsigned)o->hits + o->links : 0) >= a;
    case 0xe9:
        if (!a) {
            if (c->ultra_mode) {
                return false;
            }
        } else {
            if (o->character == ARCADE_EYEDOL) {
                return false;
            }
            if (a != 3) {
                if (a == 2 && !c->global_finish_625e && s->second_bar) {
                    return false;
                }
                if (!o->danger || o->danger_ticks < 75 || !o->finish) {
                    return false;
                }
            }
            if (a != 2 && c->global_finish_625e) {
                return false;
            }
        }
        return o->second_bar && o->life_q8 <= 0x2000;
    case 0xeb:
        return ((0u - (uint32_t)o->shadow_height_q8) & 0x80000000u) != 0;
    case 0xec:
        return !c->owned_projectile;
    }
    return false;
}

/* Standing MP. Require a live two-hit combo, final-bar Ultra health and
 * Golf Swing range. Hold back for 20 samples, then forward + MP. Dispatch
 * through the ordinary ender (34) so every cancel gate still applies. */
static const uint8_t eyedol_ultra[] = {
    0xe2, 2,  0,   /* Combo count. */
    0xe9, 0,  0,   /* Ultra health and state. */
    0xe0, 65, 0,   /* Golf Swing range. */
    17,   20, 254, /* Hold Back. */
    0xe1, 10, 17,  /* Find the charge within ten samples. */
    3,    1,  10,  /* Forward. The selector checks the MP press. */
    255,  34, 12,  /* End of tokens, action, metadata. */
};

/* Predicate body through the branch back to 5E70 or to failure at 5F08.
 * A zero cost means the context lacks enough information to time the path. */
static unsigned predicate_cycles(const KiCommandContext *c, unsigned op, unsigned a, unsigned b) {
    const KiCommandActor *s = &c->self, *o = &c->opponent;
    switch (op) {
    case 0xe0:
        return 16 + 2 * c->player + 2;
    case 0xea:
        return 15 + 2 * c->player + 2;
    case 0xe2: {
        unsigned n = 3;
        if (s->state_dc) {
            n += 2;
            if (s->state_dc == 3) {
                return n + 2;
            }
            n += 3;
            if (s->state_dc == 2) {
                n += 3;
                if (b == 2) {
                    return n + 4;
                }
                n += 2;
            } else {
                n += 2;
                if (!b) {
                    return n + 4;
                }
            }
        }
        /* 60A8..60B4 reads the opposite flags in the delay slot.
         * Only P2 needs the second load at 60B8. */
        return n + 4 + c->player + 4 + 3 * !!(o->flags & 16) + 6;
    }
    case 0xe3:
    case 0xe6: {
        unsigned action = op == 0xe3 ? s->hit_action : s->action;
        unsigned n = op == 0xe3 ? 1 : 2;
        return n + (!action ? 2 : action == a ? 6 : action == b ? 9 : 7);
    }
    case 0xe4:
        return 9 + 2;
    case 0xe5:
        return 2 + 6;
    case 0xe7:
    case 0xeb:
        return 7 + 2;
    case 0xe8:
        return 4 + 3 * !c->player + 3 + 3 * !!(s->flags & 16) + 6;
    case 0xe9: {
        unsigned n = 6 + 2 * !c->player;
        if (!a) {
            n += 4;
            if (c->ultra_mode) {
                return n + 2;
            }
            n += 2;
        } else {
            n += 4;
            if (o->character == ARCADE_EYEDOL) {
                return n + 2;
            }
            n += 3;
            if (a != 3) {
                n += 2;
                if (a == 2) {
                    n += 4;
                    if (!c->global_finish_625e) {
                        n += 3;
                        if (s->second_bar) {
                            return n + 2;
                        }
                    }
                }
                n += 3;
                if (!o->danger) {
                    return n + 2;
                }
                n += 4;
                if (o->danger_ticks < 75) {
                    return n + 2;
                }
                n += 3;
                if (!o->finish) {
                    return n + 2;
                }
            }
            n += 4;
            if (a != 2) {
                n += 4;
                if (c->global_finish_625e) {
                    return n + 2;
                }
            }
        }
        return n + 3 + 3 * !!o->second_bar + 2;
    }
    default:
        return 0;
    }
}

static KiCommandResult match_bytes(const KiCommandContext *c, uint32_t candidate,
                                   const uint8_t *data, unsigned length, unsigned *work) {
    KiCommandResult r = {.candidate = candidate,
                         .action = data[length - 2],
                         .metadata = data[length - 1],
                         .matched = true};
    /* 5CCC dispatch, facing, forward terminator scan and history setup. */
    unsigned elapsed = 2 + (c->facing > 0 ? 5 : 7) + 5 * (length / 3) + 13;
    unsigned cursor = c->cursor - 1;
    for (unsigned at = length - 3; at;) {
        at -= 3;
        unsigned op = data[at], a = data[at + 1], b = data[at + 2], want, mask;
        elapsed += 7; /* 5E70 through the branch delay slot at 5E88. */
        if (op == 0xe1) {
            elapsed += 7 + (b >= 64 ? 8 : b > 10 ? 13 : 12);
            if (!decode(b, c->facing, true, &want, &mask)) {
                r.error = KI_COMMAND_BAD_TOKEN;
                break;
            }
            bool found = false;
            for (unsigned n = 0; n < a; ++n) {
                elapsed += 6;
                if ((c->history[cursor & 255] & mask) == want) {
                    found = true;
                    break;
                }
                elapsed += 3;
                --cursor;
            }
            elapsed += 2; /* 5F00 on success or 605C on exhaustion. */
            if (!found) {
                r.matched = false;
                break;
            }
        } else if (op >= 0xe0) {
            if (op > 0xec) {
                r.error = KI_COMMAND_BAD_TOKEN;
                break;
            }
            if (work) {
                unsigned cost = predicate_cycles(c, op, a, b);
                if (!cost) {
                    *work = 0;
                    return (KiCommandResult){.error = KI_COMMAND_BAD_TOKEN};
                }
                elapsed += 7 + cost;
            }
            if (!predicate(c, op, a, b)) {
                r.matched = false;
                break;
            }
        } else {
            if (!decode(op, c->facing, false, &want, &mask)) {
                r.error = KI_COMMAND_BAD_TOKEN;
                break;
            }
            elapsed += 2 + (op >= 64 ? 4 + (op >= 128) : 6 + 2 * (op > 10)) + 4;
            if (b == 255) {
                bool found = false;
                for (unsigned n = 0; n < a; ++n) {
                    elapsed += 10;
                    unsigned sample = c->history[cursor-- & 255] >> 16;
                    if (sample & want) {
                        found = true;
                        break;
                    }
                }
                elapsed += found ? 2 : 3;
                if (!found) {
                    r.matched = false;
                    break;
                }
            } else {
                int minimum = (int)a, maximum = (int)b;
                do {
                    elapsed += 8;
                    unsigned sample = c->history[cursor & 255] & mask;
                    --minimum;
                    --maximum;
                    if (sample != want) {
                        break;
                    }
                    elapsed += 2;
                    --cursor;
                } while (maximum > 0);
                elapsed += 2;
                if (minimum >= 0) {
                    r.matched = false;
                    break;
                }
            }
        }
    }
    if (work) {
        /* End of program at 5F10 or failed token at 5F08, then 5CD4. */
        *work += elapsed + (r.matched ? 6 : 7);
    }
    if (r.error) {
        r.matched = false;
    }
    return r;
}

static KiCommandResult match(const KiCommandContext *c, const CmdProgram *p) {
    /* Eyedol's held-LK release points at address 0; the arcade's read fails
     * with FF/FF and it carries on. Return that result without reading
     * address 0. What the arcade does with other bad addresses is unknown. */
    if (!p->address) {
        return (KiCommandResult){.candidate = 0, .action = 255, .metadata = 255, .matched = false};
    }
    return match_bytes(c, p->address, cmd_bytes + p->offset, p->length, NULL);
}

static unsigned character(const KiCommandContext *c) {
    for (unsigned i = 0; i < sizeof(cmd_characters) / sizeof(*cmd_characters); ++i) {
        if (c->self.character == cmd_characters[i]) {
            return i;
        }
    }
    return (unsigned)-1;
}

static bool valid(const KiCommandContext *c) {
    return c && c->history && c->player < 2 && c->stance < 3 && c->cursor < 256 &&
           character(c) != (unsigned)-1;
}

KiCommandResult ki_commands_test(const KiCommandContext *c, uint32_t candidate) {
    if (!valid(c)) {
        return (KiCommandResult){.action = -1, .error = KI_COMMAND_BAD_CONTEXT};
    }
    if (candidate == KI_COMMAND_EYEDOL_ULTRA) {
        return match_bytes(c, candidate, eyedol_ultra, sizeof eyedol_ultra, NULL);
    }
    for (unsigned i = 0; i < sizeof(cmd_programs) / sizeof(*cmd_programs); ++i) {
        if (cmd_programs[i].address == candidate) {
            return match(c, &cmd_programs[i]);
        }
    }
    return (KiCommandResult){.candidate = candidate, .action = -1, .error = KI_COMMAND_BAD_PROGRAM};
}

static KiCommandResult gate(KiCommandContext *c, KiCommandResult r, bool pending) {
    /* A fresh release without flag04 bypasses A8; pending retries never do. */
    bool filtered = !r.release || pending || (c->self.flags & 4);
    if (r.release && filtered && !c->gate) {
        c->pending = (uint8_t)r.action;
        c->pending_metadata = (uint8_t)r.metadata;
        r.action = -1;
        return r;
    }
    if (filtered && c->gate) {
        unsigned original = c->gate, index = original & 63, ch = character(c);
        if (ch >= sizeof(cmd_gate_counts) / sizeof(*cmd_gate_counts)) {
            r.action = -1;
            r.error = KI_COMMAND_BAD_CONTEXT;
            return r;
        }
        if (index == 8 || index == 9 || index == 10 || index == 14) {
            c->gate = 0;
            c->permission_mask = c->command_mask = 0;
        }
        if (index >= cmd_gate_counts[ch]) {
            r.action = -1;
            r.error = KI_COMMAND_BAD_GATE;
            return r;
        }
        bool listed =
            (cmd_gate_members[ch][index][(unsigned)r.action / 8] & (1u << (r.action % 8))) != 0;
        /* 05d94 checks the zero sentinel before allow-list membership; 05dcc checks
         * membership before the sentinel in the inverted list. Both reject action0,
         * even though zero must remain absent from the ordinary membership bitset. */
        if (!r.action || (original < 128 && !listed) || (original >= 128 && listed)) {
            c->pending = 0;
            r.action = -1;
            return r;
        }
    }
    c->selection_ff = (c->selection_ff & 0xf0) + r.release;
    return r;
}

KiCommandResult ki_commands_select(KiCommandContext *c) {
    KiCommandResult none = {.action = -1};
    if (!valid(c)) {
        none.error = KI_COMMAND_BAD_CONTEXT;
        return none;
    }
    unsigned pressed = c->pressed & c->permission_mask & 63,
             released = pressed ? 0 : c->released & 63;
    if (c->fulgore_eye_laser_buffer && !pressed && !(released & ~32u) && !c->pending) {
        /* Match the motion at the most recent attack press and evaluate combo
         * eligibility and permissions on the current tick. */
        KiCommandContext buffered = *c;
        for (unsigned age = 1; age <= c->fulgore_eye_laser_buffer; ++age) {
            buffered.cursor = (c->cursor - age) & 255;
            unsigned edge = (c->history[(buffered.cursor - 1) & 255] >> 16) & 63;
            if (!edge) {
                continue;
            }
            if (edge == 32) {
                /* Fulgore's crouching HK candidate for the two-hit linker. */
                KiCommandResult r = ki_commands_test(&buffered, 0x88064b37u);
                if (r.matched) {
                    return gate(c, r, false);
                }
            }
            break;
        }
    }
    if (!pressed && !released) {
        if (c->pending) {
            return gate(c,
                        (KiCommandResult){.action = c->pending,
                                          .metadata = c->pending_metadata,
                                          .release = 1,
                                          .matched = true},
                        true);
        }
        return none;
    }
    if (c->self.character == ARCADE_EYEDOL && !c->stance && (pressed & 2)) {
        KiCommandResult r =
            match_bytes(c, KI_COMMAND_EYEDOL_ULTRA, eyedol_ultra, sizeof eyedol_ultra, NULL);
        if (r.matched) {
            return gate(c, r, false);
        }
    }
    const CmdTable *t = &cmd_tables[character(c)][c->stance];
    for (unsigned i = 0; i < t->count; ++i) {
        const CmdGroup *g = &cmd_groups[t->first + i];
        if (!(g->mask & (g->release ? released : pressed))) {
            continue;
        }
        if (g->release) {
            bool held = true;
            for (unsigned k = 0; k < g->hold; ++k) {
                if ((c->history[(c->cursor - 2 - k) & 255] & g->mask) != g->mask) {
                    held = false;
                    break;
                }
            }
            if (!held) {
                continue;
            }
        }
        for (unsigned j = 0; j < g->count; ++j) {
            KiCommandResult r = match(c, &cmd_programs[cmd_candidates[g->first + j]]);
            r.release = g->release;
            if (r.error) {
                r.action = -1;
                return r;
            }
            if (r.matched) {
                return gate(c, r, false);
            }
        }
    }
    return none;
}

static bool permission_pointer(uint32_t address, uint32_t *value) {
    uint32_t result = 0;
    for (unsigned i = 0; i < 4; ++i) {
        uint8_t byte;
        if (!ki_commands_read_permission_byte(address + i, &byte)) {
            return false;
        }
        result |= (uint32_t)byte << (8 * i);
    }
    *value = result;
    return true;
}

/* Membership alone cannot time 5D90/5DC8. Count entries in original
 * order, including the sentinel when the action is absent. */
static unsigned press_gate_cycles(const KiCommandContext *c, unsigned action) {
    unsigned n = 2 + 3; /* 5CF8, 5D2C */
    if (!c->gate) {
        return n + 6;
    }
    unsigned index = c->gate & 63;
    uint32_t table, list;
    if (index >= cmd_gate_counts[character(c)] ||
        !permission_pointer(0x88033d44u + 4 * c->self.character, &table) ||
        !permission_pointer(table + 4 * index, &list)) {
        return 0;
    }
    n += (index == 14 ? 7 : index < 8 ? 7 : index <= 10 ? 11 : 9) + 11;
    for (;;) {
        uint8_t item;
        if (!ki_commands_read_permission_byte(list++, &item)) {
            return 0;
        }
        if (c->gate < 128) {
            if (!item) {
                return n + 3 + 3;
            }
            if (item == action) {
                return n + 5 + 6;
            }
        } else {
            if (item == action) {
                return n + 3 + 3;
            }
            if (!item) {
                return n + 5 + 2 + 6;
            }
        }
        n += 5;
    }
}

unsigned ki_commands_eyedol_idle_cycles(unsigned stance) {
    if (stance >= 3) {
        return 0;
    }
    KiCommandContext c = {.self.character = ARCADE_EYEDOL};
    const CmdTable *t = &cmd_tables[character(&c)][stance];
    /* Eight setup instructions and the zero-mask terminator through 5CC8. */
    unsigned cycles = 8 + 13;
    for (unsigned i = 0; i < t->count; ++i) {
        cycles += cmd_groups[t->first + i].release ? 12 : 11;
    }
    return cycles;
}

bool ki_commands_press_cycles(const KiCommandContext *c, unsigned *cycles) {
    if (!valid(c) || !cycles || c->fulgore_eye_laser_buffer) {
        return false;
    }
    unsigned pressed = c->pressed & c->permission_mask & 63;
    if (!pressed || (c->self.character == ARCADE_EYEDOL && !c->stance && (pressed & 2) &&
                     ki_commands_test(c, KI_COMMAND_EYEDOL_ULTRA).matched)) {
        return false;
    }
    const CmdTable *t = &cmd_tables[character(c)][c->stance];
    if (!t->count) {
        /* The empty airborne table still reads its zero-mask sentinel. */
        *cycles = 8 + 13;
        return true;
    }
    unsigned work = 8;
    for (unsigned i = 0; i < t->count; ++i) {
        const CmdGroup *g = &cmd_groups[t->first + i];
        if (g->release || !(g->mask & pressed)) {
            work += g->release ? 12 : 11;
            continue;
        }
        work += 7;
        for (unsigned j = 0; j < g->count; ++j) {
            const CmdProgram *p = &cmd_programs[cmd_candidates[g->first + j]];
            if (!p->address) {
                return false;
            }
            KiCommandResult r = match_bytes(c, p->address, cmd_bytes + p->offset, p->length, &work);
            if (r.error) {
                return false;
            }
            if (r.matched) {
                unsigned gate = press_gate_cycles(c, r.action);
                if (!gate) {
                    return false;
                }
                *cycles = work + gate;
                return true;
            }
        }
        work += 4;
    }
    return false;
}
