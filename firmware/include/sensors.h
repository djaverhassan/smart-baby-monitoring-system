#pragma once
#include "monitor.h"

/* Both buses are owned by the sensing task. Calls may sleep. */
void aht_init(void);
bool aht_measure(Sample *sample);
void sensors_read(Sample *sample);
