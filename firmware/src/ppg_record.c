#include "ppg_record.h"

#include <inttypes.h>

void ppg_record_write(FILE *output, uint32_t window_id, const ppg_capture_t *capture,
                      const ppg_record_metadata_t *metadata)
{
    const ppg_result_t result = ppg_capture_result(capture);
    const bool accepted = result == PPG_ACCEPTED;
    fprintf(output, "{\"type\":\"ppg_window\",\"schema_version\":1,\"window_id\":%" PRIu32
                    ",\"sample_rate_hz\":%d,\"sample_period_us\":%d,\"sample_count\":%zu"
                    ",\"first_sample_device_us\":%" PRId64 ",\"observed_span_us\":%" PRId64
                    ",\"lost_samples_lower_bound\":%u,\"accepted\":%s,\"quality\":\"%s\""
                    ",\"source\":\"%s\"",
            window_id, PPG_SAMPLE_RATE_HZ, PPG_SAMPLE_PERIOD_US, capture->count,
            metadata->first_sample_device_us, metadata->observed_span_us,
            metadata->lost_samples_lower_bound, accepted ? "true" : "false", ppg_result_name(result),
            metadata->synthetic ? "replay" : "sensor");
    if (accepted) {
        fputs(",\"samples\":[", output);
        for (size_t index = 0; index < capture->count; ++index) {
            const ppg_sample_t sample = capture->samples[index];
            fprintf(output, "%s[%" PRIu32 ",%" PRIu32 "]", index == 0 ? "" : ",", sample.red, sample.ir);
        }
        fputc(']', output);
    }
    fputs("}\n", output);
}
