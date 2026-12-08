// Where the board's power comes from, and what it can give.
#ifndef SUPPLY_H
#define SUPPLY_H

#include <stdbool.h>

#include "power_budget.h"

void supply_init(void);
bool supply_is_poe(void);
enum usb_offer supply_usb_offer(void);

#endif
