# 模型训练与 RKNN 转换

[TOC]

## 文档目的

本文档说明本项目边缘 AI 模型的训练数据来源、特征构建方式、训练流程、模型转换方式和板端验证结果。

本项目的 AI 模型不在 RV1126B 板端实时训练，而是在训练侧环境中完成数据集构建、模型训练和格式转换，再部署到 RV1126B 板端进行推理。板端负责采集真实环境数据、保存历史记录、加载模型文件并参与融合预警。

## 训练侧定位

训练侧工程位于：

```text
~/yuexing-model
```

板端工程 `yuexing-edge` 不直接训练模型，只负责加载训练侧导出的模型产物并执行边缘推理。

更准确的项目表述是：

> 系统以 RV1126B 板端真实采集数据作为正常环境基线，并结合场景化构造异常数据训练轻量级神经网络，最终将模型产物部署到 RV1126B 板端运行，实现本地环境异常趋势检测。

## 为什么需要构造异常数据

环境安全预警系统中的真实异常事件通常是低频事件。在实际采集过程中，板端能够持续获得大量正常环境数据，但异常样本数量较少。如果直接使用原始板端数据训练模型，会出现类别不平衡问题，导致模型对异常类别学习不足，进而影响异常趋势识别能力。

因此，本项目采用混合训练数据集：

| 数据类型 | 来源 | 作用 |
| --- | --- | --- |
| 真实采集数据 | RV1126B 板端运行过程中采集的温度、湿度、光照数据 | 建立正常环境基线，保留真实传感器噪声和采样特征 |
| 场景化构造异常数据 | 基于真实采集窗口和应用场景构造的异常样本 | 补充异常类别，覆盖真实采集中较难出现的异常情况 |

这种方式不是随机生成孤立数据点，而是在真实采集窗口基础上加入符合环境变化逻辑的扰动，并通过板端可控扰动实验验证模型响应是否符合预期。

## 异常数据构造方式

构造异常数据主要覆盖以下场景：

| 异常类型 | 示例 | 对应场景 |
| --- | --- | --- |
| 温度持续升高 | 温度连续上升但未立即超过阈值 | 空调故障、设备发热 |
| 温度持续下降 | 温度短时间内持续降低 | 通风异常、冷源接近 |
| 湿度持续升高 | 湿度逐步接近或超过上限 | 潮湿环境、水汽积聚 |
| 湿度持续下降 | 湿度持续低于正常范围 | 干燥环境、通风过强 |
| 光照突增 | 光照短时间明显增强 | 强光照射、照明异常 |
| 光照下降 | 光照被遮挡或快速降低 | 遮挡、设备外壳覆盖 |
| 多传感器漂移 | 温度、湿度、光照同时变化 | 工业现场或园区环境综合异常 |

构造异常数据遵守以下原则：

1. 数值范围符合传感器实际测量范围。
2. 异常变化符合物理常识和应用场景。
3. 不只构造单点越界，也构造连续变化趋势。
4. 保留一定正常波动，避免模型只学习简单阈值。
5. 最终通过板端实际扰动实验验证模型输出。

## 数据集构建

训练脚本读取 SQLite 数据库中的历史环境数据，并自动识别温度、湿度、光照字段。真实采集数据主要作为正常样本，构造异常数据用于补充异常样本。

当前数据集由以下命令生成：

```bash
cd ~/yuexing-model
python3 src/build_dataset.py
```

当前数据集统计结果如下：

| 项目 | 数值 |
| --- | ---: |
| 原始采集数据 | 2820 条 |
| 正常样本 | 2811 条 |
| 构造异常样本 | 1513 条 |
| 总样本数 | 4324 条 |
| 特征维度 | 84 |
| 正常样本占比 | 约 65% |
| 异常样本占比 | 约 35% |

数据集生成后输出：

```text
data/dataset.npz
data/dataset_summary.json
```

## 特征工程

模型输入为 84 维 float32 时序特征，基于连续 10 次采样构建。

