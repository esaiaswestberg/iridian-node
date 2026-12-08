// The board's DMX hardware, for core/dmx_output.
#ifndef DMX_HW_H
#define DMX_HW_H

#include "dmx_output.h"

// All ports off, all lines released.
void dmx_hw_init(void);

extern const struct dmx_hw dmx_hw;

#endif
