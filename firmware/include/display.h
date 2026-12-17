#pragma once
#include "monitor.h"

typedef struct {
    Monitor monitor;
    bool testing;
    uint32_t period_ms, worst_late_ms, log_drops;
} Snapshot;

void display_init(void);
void display_update(const Snapshot *view);
