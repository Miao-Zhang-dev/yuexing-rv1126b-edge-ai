# 基于 RV1126B 的智能环境监测与边缘 AI 网关

本项目面向边缘人工智能应用方向，基于瑞芯微 RV1126B 平台实现了一套智能环境监测与边缘 AI 网关系统。系统通过温湿度传感器和光照传感器采集现场环境数据，在板端完成数据存储、AI 推理、融合预警、Web 可视化、MQTT 通信和蜂鸣器告警。

项目采用全 C 语言实现板端核心程序，AI 模型使用连续 10 次采样构建 84 维时序特征，并结合规则阈值、Z-Score 统计检测和轻量级 MLP 模型形成融合预警机制。模型训练完成后导出 CPU 推理权重、标准化参数和 RKNN 模型文件，可部署到 RV1126B 板端运行。

## 项目特点

- 基于 ELF-RV1126B / Rockchip RV1126B 开发板
- 支持温度、湿度、光照多传感器采集
- 支持 84 维时序特征构建与环境异常趋势识别
- 支持规则阈值、Z-Score 和 AI 推理融合预警
- 支持 CPU 推理与 RKNN/NPU 模型部署路径
- 支持 SQLite 本地数据存储
- 支持 MQTT 数据上报和远程指令下发
- 支持浏览器访问 Web 实时仪表盘
- 支持蜂鸣器现场告警

## 目录结构

```text
.
├── yuexing-edge/      # RV1126B 板端 C 语言工程
└── yuexing-model/     # AI 模型训练与导出工程
```

## 板端工程

`yuexing-edge` 是运行在 RV1126B 开发板上的主程序工程，主要包括：

```text
yuexing-edge/
├── app/        # 业务逻辑、Web 服务、AI 推理、融合预警
├── drivers/    # 传感器和蜂鸣器驱动
├── include/    # 头文件
├── config/     # 配置文件和 systemd 服务文件
├── docs/       # 部署、架构、测试说明
├── model/      # 板端模型文件
└── Makefile
```

## 模型训练工程

`yuexing-model` 用于构建训练数据、训练轻量级 MLP 模型并导出部署文件：

```text
yuexing-model/
├── data/       # 训练数据
├── src/        # 数据构建、模型训练、RKNN 转换脚本
├── output/     # 模型产物
└── docs/       # 模型训练说明
```

## 模型文件

板端模型目录建议包含：

```text
model/
├── env_anomaly.rknn
├── mlp_weights.bin
├── scaler_mean.txt
├── scaler_scale.txt
└── model_manifest.json
```

其中：

- `env_anomaly.rknn`：RKNN/NPU 部署模型
- `mlp_weights.bin`：CPU 推理权重
- `scaler_mean.txt`：输入特征标准化均值
- `scaler_scale.txt`：输入特征标准化尺度
- `model_manifest.json`：模型版本和输入维度说明

## 编译与运行

在 RV1126B 板端进入工程目录：

```bash
cd ~/yuexing-edge
make clean
make
```

运行主程序：

```bash
sudo ./yuexing-edge
```

如需使用守护进程方式运行，可参考：

```bash
sudo ./yuexing-edge -d
```

## Web 访问

程序运行后，可在同一局域网下通过浏览器访问：

```text
http://<板端IP>:8080
```

页面可查看实时温度、湿度、光照、AI 风险分数、融合预警状态和历史事件。

## AI 特征说明

模型输入为 84 维时序特征，由连续 10 次采样构建：

```text
温度、湿度、光照 × 10 次采样
原始值 + 相邻差分 + 多窗口统计量 + 趋势斜率
```

训练侧和板端推理侧必须保持相同的特征顺序和标准化参数。

## 实验结果

模型训练结果：

```text
Accuracy : 0.9815
Precision: 0.9736
Recall   : 0.9736
F1 Score : 0.9736
```

板端测试中，系统能够完成环境采集、本地存储、AI 推理、融合预警、Web 展示和 MQTT 通信等功能。轻量级模型在板端推理耗时远小于系统采样周期，满足实时环境监测需求。

## 开源说明

本仓库为项目开源版本，已移除运行日志、数据库文件、临时文件和个人身份相关信息。实际部署时请根据硬件连接、传感器地址和网络环境修改配置文件。