| 特征类型 | 维度 | 作用 |
| --- | ---: | --- |
| 原始采样值 | 30 | 保留最近 10 次温度、湿度、光照状态 |
| 相邻差分 | 27 | 表示短时间变化速度 |
| 统计特征 | 18 | 表示全窗口、前半窗口和后半窗口的统计波动 |
| 趋势斜率 | 9 | 表示全窗口、前半窗口和后半窗口的变化趋势 |

维度计算方式：

```text
10 * 3 + 9 * 3 + 3 * 3 * 2 + 3 * 3 = 84
```

详细输入契约见：

```text
docs/feature_schema.md
```

训练侧和板端必须保持完全相同的特征顺序，否则模型虽然可以运行，但输出含义会失真。

## 训练流程

```mermaid
flowchart LR
  A["板端真实采集数据 env.db"] --> B["正常环境基线"]
  C["场景化构造异常数据"] --> D["异常样本补充"]
  B --> E["混合训练数据集 dataset.npz"]
  D --> E
  E --> F["10 点滑动窗口"]
  F --> G["84 维时序特征"]
  G --> H["StandardScaler 标准化"]
  H --> I["MLP 模型训练"]
  I --> J["模型评估"]
  I --> K["ONNX 导出"]
  K --> L["RKNN 转换"]
  I --> M["CPU 权重导出"]
  H --> N["scaler 参数导出"]
  L --> O["RKNN 模型文件"]
  M --> P["CPU 推理权重"]
```

## 当前训练配置

| 项目 | 值 |
| --- | ---: |
| 原始采集数据 | 2820 条 |
| 数据集总样本 | 4324 |
| 正常样本 | 2811 |
| 异常样本 | 1513 |
| 测试集比例 | 20% |
| 特征维度 | 84 |
| 输入窗口 | 10 次采样 |
| 模型结构 | 84-64-32-16-1 |
| 模型类型 | MLP |
| 标准化方法 | StandardScaler |
| 随机种子 | 42 |

## 模型训练

执行训练命令：

```bash
cd ~/yuexing-model
python3 src/train.py
```

训练完成后输出：

```text
Training finished.
Accuracy : 0.9815
Precision: 0.9736
Recall   : 0.9736
F1       : 0.9736
Output   : /home/elf/yuexing_model/output
```

当前模型测试结果如下：

| 指标 | 数值 |
| --- | ---: |
| Accuracy | 0.9815 |
| Precision | 0.9736 |
| Recall | 0.9736 |
| F1 Score | 0.9736 |

结果表明，模型在测试集上能够较好地区分正常样本和异常样本，具备部署到板端进行实时异常检测的可行性。

## RKNN 转换

本项目使用 RKNN-Toolkit2 将 ONNX 模型转换为 RV1126B 可加载的 RKNN 模型。

当前工具链版本：

```text
RKNN-Toolkit2 2.3.2
target_platform = rv1126b
```

执行转换命令：

```bash
cd ~/yuexing-model
python3 src/convert_rknn.py
```

转换成功后输出：

```text
RKNN conversion finished.
Input : /home/elf/yuexing_model/output/env_anomaly.onnx
Output: /home/elf/yuexing_model/output/env_anomaly.rknn
```

转换日志显示主要计算层可映射到 NPU：

```text
ConvRelu     FLOAT16  NPU
ConvSigmoid  FLOAT16  NPU
```

## 模型输出文件

训练和转换完成后，`output/` 目录建议保留以下文件：

```text
output/
├── env_anomaly.onnx
├── env_anomaly.rknn
├── mlp_weights.bin
├── scaler_mean.txt
├── scaler_scale.txt
├── model_manifest.json
└── evaluation_report.json
```

板端部署目录建议为：

```text
model/
├── env_anomaly.rknn
├── mlp_weights.bin
├── scaler_mean.txt
├── scaler_scale.txt
├── model_manifest.json
└── evaluation_report.json
```

各文件作用如下：

| 文件 | 作用 |
| --- | --- |
| `env_anomaly.onnx` | ONNX 格式模型，用于 RKNN 转换 |
| `env_anomaly.rknn` | RKNN 格式模型文件 |
| `mlp_weights.bin` | CPU 后端推理权重 |
| `scaler_mean.txt` | 训练阶段得到的 84 维均值 |
| `scaler_scale.txt` | 训练阶段得到的 84 维尺度 |
| `model_manifest.json` | 模型结构、输入维度和部署信息说明 |
| `evaluation_report.json` | 模型评估结果记录 |

