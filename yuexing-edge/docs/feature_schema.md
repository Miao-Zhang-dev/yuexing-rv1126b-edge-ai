# 84 维时序特征契约

[TOC]

## 文档目的

本文档定义边缘 AI 模型的输入特征格式，是训练侧和板端共同遵守的模型契约。只要系统继续使用当前轻量级 MLP 环境异常检测方案，训练脚本和板端 `app/ai_predictor.c` 中的特征顺序必须保持一致。

该特征契约用于支撑环境异常趋势预测，使模型不仅关注当前采样值，也能利用短时间窗口内的变化速度、统计波动和趋势方向。

## 基本约定

| 项目 | 值 |
| --- | --- |
| 采样窗口 | 10 次采样 |
| 传感器数量 | 3 |
| 传感器顺序 | 温度、湿度、光照 |
| 输入维度 | 84 |
| 数据类型 | float32 |
| 标签定义 | 0 = 正常，1 = 异常 |

单个采样点的传感器顺序为：

```text
[temperature, humidity, light]
```

10 次采样按时间从旧到新排列：

```text
history[0] 是窗口内最早一次采样
history[9] 是窗口内最新一次采样
```

## 特征组成

| 特征块 | 区间 | 维度 | 说明 |
| --- | ---: | ---: | --- |
| 原始采样值 | 0-29 | 30 | 最近 10 次温度、湿度、光照原始数据 |
| 相邻差分 | 30-56 | 27 | 相邻采样点之间的变化量 |
| 统计特征 | 57-74 | 18 | 全窗口、前半窗口、后半窗口的均值和标准差 |
| 趋势斜率 | 75-83 | 9 | 全窗口、前半窗口、后半窗口的线性变化趋势 |

维度计算方式：

```text
10 * 3 + 9 * 3 + 3 * 3 * 2 + 3 * 3 = 84
```

## 特征展开顺序

### 原始采样值

```text
for i in 0..9:
  for sensor in [temperature, humidity, light]:
    append history[i][sensor]
```

该部分保留最近 10 次采样的完整环境状态，共 30 维。

### 相邻差分

```text
for i in 0..8:
  for sensor in [temperature, humidity, light]:
    append history[i + 1][sensor] - history[i][sensor]
```

该部分反映短时间变化速度，共 27 维。

### 统计特征

```text
for sensor in [temperature, humidity, light]:
  values = history[0..9][sensor]
  first_half = history[0..4][sensor]
  second_half = history[5..9][sensor]

  append mean(values)
  append std(values)
  append mean(first_half)
  append std(first_half)
  append mean(second_half)
  append std(second_half)
```

该部分反映完整窗口和两个半窗口内的稳定性、波动程度和阶段差异，共 18 维。

### 趋势斜率

```text
for sensor in [temperature, humidity, light]:
  values = history[0..9][sensor]
  first_half = history[0..4][sensor]
  second_half = history[5..9][sensor]

  append linear_regression_slope(values)
  append linear_regression_slope(first_half)
  append linear_regression_slope(second_half)
```

该部分反映温度、湿度、光照在完整窗口、前半窗口和后半窗口内的上升或下降趋势，共 9 维。

## 特征结构图

```mermaid
flowchart LR
  A["10 点历史窗口"] --> B["原始采样值 30 维"]
  A --> C["相邻差分 27 维"]
  A --> D["统计特征 18 维"]
  A --> E["趋势斜率 9 维"]
  B --> F["84 维模型输入"]
  C --> F
  D --> F
  E --> F
```

## 标准化参数

训练侧使用 `StandardScaler` 生成输入标准化参数：

```text
scaler_mean.txt
scaler_scale.txt
```

板端推理前应使用同一组参数对 84 维特征进行标准化。

| 文件 | 作用 |
| --- | --- |
| `scaler_mean.txt` | 训练阶段得到的 84 维均值 |
| `scaler_scale.txt` | 训练阶段得到的 84 维尺度 |
| `mlp_weights.bin` | CPU 后端推理权重 |
| `env_anomaly.rknn` | RKNN 格式模型文件 |
| `model_manifest.json` | 模型结构、输入维度和部署信息说明 |

如果 scaler 文件缺失，板端程序会进入自适应标准化模式，但正式演示和报告建议使用训练阶段导出的固定 scaler。这样可以保证训练侧和部署侧输入分布一致，实验结果更容易复现。

## 与系统预警机制的关系

84 维特征主要服务于 AI 趋势预测分支。系统最终告警并不只依赖 AI，而是综合：

```text
规则告警 + Z-Score 统计评分 + AI 趋势预测
```

其中：

| 分支 | 输入 |
| --- | --- |
| 规则告警 | 当前温度、湿度、光照及阈值 |
| Z-Score | 滑动窗口内的历史采样 |
| AI 趋势预测 | 84 维时序特征 |

这种设计兼顾了可解释性、实时性和复杂趋势识别能力。

## 一致性检查

| 位置 | 文件 |
| --- | --- |
| 训练侧特征实现 | `yuexing_model/src/feature_schema.py` |
| 训练侧数据集构建 | `yuexing_model/src/build_dataset.py` |
| 板端特征实现 | `yuexing_edge/app/ai_predictor.c` |
| 模型说明文件 | `yuexing_edge/model/model_manifest.json` |
| 文档说明 | `yuexing_edge/docs/feature_schema.md` |

修改特征逻辑时，必须同步更新以上文件，并重新执行：

```bash
cd ~/yuexing_model
python3 src/build_dataset.py
python3 src/train.py
python3 src/convert_rknn.py
```

随后将新的模型产物同步到板端：

```bash
scp output/env_anomaly.rknn \
    output/mlp_weights.bin \
    output/scaler_mean.txt \
    output/scaler_scale.txt \
    output/model_manifest.json \
    elf@192.168.137.2:/home/elf/yuexing-edge/model/
```

## 当前部署说明

当前项目最终演示采用 CPU 后端作为稳定运行方案：

```ini
[ai]
enable = 1
mode = cpu
model = ./model/env_anomaly.rknn
cpu_weights = ./model/mlp_weights.bin
```

说明：

```text
CPU 后端使用 mlp_weights.bin 进行推理
RKNN 模型文件保留用于 NPU 初始化验证和后续扩展
板端实测 CPU 单次推理耗时约 0.08 ms 至 0.31 ms
当前采样周期为 2 s，CPU 推理性能满足实时性要求
```
