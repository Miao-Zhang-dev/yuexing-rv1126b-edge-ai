# src/convert_rknn.py
from pathlib import Path

from rknn.api import RKNN


ROOT_DIR = Path(__file__).resolve().parents[1]
OUTPUT_DIR = ROOT_DIR / "output"

ONNX_MODEL = OUTPUT_DIR / "env_anomaly.onnx"
RKNN_MODEL = OUTPUT_DIR / "env_anomaly.rknn"

TARGET_PLATFORM = "rv1126b"
DO_QUANTIZATION = False


def main():
    if not ONNX_MODEL.exists():
        raise FileNotFoundError(f"ONNX model not found: {ONNX_MODEL}")

    rknn = RKNN(verbose=True)

    print("--> Config RKNN")
    ret = rknn.config(
        target_platform=TARGET_PLATFORM,
        mean_values=None,
        std_values=None,
        optimization_level=3,
    )
    if ret != 0:
        raise RuntimeError("RKNN config failed")

    print("--> Load ONNX")
    ret = rknn.load_onnx(model=str(ONNX_MODEL))
    if ret != 0:
        raise RuntimeError("Load ONNX failed")

    print("--> Build RKNN")
    ret = rknn.build(do_quantization=DO_QUANTIZATION)
    if ret != 0:
        raise RuntimeError("Build RKNN failed")

    print("--> Export RKNN")
    ret = rknn.export_rknn(str(RKNN_MODEL))
    if ret != 0:
        raise RuntimeError("Export RKNN failed")

    rknn.release()

    print("RKNN conversion finished.")
    print(f"Input : {ONNX_MODEL}")
    print(f"Output: {RKNN_MODEL}")


if __name__ == "__main__":
    main()