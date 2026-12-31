#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    NODE_AUTO_NONE,
    NODE_AUTO_START,
    NODE_AUTO_STOP,
} node_auto_action;

typedef struct {
    bool probing, suppressed;
    uint32_t next_ms, deadline_ms;
} node_auto_state;

static inline bool node_auto_due(uint32_t now, uint32_t deadline) {
    return (int32_t)(now - deadline) >= 0;
}

static inline node_auto_action node_auto_step(node_auto_state *state,
                                               uint32_t now,
                                               bool allowed,
                                               bool configured,
                                               bool enabled,
                                               bool online,
                                               uint32_t probe_ms,
                                               uint32_t retry_ms) {
    if (!allowed || !configured || state->suppressed) {
        if (state->probing) {
            state->probing = false;
            return enabled ? NODE_AUTO_STOP : NODE_AUTO_NONE;
        }
        return NODE_AUTO_NONE;
    }
    if (state->probing) {
        if (enabled && online) {
            state->probing = false;
        } else if (!enabled) {
            state->probing = false;
            state->next_ms = now + retry_ms;
        } else if (node_auto_due(now, state->deadline_ms)) {
            state->probing = false;
            state->next_ms = now + retry_ms;
            return NODE_AUTO_STOP;
        }
        return NODE_AUTO_NONE;
    }
    if (!enabled && node_auto_due(now, state->next_ms)) {
        state->probing = true;
        state->deadline_ms = now + probe_ms;
        return NODE_AUTO_START;
    }
    return NODE_AUTO_NONE;
}
