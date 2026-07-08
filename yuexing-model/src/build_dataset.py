# src/build_dataset.py
import json
import random
import sqlite3
from pathlib import Path

import numpy as np

from feature_schema import FEATURE_DIM, WINDOW_SIZE, extract_feature, get_feature_description


ROOT_DIR = Path(__file__).resolve().parents[1]
DB_PATH = ROOT_DIR / "data" / "env.db"
DATASET_PATH = ROOT_DIR / "data" / "dataset.npz"
SUMMARY_PATH = ROOT_DIR / "data" / "dataset_summary.json"

NORMAL_RATIO = 0.65
ANOMALY_RATIO = 0.35
RANDOM_SEED = 42

COLUMN_CANDIDATES = {
    "temperature": ["temperature", "temp", "t"],
    "humidity": ["humidity", "humi", "hum", "rh"],
    "light": ["light", "lux", "illumination", "light_intensity"],
    "time": ["timestamp", "time", "created_at", "datetime", "ts"],
}


def find_column(columns, candidates):
    lower_map = {c.lower(): c for c in columns}
    for name in candidates:
        if name.lower() in lower_map:
            return lower_map[name.lower()]
    return None


def load_raw_data():
    if not DB_PATH.exists():
        raise FileNotFoundError(f"Database not found: {DB_PATH}")

    conn = sqlite3.connect(DB_PATH)
    cursor = conn.cursor()

    cursor.execute("SELECT name FROM sqlite_master WHERE type='table'")
    tables = [row[0] for row in cursor.fetchall()]

    selected = None

    for table in tables:
        cursor.execute(f"PRAGMA table_info({table})")
        columns = [row[1] for row in cursor.fetchall()]

        temp_col = find_column(columns, COLUMN_CANDIDATES["temperature"])
        hum_col = find_column(columns, COLUMN_CANDIDATES["humidity"])
        light_col = find_column(columns, COLUMN_CANDIDATES["light"])
        time_col = find_column(columns, COLUMN_CANDIDATES["time"])

        if temp_col and hum_col and light_col:
            selected = {
                "table": table,
                "temperature": temp_col,
                "humidity": hum_col,
                "light": light_col,
                "time": time_col,
            }
            break

    if selected is None:
        conn.close()
        raise RuntimeError(
            "No usable table found. The database must contain temperature, humidity and light columns."
        )

    table = selected["table"]
    temp_col = selected["temperature"]
    hum_col = selected["humidity"]
    light_col = selected["light"]
    time_col = selected["time"]

    order_sql = f" ORDER BY {time_col}" if time_col else ""
    sql = f"SELECT {temp_col}, {hum_col}, {light_col} FROM {table}{order_sql}"

    cursor.execute(sql)
    rows = cursor.fetchall()
    conn.close()

    data = np.array(rows, dtype=np.float32)

    data = data[np.isfinite(data).all(axis=1)]
    data = data[
        (data[:, 0] > -40)
        & (data[:, 0] < 100)
        & (data[:, 1] >= 0)
        & (data[:, 1] <= 100)
        & (data[:, 2] >= 0)
    ]

    if len(data) < WINDOW_SIZE:
        raise RuntimeError(f"Not enough valid rows. Need at least {WINDOW_SIZE}, got {len(data)}")

    return data, selected


def build_normal_windows(raw_data):
    windows = []

    for i in range(0, len(raw_data) - WINDOW_SIZE + 1):
        window = raw_data[i : i + WINDOW_SIZE]
        windows.append(window)

    return windows


