#ifndef PPG_MODEL_H
#define PPG_MODEL_H

#include "ppg_capture.h"

enum { PPG_FEATURE_COUNT = 6, PPG_MODEL_SCHEMA = 1 };
typedef enum { PPG_MODEL_NONE, PPG_MODEL_RIDGE, PPG_MODEL_FOREST } ppg_model_kind_t;

typedef struct {
    int8_t feature; // -1 is a leaf
    uint16_t left;
    uint16_t right;
    float threshold;
    float sbp;
    float dbp;
} ppg_tree_node_t;

typedef struct {
    unsigned schema;
    ppg_model_kind_t kind;
    // Native feature coefficients. Fold train-time scaling into these coefficients on export.
    float ridge[2][PPG_FEATURE_COUNT + 1];
    const ppg_tree_node_t *nodes;
    size_t node_count;
    const uint16_t *roots;
    size_t tree_count;
} ppg_model_t;

extern const ppg_model_t ppg_frozen_model;

// Mutates a 1,000-sample infrared buffer. Outputs rate, half-width, rise slope,
// normalized area, prominence, and relative inter-beat variability, in that order.
bool ppg_features(float signal[PPG_WINDOW_SAMPLES], float values[PPG_FEATURE_COUNT]);
bool ppg_model_predict(const ppg_model_t *model, const float features[PPG_FEATURE_COUNT],
                       float *sbp, float *dbp);

#endif
