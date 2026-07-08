# yuexing-model

## 项目简介

`yuexing-model` 是智能环境监测与边缘 AI 网关系统的模型训练工程，用于完成环境异常检测模型的数据集构建、模型训练、模型导出和 RKNN 转换。

该工程服务于板端项目 `yuexing-edge`。训练完成后，最终产物会部署到瑞芯微 RV1126B 开发板，用于温湿度、光照等环境数据的本地异常趋势判断。

本工程采用真实采集数据与构造异常数据结合的方式构建训练集，输入为 84 维时序特征，模型采用轻量级 MLP 结构，适合在资源受限的边缘设备上运行。

## 目录结构

```text
yuexing-model/
├── README.md
├── data/
│   ├── env.db
│   ├── dataset.npz
│   └── dataset_summary.json
├── src/
│   ├── feature_schema.py
│   ├── build_dataset.py
│   ├── train.py
│   └── convert_rknn.py
├── output/
│   ├── env_anomaly.onnx
│   ├── env_anomaly.rknn
│   ├── mlp_weights.bin
│   ├── scaler_mean.txt
│   ├── scaler_scale.txt
│   ├── model_manifest.json
│   └── evaluation_report.json
└── docs/
    └── model_training.md
```

## 文件说明

| 文件 | 说明 |
| --- | --- |
| `data/env.db` | 板端采集得到的原始环境数据 |
| `src/feature_schema.py` | 84 维时序特征定义 |
| `src/build_dataset.py` | 构建训练数据集 |
| `src/train.py` | 训练 MLP 异常检测模型 |
| `src/convert_rknn.py` | 将 ONNX 模型转换为 RKNN 模型 |
| `output/env_anomaly.onnx` | ONNX 格式模型 |
| `output/env_anomaly.rknn` | RV1126B 可加载的 RKNN 模型 |
| `output/mlp_weights.bin` | 板端 CPU 推理使用的 MLP 权重 |
| `output/scaler_mean.txt` | 标准化均值参数 |
| `output/scaler_scale.txt` | 标准化尺度参数 |
| `output/model_manifest.json` | 模型部署说明文件 |
| `output/evaluation_report.json` | 模型测试结果 |

## 特征设计

模型输入为 84 维时序特征，基于连续 10 次采样数据构建。

每次采样包含 3 个传感器数据：

```text
temperature
humidity
light
```

84 维特征组成如下：

| 特征类型 | 维度 | 说明 |
| --- | ---: | --- |
| 原始采样值 | 30 | 10 次采样 x 3 个传感器 |
| 相邻差分 | 27 | 9 组差分 x 3 个传感器 |
| 统计特征 | 18 | 均值、标准差等窗口统计量 |
| 趋势斜率 | 9 | 全窗口、前半窗口、后半窗口趋势 |
| 合计 | 84 | 模型输入维度 |

特征定义统一放在：

```text
src/feature_schema.py
```

板端 `yuexing-edge` 中的特征构造逻辑应与该文件保持一致。

## 数据集构建方法

本工程采用混合数据集方案：

```text
真实采集数据 + 构造异常数据
```

其中，真实采集数据主要作为正常环境基线，构造异常数据用于补充实际采集中难以覆盖的异常场景。

当前数据集统计结果如下：

| 项目 | 数量 |
| --- | ---: |
| 原始采集数据 | 2820 条 |
| 正常样本 | 2811 条 |
| 构造异常样本 | 1513 条 |
| 总样本数 | 4324 条 |
| 特征维度 | 84 |

构造异常场景包括：

```text
temperature_rise
temperature_drop
humidity_rise
humidity_drop
light_spike
light_drop
multi_sensor_drift
```

## 训练结果

当前模型训练结果如下：

| 指标 | 数值 |
| --- | ---: |
| Accuracy | 0.9815 |
| Precision | 0.9736 |
| Recall | 0.9736 |
| F1 Score | 0.9736 |

该结果说明模型能够较好地区分正常环境变化和异常趋势变化，可用于板端边缘 AI 异常检测。

## 使用方法

进入工程目录：

```bash
cd ~/yuexing-model
```

构建数据集：

```bash
python3 src/build_dataset.py
```

训练模型：

```bash
python3 src/train.py
```

转换 RKNN 模型：

```bash
python3 src/convert_rknn.py
```

训练和转换完成后，最终文件位于：

```text
output/
```

## 部署到板端

将模型文件复制到 RV1126B 板端：

```bash
scp output/env_anomaly.rknn \
    output/mlp_weights.bin \
    output/scaler_mean.txt \
    output/scaler_scale.txt \
    output/model_manifest.json \
    elf@192.168.137.2:/home/elf/yuexing_edge/model/
```

板端 `config.ini` 推荐配置如下：

```ini
[ai]
enable = 1
mode = cpu
model = ./model/env_anomaly.rknn
cpu_weights = ./model/mlp_weights.bin
```

当前工程已完成 RKNN 模型转换和 NPU 初始化验证。考虑到本项目采用轻量级 MLP 模型，CPU 后端单次推理耗时实测低于 0.5 ms，已经满足 2 s 采样周期下的实时检测需求，因此最终演示采用 CPU 后端作为稳定运行方案，同时保留 NPU 后端用于后续模型扩展。

## 板端验证结果

板端运行后，日志应出现以下信息：

```text
Scaler loaded from ./model (file mode)
CPU MLP loaded: 4 layers
AI predictor ready: mode=CPU feature_dim=84
AI thread started (CPU, 84-dim features)
```

异常变化阶段可观察到 AI 风险分数明显升高，例如：

```text
AI(CPU): risk=0.748 alarm=1
AI(CPU): risk=0.862 alarm=1
AI(CPU): risk=0.980 alarm=1
```

说明模型在板端能够对异常趋势做出有效响应。

## 工程定位

`yuexing-model` 只负责模型训练和导出，不包含板端业务逻辑。

板端采集、Web 服务、MQTT 通信、SQLite 缓存、告警融合等功能位于：

```text
yuexing-edge
```