def make_anomaly_window(base_window, light_scale):
    window = np.array(base_window, dtype=np.float32).copy()

    scenario = random.choice(
        [
            "temperature_rise",
            "temperature_drop",
            "humidity_rise",
            "humidity_drop",
            "light_spike",
            "light_drop",
            "multi_sensor_drift",
        ]
    )

    ramp = np.linspace(0.0, 1.0, WINDOW_SIZE, dtype=np.float32)

    if scenario == "temperature_rise":
        window[:, 0] += 4.0 + ramp * random.uniform(6.0, 14.0)

    elif scenario == "temperature_drop":
        window[:, 0] -= 3.0 + ramp * random.uniform(5.0, 10.0)

    elif scenario == "humidity_rise":
        window[:, 1] += 8.0 + ramp * random.uniform(10.0, 25.0)

    elif scenario == "humidity_drop":
        window[:, 1] -= 8.0 + ramp * random.uniform(10.0, 25.0)

    elif scenario == "light_spike":
        window[:, 2] += light_scale * random.uniform(0.8, 2.5)

    elif scenario == "light_drop":
        factor = np.linspace(1.0, random.uniform(0.03, 0.25), WINDOW_SIZE)
        window[:, 2] *= factor.astype(np.float32)

    elif scenario == "multi_sensor_drift":
        window[:, 0] += 2.0 + ramp * random.uniform(5.0, 10.0)
        window[:, 1] -= 5.0 + ramp * random.uniform(8.0, 18.0)
        window[:, 2] *= np.linspace(1.0, random.uniform(0.08, 0.35), WINDOW_SIZE).astype(
            np.float32
        )

    noise = np.random.normal(
        0.0,
        [0.15, 0.4, max(light_scale * 0.01, 1.0)],
        window.shape,
    )

    window += noise.astype(np.float32)

    window[:, 0] = np.clip(window[:, 0], -40, 100)
    window[:, 1] = np.clip(window[:, 1], 0, 100)
    window[:, 2] = np.clip(window[:, 2], 0, None)

    return window, scenario


def main():
    random.seed(RANDOM_SEED)
    np.random.seed(RANDOM_SEED)

    raw_data, selected = load_raw_data()
    normal_windows = build_normal_windows(raw_data)

    normal_count = len(normal_windows)
    anomaly_count = int(normal_count * ANOMALY_RATIO / NORMAL_RATIO)

    light_scale = float(max(np.percentile(raw_data[:, 2], 90), 100.0))

    features = []
    labels = []
    scenarios = {}

    for window in normal_windows:
        features.append(extract_feature(window))
        labels.append(0)

    for _ in range(anomaly_count):
        base_window = random.choice(normal_windows)
        anomaly_window, scenario = make_anomaly_window(base_window, light_scale)

        features.append(extract_feature(anomaly_window))
        labels.append(1)

        scenarios[scenario] = scenarios.get(scenario, 0) + 1

    x = np.array(features, dtype=np.float32)
    y = np.array(labels, dtype=np.int64)

    indices = np.arange(len(y))
    np.random.shuffle(indices)

    x = x[indices]
    y = y[indices]

    np.savez(
        DATASET_PATH,
        X=x,
        y=y,
        feature_dim=np.array([FEATURE_DIM], dtype=np.int32),
        window_size=np.array([WINDOW_SIZE], dtype=np.int32),
    )

    summary = {
        "database": str(DB_PATH),
        "selected_table": selected["table"],
        "selected_columns": selected,
        "raw_rows": int(len(raw_data)),
        "window_size": WINDOW_SIZE,
        "feature_dim": FEATURE_DIM,
        "feature_schema": get_feature_description(),
        "normal_samples": int(np.sum(y == 0)),
        "anomaly_samples": int(np.sum(y == 1)),
        "total_samples": int(len(y)),
        "normal_ratio": float(np.mean(y == 0)),
        "anomaly_ratio": float(np.mean(y == 1)),
        "anomaly_scenarios": scenarios,
        "output": str(DATASET_PATH),
    }

    with open(SUMMARY_PATH, "w", encoding="utf-8") as f:
        json.dump(summary, f, ensure_ascii=False, indent=2)

    print("Dataset built.")
    print(f"Raw rows        : {len(raw_data)}")
    print(f"Normal samples  : {summary['normal_samples']}")
    print(f"Anomaly samples : {summary['anomaly_samples']}")
    print(f"Total samples   : {summary['total_samples']}")
    print(f"Feature dim     : {FEATURE_DIM}")
    print(f"Output          : {DATASET_PATH}")


if __name__ == "__main__":
    main()