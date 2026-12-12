#include "ppg_cloud_protocol.h"

#include <string.h>

static bool number(const char **cursor, uint64_t maximum, uint64_t *value)
{
    const char *text = *cursor;
    if (*text < '0' || *text > '9') return false;
    uint64_t result = 0;
    do {
        const unsigned digit = (unsigned)(*text++ - '0');
        if (result > (maximum - digit) / 10) return false;
        result = result * 10 + digit;
    } while (*text >= '0' && *text <= '9');
    *cursor = text;
    *value = result;
    return true;
}

bool ppg_cloud_parse(const char *message, uint32_t boot_id, uint32_t last_sequence,
                     uint64_t now, ppg_cloud_command_t *command)
{
    if (strncmp(message, "PPG1 ", 5) != 0) return false;
    const char *cursor = message + 5;
    uint64_t target, sequence, expires, session_id;
    if (!number(&cursor, UINT32_MAX, &target) || target != boot_id || *cursor++ != ' ' ||
        !number(&cursor, UINT32_MAX, &sequence) || sequence <= last_sequence || *cursor++ != ' ' ||
        !number(&cursor, UINT64_MAX, &expires) || expires <= now || expires - now > 60 ||
        *cursor++ != ' ') return false;
    ppg_remote_action_t action;
    if (strncmp(cursor, "start ", 6) == 0) {
        action = PPG_REMOTE_START;
        cursor += 6;
    } else if (strncmp(cursor, "cancel ", 7) == 0) {
        action = PPG_REMOTE_CANCEL;
        cursor += 7;
    } else {
        return false;
    }
    if (!number(&cursor, UINT32_MAX, &session_id) || (*cursor && strcmp(cursor, "\n") != 0) ||
        ((session_id == 0) != (action == PPG_REMOTE_START))) return false;
    *command = (ppg_cloud_command_t){.sequence = (uint32_t)sequence, .session_id = (uint32_t)session_id,
                                     .action = action};
    return true;
}
