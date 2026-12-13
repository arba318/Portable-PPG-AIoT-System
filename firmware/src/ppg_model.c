#include "ppg_model.h"

#include <math.h>

#if defined(PPG_SAVED_REPLAY)
#define PPG_SAVED_MODEL_DEFINITION
#include <ppg_saved_fixture.h>
#elif __has_include("ppg_trained_model.h")
#include "ppg_trained_model.h"
#else
const ppg_model_t ppg_frozen_model = {0};
#endif

static bool normalize_and_filter(float signal[PPG_WINDOW_SAMPLES])
{
    float low = signal[0], high = signal[0];
    for (size_t i = 0; i < PPG_WINDOW_SAMPLES; ++i) {
        if (!isfinite(signal[i])) return false;
        low = fminf(low, signal[i]);
        high = fmaxf(high, signal[i]);
    }
    const float range = high - low;
    if (!isfinite(range) || range <= 1e-6f) return false;
    enum { TAPS = 5 };
    const float first = (signal[0] - low) / range;
    float sum = first * TAPS;
    float history[TAPS] = {first, first, first, first, first};
    for (size_t i = 0; i < PPG_WINDOW_SAMPLES; ++i) {
        const float sample = (signal[i] - low) / range;
        sum += sample - history[i % TAPS];
        history[i % TAPS] = sample;
        signal[i] = sum / TAPS;
    }
    return true;
}

static size_t find_peaks(const float signal[PPG_WINDOW_SAMPLES], size_t peaks[36])
{
    size_t count = 0, last = 0;
    float trough = signal[0];
    for (size_t i = 1; i < PPG_WINDOW_SAMPLES - 1; ++i) {
        trough = fminf(trough, signal[i]);
        if (i - last >= 28 && signal[i] >= signal[i - 1] && signal[i] > signal[i + 1] &&
            signal[i] - trough >= 0.24f) {
            peaks[count++] = i;
            last = i;
            trough = signal[i];
        }
    }
    return count; // 28-sample spacing bounds this to 35 peaks.
}

static size_t minimum_at(const float *signal, size_t from, size_t through)
{
    size_t minimum = from;
    for (size_t i = from + 1; i <= through; ++i) if (signal[i] < signal[minimum]) minimum = i;
    return minimum;
}

bool ppg_features(float signal[PPG_WINDOW_SAMPLES], float values[PPG_FEATURE_COUNT])
{
    if (!normalize_and_filter(signal)) return false;
    size_t peaks[36];
    const size_t count = find_peaks(signal, peaks);
    if (count < 4) return false;
    float interval_sum = 0, squares = 0;
    for (size_t i = 1; i < count; ++i) {
        const float interval = (float)(peaks[i] - peaks[i - 1]);
        if (interval < 30 || interval > 150) return false;
        interval_sum += interval;
        squares += interval * interval;
    }
    const float mean_interval = interval_sum / (count - 1);
    const float variability = sqrtf(fmaxf(0, squares / (count - 1) - mean_interval * mean_interval)) / mean_interval;
    if (variability > 0.30f) return false;

    float widths = 0, slopes = 0, areas = 0, amplitudes = 0;
    size_t usable = 0;
    for (size_t i = 1; i + 1 < count; ++i) {
        const size_t peak = peaks[i];
        const size_t begin = minimum_at(signal, peaks[i - 1] + 1, peak);
        const size_t end = minimum_at(signal, peak, peaks[i + 1] - 1);
        if (begin == peak || end == peak) continue;
        const float floor = fmaxf(signal[begin], signal[end]);
        const float prominence = signal[peak] - floor;
        if (prominence < 0.20f) continue;
        const float half = floor + prominence * 0.5f;
        size_t left = peak, right = peak;
        while (left > begin && signal[left - 1] >= half) --left;
        while (right < end && signal[right + 1] >= half) ++right;
        float area = 0;
        for (size_t j = begin; j < end; ++j) area += fmaxf(0, signal[j] - floor);
        widths += (float)(right - left + 1) / PPG_SAMPLE_RATE_HZ;
        slopes += prominence * PPG_SAMPLE_RATE_HZ / (peak - begin);
        areas += area / (end - begin);
        amplitudes += prominence;
        ++usable;
    }
    if (usable < 2) return false;
    values[0] = 60.0f * PPG_SAMPLE_RATE_HZ / mean_interval;
    values[1] = widths / usable;
    values[2] = slopes / usable;
    values[3] = areas / usable;
    values[4] = amplitudes / usable;
    values[5] = variability;
    return true;
}

static const ppg_tree_node_t *tree_leaf(const ppg_model_t *model, uint16_t index, const float *features)
{
    for (unsigned depth = 0; depth <= 16 && index < model->node_count; ++depth) {
        const ppg_tree_node_t *node = &model->nodes[index];
        if (node->feature == -1) return node;
        if (node->feature < 0 || node->feature >= PPG_FEATURE_COUNT || !isfinite(node->threshold)) break;
        index = features[node->feature] <= node->threshold ? node->left : node->right;
    }
    return NULL;
}

bool ppg_model_predict(const ppg_model_t *model, const float features[PPG_FEATURE_COUNT],
                       float *sbp, float *dbp)
{
    if (model->schema != PPG_MODEL_SCHEMA) return false;
    for (size_t i = 0; i < PPG_FEATURE_COUNT; ++i) if (!isfinite(features[i])) return false;
    float upper = 0, lower = 0;
    if (model->kind == PPG_MODEL_RIDGE) {
        upper = model->ridge[0][0];
        lower = model->ridge[1][0];
        for (size_t i = 0; i < PPG_FEATURE_COUNT; ++i) {
            upper += model->ridge[0][i + 1] * features[i];
            lower += model->ridge[1][i + 1] * features[i];
        }
    } else if (model->kind == PPG_MODEL_FOREST && model->nodes && model->roots &&
               model->tree_count > 0 && model->tree_count <= 64 && model->node_count <= 4096) {
        for (size_t i = 0; i < model->tree_count; ++i) {
            const ppg_tree_node_t *leaf = tree_leaf(model, model->roots[i], features);
            if (!leaf || !isfinite(leaf->sbp) || !isfinite(leaf->dbp)) return false;
            upper += leaf->sbp;
            lower += leaf->dbp;
        }
        upper /= model->tree_count;
        lower /= model->tree_count;
    } else {
        return false;
    }
    if (!isfinite(upper) || !isfinite(lower) || upper <= lower || lower <= 0) return false;
    *sbp = upper;
    *dbp = lower;
    return true;
}
