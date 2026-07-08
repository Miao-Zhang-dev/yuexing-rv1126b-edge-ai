# 系统架构

[TOC]

## 架构定位

本系统是一套基于瑞芯微 RV1126B 的智能环境监测与边缘 AI 网关。系统面向智慧园区、工业现场、农业大棚等物联网场景，在板端完成环境数据采集、本地存储、边缘 AI 推理、融合预警、MQTT 通信和 Web 实时展示。

系统设计重点是减少对云端实时处理的依赖，使设备在网络异常时仍能完成本地监测、异常判断和数据留存。

## 总体架构

```mermaid
flowchart TB
  subgraph Sensor["传感器层"]
    S1["SHT30 温湿度传感器"]
    S2["BH1750 光照传感器"]
  end

  subgraph Edge["RV1126B 边缘网关"]
    C["采集线程"]
    DB["SQLite 本地数据库"]
    R["ringbuf 数据队列"]
    M["主循环"]
    AI["AI 推理线程"]
    F["融合预警引擎"]
    W["纯 C Web 服务器"]
    MQ["MQTT 通信模块"]
    B["蜂鸣器告警"]
    L["日志系统"]
    WD["看门狗线程"]
  end

  subgraph Model["边缘 AI 推理"]
    NPU["RKNN / NPU 推理"]
    CPU["CPU MLP 降级推理"]
  end

  subgraph Cloud["远程平台"]
    Broker["MQTT Broker"]
    Remote["远程指令 / 数据查看"]
  end

  S1 --> C
  S2 --> C
  C --> DB
  C --> R
  R --> M
  M --> AI
  AI --> NPU
  AI --> CPU
  NPU --> F
  CPU --> F
  M --> F
  F --> W
  F --> MQ
  F --> B
  F --> L
  WD --> M
  MQ --> Broker
  Broker --> Remote
```

## 模块划分

| 模块 | 文件 | 主要职责 |
| --- | --- | --- |
| 主控模块 | `app/main.c` | 初始化系统资源，创建线程，调度采集、推理、告警和通信流程 |
| 传感器驱动 | `drivers/sht30.c`, `drivers/bh1750.c` | 通过 I2C 读取温湿度和光照数据 |
| 数据队列 | `app/ringbuf.c` | 在采集线程和主循环之间传递采样数据 |
| 数据库模块 | `app/database.c` | 使用 SQLite 保存历史环境数据 |
| AI 推理模块 | `app/ai_predictor.c` | 构建 84 维时序特征，执行 NPU 或 CPU 推理 |
| 融合预警模块 | `app/fusion_engine.c` | 融合规则告警、统计评分和 AI 预测结果 |
| MQTT 模块 | `app/mqtt_client.c` | 上报环境数据，支持远程通信和断网缓存补发 |
| Web 模块 | `app/web_server.c` | 提供浏览器实时仪表盘和状态接口 |
| 告警模块 | `app/alarm.c`, `drivers/buzzer.c` | 根据风险等级触发本地蜂鸣器告警 |
| 看门狗模块 | `app/watchdog.c` | 监控关键线程，提升长期运行可靠性 |
| 日志模块 | `app/logger.c` | 记录运行状态、异常事件和调试信息 |

## 线程模型

| 线程 | 主要职责 | 设计目的 |
| --- | --- | --- |
| 主线程 | 系统初始化、消费采集队列、调用融合引擎 | 保持系统主流程可控 |
| 采集线程 | 周期性读取温湿度和光照数据 | 避免传感器读取阻塞主流程 |
| AI 线程 | 维护滑动窗口，构建特征并推理 | 将模型推理与采集解耦 |
| Web 线程 | 提供实时仪表盘和接口 | 支持手机和电脑浏览器访问 |
| 看门狗线程 | 监控关键线程活跃状态 | 提升系统稳定性 |

## 数据流

```mermaid
sequenceDiagram
  participant Sensor as 传感器
  participant Collector as 采集线程
  participant DB as SQLite
  participant Main as 主循环
  participant AI as AI线程
  participant Fusion as 融合预警
  participant Web as Web仪表盘
  participant MQTT as MQTT模块
  participant Alarm as 本地告警

  Sensor->>Collector: 温度 / 湿度 / 光照
  Collector->>DB: 写入历史数据
  Collector->>Main: ringbuf 推送采样
  Main->>AI: 更新最新环境数据
  AI->>AI: 构建 84 维时序特征
  AI->>Fusion: 输出 AI 异常概率
  Main->>Fusion: 输入当前采样数据
  Fusion->>Alarm: 触发蜂鸣器告警
  Fusion->>Web: 更新实时状态
  Fusion->>MQTT: 上报告警和环境数据
```

## 融合预警机制

系统整体采用“规则告警 + AI 趋势预测”的双模预警机制，并在融合引擎中引入 Z-Score 统计评分作为辅助风险因子。

| 分支 | 作用 | 优势 |
| --- | --- | --- |
| 规则告警 | 判断温度、湿度、光照是否超过设定阈值 | 响应快、解释性强 |
| Z-Score 统计评分 | 判断当前数据相对历史窗口是否异常偏离 | 能发现突变和相对异常 |
| AI 趋势预测 | 基于 84 维时序特征识别复杂变化趋势 | 能处理多传感器组合异常 |
| 融合输出 | 输出最终风险分数和告警结果 | 降低单一方法误判风险 |

当前融合权重：

| 分支 | 权重 |
| --- | ---: |
| 规则告警 | 0.2 |
| Z-Score | 0.3 |
| AI 模型 | 0.5 |
| 告警阈值 | 0.5 |

如果 AI 模型不可用，系统会将 AI 权重重新分配给规则和 Z-Score 分支，保证系统仍可独立运行。

## 模型部署关系

```mermaid
flowchart LR
  A["板端历史环境数据"] --> B["训练侧构建 84 维特征"]
  B --> C["轻量级 MLP 训练"]
  C --> D["ONNX 导出"]
  D --> E["RKNN 转换"]
  C --> F["CPU 权重导出"]
  B --> G["标准化参数导出"]
  E --> H["板端 NPU 推理"]
  F --> I["板端 CPU 降级推理"]
  G --> J["板端输入标准化"]
```

训练侧输出的模型产物包括：

```text
env_anomaly.onnx
env_anomaly.rknn
mlp_weights.bin
scaler_mean.txt
scaler_scale.txt
evaluation_report.json
```

板端部署时至少需要：

```text
model/env_anomaly.rknn
model/mlp_weights.bin
model/scaler_mean.txt
model/scaler_scale.txt
```

## 架构特点

| 设计 | 工程价值 |
| --- | --- |
| 全 C 语言板端实现 | 资源占用低，适合嵌入式长期运行 |
| 多线程架构 | 采集、推理、Web、看门狗互不阻塞 |
| 本地 SQLite 存储 | 支持离线运行、数据追溯和训练数据积累 |
| RKNN/NPU 推理 | 发挥 RV1126B 边缘 AI 能力 |
| CPU 降级推理 | NPU 不可用时仍可完成基本 AI 判断 |
| MQTT 通信 | 支持云端上报和远程指令 |
| 断网缓存补发 | 提升工业现场和园区弱网环境可靠性 |
| 纯 C Web 服务器 | 无需额外前端框架即可提供实时仪表盘 |
