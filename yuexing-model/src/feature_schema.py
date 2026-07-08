# src/feature_schema.py
import numpy as np


WINDOW_SIZE = 10
NUM_SENSORS = 3
FEATURE_DIM = 84

SENSOR_NAMES = ["temperature", "humidity", "light"]

FEATURE_LAYOUT = {
    "raw_values": 30,
    "diff_values": 27,
    "statistics": 18,
    "slopes": 9,
}


def extract_feature(window):
    window = np.asarray(window, dtype=np.float32)

    if window.shape != (WINDOW_SIZE, NUM_SENSORS):
        raise ValueError(f"Expected window shape {(WINDOW_SIZE, NUM_SENSORS)}, got {window.shape}")

    raw = window.reshape(-1)
    diff = np.diff(window, axis=0).reshape(-1)

    first_half = window[:5]
    second_half = window[5:]

    stats = []
    for sensor_idx in range(NUM_SENSORS):
        values = window[:, sensor_idx]
        first = first_half[:, sensor_idx]
        second = second_half[:, sensor_idx]

        stats.extend([
            np.mean(values),
            np.std(values),
            np.mean(first),
            np.std(first),
            np.mean(second),
            np.std(second),
        ])

    slopes = []
    x_full = np.arange(WINDOW_SIZE, dtype=np.float32)
    x_half = np.arange(5, dtype=np.float32)

    for sensor_idx in range(NUM_SENSORS):
        values = window[:, sensor_idx]
        first = first_half[:, sensor_idx]
        second = second_half[:, sensor_idx]

        slopes.append(np.polyfit(x_full, values, 1)[0])
        slopes.append(np.polyfit(x_half, first, 1)[0])
        slopes.append(np.polyfit(x_half, second, 1)[0])

    feature = np.concatenate([
        raw,
        diff,
        np.array(stats, dtype=np.float32),
        np.array(slopes, dtype=np.float32),
    ]).astype(np.float32)

    if feature.shape[0] != FEATURE_DIM:
        raise RuntimeError(f"Feature dim mismatch: expected {FEATURE_DIM}, got {feature.shape[0]}")

    return feature


def get_feature_description():
    return {
        "window_size": WINDOW_SIZE,
        "num_sensors": NUM_SENSORS,
        "sensor_names": SENSOR_NAMES,
        "feature_dim": FEATURE_DIM,
        "feature_layout": FEATURE_LAYOUT,
    }