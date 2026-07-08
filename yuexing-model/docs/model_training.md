# 模型训练说明

## 训练目标

本项目面向智慧园区、工业现场和农业大棚等环境监测场景，目标是在 RV1126B 边缘设备上实现本地环境异常趋势检测。

传统环境监测系统多依赖固定阈值告警，能够识别明确越界情况，但对温湿度和光照的变化趋势、短时波动和多传感器联合异常识别能力有限。因此，本项目在规则告警基础上加入轻量级 AI 模型，用于补充趋势异常判断能力。

模型训练目标如下：

```text
输入：连续 10 次环境采样数据构成的 84 维时序特征
输出：环境异常风险分数
范围：0 到 1
含义：数值越高，表示异常风险越高
```

## 数据来源

训练数据由两部分组成：

```text
真实采集数据
构造异常数据
```

真实采集数据来自 RV1126B 板端运行过程中的环境传感器记录，主要反映系统实际部署环境下的正常变化范围。

构造异常数据基于真实数据窗口生成，用于补充实际采集中难以覆盖的异常情况，例如温度快速升高、湿度快速下降、光照突变和多传感器联合漂移。

这种方式兼顾了真实性和异常覆盖度，避免完全使用构造数据导致模型脱离实际场景，也避免只使用采集数据导致异常样本不足。

## 数据集统计

当前数据集构建结果如下：

| 项目 | 数量 |
| --- | ---: |
| 原始采集数据 | 2820 条 |
| 正常样本 | 2811 条 |
| 构造异常样本 | 1513 条 |
| 总样本数 | 4324 条 |
| 特征维度 | 84 |

正常样本和异常样本比例约为：

```text
正常样本：65%
异常样本：35%
```

该比例能够保证模型学习到正常环境基线，同时具备对异常趋势的识别能力。

## 异常构造场景

构造异常样本不是随机生成孤立数据点，而是在真实采集窗口的基础上加入符合环境变化逻辑的扰动。

主要异常类型如下：

| 异常类型 | 说明 |
| --- | --- |
| `temperature_rise` | 温度持续升高 |
| `temperature_drop` | 温度持续下降 |
| `humidity_rise` | 湿度持续升高 |
| `humidity_drop` | 湿度持续下降 |
| `light_spike` | 光照突然增强 |
| `light_drop` | 光照快速下降 |
| `multi_sensor_drift` | 温度、湿度、光照同时发生趋势漂移 |

这些异常场景覆盖了环境监测中常见的趋势异常和突变异常，可用于训练模型识别单传感器异常和多传感器联合异常。

## 特征工程

模型使用 84 维时序特征，特征定义统一维护在：

```text
src/feature_schema.py
```

每个样本窗口包含连续 10 次采样，每次采样包含：

```text
temperature
humidity
light
```

特征组成如下：

| 特征类型 | 维度 | 说明 |
| --- | ---: | --- |
| 原始采样值 | 30 | 保留 10 次采样的原始传感器数据 |
| 相邻差分 | 27 | 描述相邻时刻之间的变化幅度 |
| 统计特征 | 18 | 描述窗口内均值和波动情况 |
| 趋势斜率 | 9 | 描述全窗口、前半窗口、后半窗口的变化趋势 |
| 合计 | 84 | 模型输入 |

这种设计使模型不仅能看到当前环境值，还能看到环境变化过程，从而增强对趋势异常的判断能力。

## 模型结构

模型采用轻量级 MLP 结构：

```text
Input: 84
Hidden Layer 1: 64
Hidden Layer 2: 32
Hidden Layer 3: 16
Output: 1
```

输出层为单个异常风险分数。训练侧通过 PyTorch 导出 ONNX 模型，板端 CPU 后端使用导出的 `mlp_weights.bin` 进行前向推理。

选择 MLP 的原因如下：

```text
输入特征维度较低
模型结构简单
推理速度快
板端部署容易
适合环境时序异常检测任务
```

## 训练流程

完整训练流程如下：

```text
data/env.db
→ src/build_dataset.py
→ data/dataset.npz
→ src/train.py
→ output/mlp_weights.bin
→ output/env_anomaly.onnx
→ src/convert_rknn.py
→ output/env_anomaly.rknn
```

执行命令如下：

```bash
cd ~/yuexing-model
python3 src/build_dataset.py
python3 src/train.py
python3 src/convert_rknn.py
```

## 输出文件

训练完成后，`output/` 目录生成以下文件：

| 文件 | 用途 |
| --- | --- |
| `env_anomaly.onnx` | ONNX 格式模型 |
| `env_anomaly.rknn` | RV1126B RKNN 模型 |
| `mlp_weights.bin` | 板端 CPU 推理权重 |
| `scaler_mean.txt` | 标准化均值 |
| `scaler_scale.txt` | 标准化尺度 |
| `model_manifest.json` | 模型信息说明 |
| `evaluation_report.json` | 模型评估结果 |

其中，板端实际部署至少需要：

```text
env_anomaly.rknn
mlp_weights.bin
scaler_mean.txt
scaler_scale.txt
model_manifest.json
```

## 训练结果

当前模型测试结果如下：

| 指标 | 数值 |
| --- | ---: |
| Accuracy | 0.9815 |
| Precision | 0.9736 |
| Recall | 0.9736 |
| F1 Score | 0.9736 |

结果表明，模型在测试集上能够较好地区分正常样本和异常样本，具备部署到板端进行实时异常检测的可行性。

## 板端部署策略

系统支持 CPU 和 NPU 两种推理后端。

当前工程已经完成 RKNN 模型转换，并在 RV1126B 上完成 NPU 初始化验证。由于本项目采用轻量级 MLP 模型，CPU 后端实测单次推理耗时低于 0.5 ms，远小于 2 s 的采样周期，因此最终演示采用 CPU 后端作为稳定运行方案。

推荐板端配置如下：

```ini
[ai]
enable = 1
mode = cpu
model = ./model/env_anomaly.rknn
cpu_weights = ./model/mlp_weights.bin
```

这种配置可以保证演示稳定，同时保留 RKNN 模型文件和 NPU 后端接口，便于后续扩展更复杂模型。

## 板端实测结果

板端 CPU 后端运行日志示例如下：

```text
Scaler loaded from ./model (file mode)
CPU MLP loaded: 4 layers
AI predictor ready: mode=CPU feature_dim=84
AI thread started (CPU, 84-dim features)
```

异常变化阶段，AI 风险分数明显升高：

```text
AI(CPU): risk=0.748 alarm=1
AI(CPU): risk=0.862 alarm=1
AI(CPU): risk=0.980 alarm=1
```

实测推理耗时：

```text
0.08 ms - 0.31 ms
```

说明该模型可以在 RV1126B 板端实现实时推理。

## 与规则告警的关系

AI 模型并不是替代规则告警，而是作为规则告警的补充。

系统最终采用融合告警机制：

```text
规则告警
Z-Score 统计检测
AI 异常风险
```

三者共同参与最终风险判断。

其中：

```text
规则告警负责明确阈值越界
Z-Score 负责短时统计波动
AI 模型负责趋势异常和复杂变化
```
