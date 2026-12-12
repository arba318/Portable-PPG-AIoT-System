#include "ppg_model.h"
#include "ppg_replay.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

int main(void)
{
    float signal[PPG_WINDOW_SAMPLES], scaled[PPG_WINDOW_SAMPLES];
    float features[PPG_FEATURE_COUNT], other[PPG_FEATURE_COUNT];
    for (size_t i = 0; i < PPG_WINDOW_SAMPLES; ++i) {
        signal[i] = (float)ppg_replay_sample(i).ir;
        scaled[i] = 2.5f * signal[i] + 220.0f;
    }
    assert(ppg_features(signal, features) && ppg_features(scaled, other));
    assert(fabsf(features[0] - 75.0f) < 1.0f);
    for (size_t i = 0; i < PPG_FEATURE_COUNT; ++i) assert(fabsf(features[i] - other[i]) < 0.001f);
    for (size_t i = 0; i < PPG_WINDOW_SAMPLES; ++i) signal[i] = 100;
    assert(!ppg_features(signal, other));

    const ppg_model_t ridge = {
        .schema = PPG_MODEL_SCHEMA, .kind = PPG_MODEL_RIDGE,
        .ridge = {{100, 0.25f}, {70, 0.10f}},
    };
    float sbp, dbp;
    assert(!ppg_model_predict(&ppg_frozen_model, features, &sbp, &dbp));
    assert(ppg_model_predict(&ridge, features, &sbp, &dbp));
    assert(fabsf(sbp - 118.75f) < 0.25f && fabsf(dbp - 77.5f) < 0.1f);

    const ppg_tree_node_t nodes[] = {
        {.feature = 0, .threshold = 60, .left = 1, .right = 2},
        {.feature = -1, .sbp = 110, .dbp = 70},
        {.feature = -1, .sbp = 126, .dbp = 81},
        {.feature = -1, .sbp = 114, .dbp = 75},
    };
    const uint16_t roots[] = {0, 3};
    ppg_model_t trees = {.schema = PPG_MODEL_SCHEMA, .kind = PPG_MODEL_FOREST,
                         .nodes = nodes, .node_count = 4, .roots = roots, .tree_count = 2};
    assert(ppg_model_predict(&trees, features, &sbp, &dbp));
    assert(sbp == 120 && dbp == 78);
    trees.node_count = 2;
    assert(!ppg_model_predict(&trees, features, &sbp, &dbp));
    puts("PPG morphology, ridge and forest fixture tests passed.");
}
