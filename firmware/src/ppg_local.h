#ifndef PPG_LOCAL_H
#define PPG_LOCAL_H

#include "esp_err.h"
#include <stdbool.h>

esp_err_t ppg_local_start(void);
bool ppg_local_station_online(void);

#endif
