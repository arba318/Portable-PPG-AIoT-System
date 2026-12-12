#ifndef PPG_CLOUD_PROTOCOL_H
#define PPG_CLOUD_PROTOCOL_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { PPG_REMOTE_START, PPG_REMOTE_CANCEL } ppg_remote_action_t;
typedef struct {
    uint32_t sequence;
    uint32_t session_id;
    ppg_remote_action_t action;
} ppg_cloud_command_t;

bool ppg_cloud_parse(const char *message, uint32_t boot_id, uint32_t last_sequence,
                     uint64_t now, ppg_cloud_command_t *command);

#endif