## 板端部署

将模型产物复制到 RV1126B 板端：

```bash
cd ~/yuexing-model

scp output/env_anomaly.rknn \
    output/mlp_weights.bin \
    output/scaler_mean.txt \
    output/scaler_scale.txt \
    output/model_manifest.json \
    output/evaluation_report.json \
    elf@192.168.137.2:/home/elf/yuexing-edge/model/
```

板端 `config.ini` 推荐配置如下：

```ini
[ai]
enable = 1
mode = cpu
model = ./model/env_anomaly.rknn
cpu_weights = ./model/mlp_weights.bin
```

## 板端验证结果

板端运行后，CPU 后端日志示例如下：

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

板端实测 CPU 推理耗时：

```text
0.08 ms - 0.31 ms
```

当前采样周期为：

```text
2000 ms
```

因此，CPU 后端推理耗时远小于采样周期，能够满足实时环境异常检测需求。

## NPU 后端说明

系统保留 NPU 后端和 RKNN 模型文件，并已完成以下验证：

```text
RKNN 模型成功生成
RV1126B 板端可加载 env_anomaly.rknn
NPU 后端可初始化
NPU 推理接口可运行
```

由于当前模型为轻量级 MLP，CPU 后端已经能够在 0.5 ms 内完成推理。为了保证比赛演示稳定性，最终演示采用 CPU 后端作为默认运行方案，同时保留 RKNN/NPU 后端作为后续扩展更复杂模型的接口。

> 系统支持 CPU 和 NPU 双后端推理，并完成 RKNN 模型转换与 RV1126B 板端 NPU 初始化验证。考虑到当前模型规模较小，CPU 后端实测单次推理耗时低于 0.5 ms，已经满足 2 s 采样周期下的实时检测需求，因此最终演示采用 CPU 后端作为稳定运行方案，同时保留 NPU 后端用于后续模型扩展。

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

| 分支 | 作用 |
| --- | --- |
| 规则告警 | 负责明确阈值越界 |
| Z-Score | 负责短时统计波动 |
| AI 模型 | 负责趋势异常和复杂变化 |

这种设计比单一固定阈值更灵活，也比单独 AI 判断更稳定，适合边缘环境监测场景。

## 板端验证建议

为了证明模型不是只在训练集上有效，在板端进行可控扰动实验。

| 实验 | 目的 | 记录内容 |
| --- | --- | --- |
| 正常环境连续运行 | 验证稳定性 | 运行时长、采样条数、误报次数 |
| 温度异常实验 | 验证趋势预警 | 起始温度、最高温度、首次告警时间 |
| 湿度扰动实验 | 验证多传感器融合 | 湿度变化范围、融合分数变化 |
| 光照异常实验 | 验证传感器有效性 | lux 变化范围、响应时间 |
| CPU 推理耗时实验 | 验证实时性 | 平均推理耗时、最大推理耗时 |
| 断网恢复实验 | 验证网关可靠性 | 断网期间数据量、恢复后补发结果 |

## 答辩说明

“异常数据是不是自己构造的？”

> 环境异常在真实运行中属于低频事件，板端长期采集主要得到正常数据。如果完全依赖真实异常，会造成类别不平衡。因此我们使用板端真实数据建立正常环境基线，并根据温度升高、湿度突变、光照异常等实际场景构造异常样本。构造数据不是随机生成，而是基于传感器物理范围和应用场景设计。最终我们通过板端扰动实验验证模型输出和融合告警是否符合预期。

“为什么最终演示使用 CPU 推理？”

> 本项目使用的是轻量级 MLP 时序异常检测模型，输入为 84 维特征，模型规模较小。板端实测 CPU 单次推理耗时约 0.08 ms 至 0.31 ms，远小于 2 s 的采样周期，已经满足实时性要求。系统同时保留 RKNN 模型和 NPU 后端，后续如果扩展更复杂模型，可以直接复用当前双后端推理框架。
