#include "ppg_cloud_protocol.h"

#include <assert.h>
#include <stdio.h>

int main(void)
{
    ppg_cloud_command_t command;
    assert(ppg_cloud_parse("PPG1 41 8 1700000015 start 0\n", 41, 7, 1700000000, &command));
    assert(command.action == PPG_REMOTE_START && command.sequence == 8 && command.session_id == 0);
    assert(ppg_cloud_parse("PPG1 41 9 1700000050 cancel 192", 41, 8, 1700000000, &command));
    assert(command.action == PPG_REMOTE_CANCEL && command.sequence == 9 && command.session_id == 192);
    assert(!ppg_cloud_parse("PPG1 41 8 1700000015 start 0", 41, 8, 1700000000, &command));
    assert(!ppg_cloud_parse("PPG1 42 8 1700000015 start 0", 41, 7, 1700000000, &command));
    assert(!ppg_cloud_parse("PPG1 41 8 1700000000 start 0", 41, 7, 1700000000, &command));
    assert(!ppg_cloud_parse("PPG1 41 8 1700000061 start 0", 41, 7, 1700000000, &command));
    assert(!ppg_cloud_parse("PPG1 41 8 1700000015 start +0", 41, 7, 1700000000, &command));
    assert(!ppg_cloud_parse("PPG1 41 4294967296 1700000015 start 0", 41, 7, 1700000000, &command));
    assert(!ppg_cloud_parse("PPG1 41 8 1700000015 cancel 0", 41, 7, 1700000000, &command));
    assert(!ppg_cloud_parse("PPG1 41 8 1700000015 start 0 extra", 41, 7, 1700000000, &command));
    puts("Cloud command expiry, boot identity and replay tests passed.");
}
