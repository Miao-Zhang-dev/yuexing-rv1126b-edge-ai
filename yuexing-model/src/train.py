# src/train.py
import json
import struct
from pathlib import Path

import numpy as np
import torch
import torch.nn as nn
from sklearn.metrics import accuracy_score, confusion_matrix, f1_score, precision_score, recall_score
from sklearn.model_selection import train_test_split
from sklearn.neural_network import MLPClassifier
from sklearn.preprocessing import StandardScaler


ROOT_DIR = Path(__file__).resolve().parents[1]
DATASET_PATH = ROOT_DIR / "data" / "dataset.npz"
OUTPUT_DIR = ROOT_DIR / "output"

FEATURE_DIM = 84
WINDOW_SIZE = 10
HIDDEN_LAYERS = (64, 32, 16)
RANDOM_STATE = 42


class TorchMLP(nn.Module):
    def __init__(self):
        super().__init__()
        self.net = nn.Sequential(
            nn.Linear(FEATURE_DIM, 64),
            nn.ReLU(),
            nn.Linear(64, 32),
            nn.ReLU(),
            nn.Linear(32, 16),
            nn.ReLU(),
            nn.Linear(16, 1),
            nn.Sigmoid(),
        )

    def forward(self, x):
        return self.net(x)


def load_dataset(path):
    if not path.exists():
        raise FileNotFoundError(f"Dataset not found: {path}")

    data = np.load(path, allow_pickle=True)

    if "X" in data:
        x = data["X"]
    elif "features" in data:
        x = data["features"]
    else:
        raise KeyError("dataset.npz must contain X or features")

    if "y" in data:
        y = data["y"]
    elif "labels" in data:
        y = data["labels"]
    else:
        raise KeyError("dataset.npz must contain y or labels")

    x = x.astype(np.float32)
    y = y.astype(np.int64)

    if x.ndim != 2 or x.shape[1] != FEATURE_DIM:
        raise ValueError(f"Expected feature shape [N, {FEATURE_DIM}], got {x.shape}")

    return x, y


def save_scaler(scaler):
    np.savetxt(OUTPUT_DIR / "scaler_mean.txt", scaler.mean_.astype(np.float32), fmt="%.8f")
    np.savetxt(OUTPUT_DIR / "scaler_scale.txt", scaler.scale_.astype(np.float32), fmt="%.8f")


def save_mlp_weights(model):
    weights_path = OUTPUT_DIR / "mlp_weights.bin"

    with open(weights_path, "wb") as f:
        num_layers = len(model.coefs_)
        f.write(struct.pack("<i", num_layers))

        for weight, bias in zip(model.coefs_, model.intercepts_):
            weight = weight.astype(np.float32)
            bias = bias.astype(np.float32)

            in_features = weight.shape[0]
            out_features = weight.shape[1]

            f.write(struct.pack("<i", in_features))
            f.write(struct.pack("<i", out_features))
            f.write(weight.tobytes(order="C"))
            f.write(bias.tobytes(order="C"))


def copy_weights_to_torch(sklearn_model, torch_model):
    linear_layers = [m for m in torch_model.net if isinstance(m, nn.Linear)]

    with torch.no_grad():
        for layer, weight, bias in zip(
            linear_layers,
            sklearn_model.coefs_,
            sklearn_model.intercepts_,
        ):
            layer.weight.copy_(torch.tensor(weight.T, dtype=torch.float32))
            layer.bias.copy_(torch.tensor(bias, dtype=torch.float32))


def export_onnx(sklearn_model):
    torch_model = TorchMLP()
    copy_weights_to_torch(sklearn_model, torch_model)
    torch_model.eval()

    dummy_input = torch.randn(1, FEATURE_DIM, dtype=torch.float32)

    torch.onnx.export(
        torch_model,
        dummy_input,
        OUTPUT_DIR / "env_anomaly.onnx",
        input_names=["input"],
        output_names=["risk"],
        dynamic_axes=None,
        opset_version=11,
    )


def evaluate(model, x_test, y_test):
    y_pred = model.predict(x_test)
    y_prob = model.predict_proba(x_test)[:, 1]

    return {
        "accuracy": float(accuracy_score(y_test, y_pred)),
        "precision": float(precision_score(y_test, y_pred, zero_division=0)),
        "recall": float(recall_score(y_test, y_pred, zero_division=0)),
        "f1": float(f1_score(y_test, y_pred, zero_division=0)),
        "confusion_matrix": confusion_matrix(y_test, y_pred).tolist(),
        "risk_score_min": float(np.min(y_prob)),
        "risk_score_max": float(np.max(y_prob)),
        "risk_score_mean": float(np.mean(y_prob)),
    }


def save_manifest(train_count, test_count, metrics):
    manifest = {
        "model_name": "env_anomaly",
        "target_platform": "rv1126b",
        "feature_dim": FEATURE_DIM,
        "window_size": WINDOW_SIZE,
        "sensors": ["temperature", "humidity", "light"],
        "feature_input": "84-dim temporal environment feature",
        "model_type": "MLPClassifier",
        "hidden_layers": list(HIDDEN_LAYERS),
        "activation": "relu",
        "output": "risk score, 0 means normal, 1 means abnormal",
        "files": {
            "onnx": "env_anomaly.onnx",
            "rknn": "env_anomaly.rknn",
            "cpu_weights": "mlp_weights.bin",
            "scaler_mean": "scaler_mean.txt",
            "scaler_scale": "scaler_scale.txt",
        },
        "dataset": {
            "train_count": int(train_count),
            "test_count": int(test_count),
        },
        "metrics": metrics,
    }

    with open(OUTPUT_DIR / "model_manifest.json", "w", encoding="utf-8") as f:
        json.dump(manifest, f, ensure_ascii=False, indent=2)


def main():
    OUTPUT_DIR.mkdir(parents=True, exist_ok=True)

    x, y = load_dataset(DATASET_PATH)

    x_train, x_test, y_train, y_test = train_test_split(
        x,
        y,
        test_size=0.2,
        random_state=RANDOM_STATE,
        stratify=y,
    )

    scaler = StandardScaler()
    x_train = scaler.fit_transform(x_train).astype(np.float32)
    x_test = scaler.transform(x_test).astype(np.float32)

    model = MLPClassifier(
        hidden_layer_sizes=HIDDEN_LAYERS,
        activation="relu",
        solver="adam",
        alpha=1e-4,
        batch_size=32,
        learning_rate_init=1e-3,
        max_iter=800,
        random_state=RANDOM_STATE,
        early_stopping=True,
        validation_fraction=0.15,
        n_iter_no_change=30,
    )

    model.fit(x_train, y_train)

    metrics = evaluate(model, x_test, y_test)

    save_scaler(scaler)
    save_mlp_weights(model)
    export_onnx(model)
    save_manifest(len(x_train), len(x_test), metrics)

    with open(OUTPUT_DIR / "evaluation_report.json", "w", encoding="utf-8") as f:
        json.dump(metrics, f, ensure_ascii=False, indent=2)

    print("Training finished.")
    print(f"Accuracy : {metrics['accuracy']:.4f}")
    print(f"Precision: {metrics['precision']:.4f}")
    print(f"Recall   : {metrics['recall']:.4f}")
    print(f"F1       : {metrics['f1']:.4f}")
    print(f"Output   : {OUTPUT_DIR}")


if __name__ == "__main__":
    main()