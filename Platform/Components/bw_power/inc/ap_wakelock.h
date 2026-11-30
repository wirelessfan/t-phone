#ifndef AP_WAKELOCK_H
#define AP_WAKELOCK_H

#include <stdint.h>

void ap_wakelock_init(void);
uint32_t ap_wakelock_active_mask(void);

#endif /* AP_WAKELOCK_H */


