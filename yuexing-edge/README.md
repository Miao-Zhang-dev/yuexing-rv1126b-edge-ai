# 基于 RV1126B 的智能环境监测与边缘 AI 网关

[TOC]

## 项目简介

本项目面向智慧园区、工业现场、农业大棚等物联网边缘计算场景，设计并实现了一套基于瑞芯微 RV1126B 平台的智能环境监测与边缘 AI 网关系统。

系统采用全 C 语言开发，在板端完成温湿度、光照等环境数据采集、本地数据库存储、边缘 AI 推理、融合告警、MQTT 云端通信和 Web 实时仪表盘展示。相比依赖云端处理的传统环境监测方案，本系统能够在网络不稳定或中断的情况下继续独立运行，降低告警延迟，并通过本地缓存与恢复补发机制保障数据完整性。

项目的核心目标不是简单采集环境数据，而是在资源受限的嵌入式平台上构建一个可长期运行、可本地判断、可远程联动、可实验验证的边缘 AI 环境监测网关。

## 核心能力

| 能力 | 实现内容 | 对应模块 |
| --- | --- | --- |
| 多传感器采集 | 采集温度、湿度、光照数据 | `drivers/`, `app/main.c` |
| 边缘 AI 推理 | 构建 84 维时序特征并执行模型推理 | `app/ai_predictor.c` |
| 融合预警 | 规则告警、统计评分与 AI 预测融合 | `app/fusion_engine.c` |
| 本地告警 | 蜂鸣器、日志和异常事件记录 | `app/alarm.c`, `drivers/buzzer.c` |
| 本地存储 | SQLite 保存历史环境数据 | `app/database.c` |
| 断网缓存 | 网络异常时保留数据，恢复后补发 | `app/mqtt_client.c` |
| 远程通信 | MQTT 上报数据并支持远程指令 | `app/mqtt_client.c` |
| Web 展示 | 纯 C Web 服务器提供实时仪表盘 | `app/web_server.c` |
| 稳定运行 | 看门狗、日志、降级推理提升可靠性 | `app/watchdog.c`, `app/logger.c` |

## 技术路线

系统以 RV1126B 为边缘计算节点，将传感器采集、AI 推理和网关通信集中部署在板端。

```mermaid
flowchart LR
  A["温湿度 / 光照传感器"] --> B["数据采集线程"]
  B --> C["SQLite 本地数据库"]
  B --> D["实时数据队列"]
  D --> E["84 维时序特征"]
  E --> F["RKNN / NPU 推理"]
  E --> G["CPU 降级推理"]
  F --> H["融合预警引擎"]
  G --> H
  H --> I["蜂鸣器告警"]
  H --> J["Web 仪表盘"]
  H --> K["MQTT 云端上报"]
  K --> L["远程平台 / 指令下发"]
```

系统采用“规则告警 + AI 趋势预测”的双模预警机制。规则告警用于处理明确越界的环境风险，AI 模型用于识别多传感器时序变化中的异常趋势；同时在融合决策中引入 Z-Score 统计评分，作为对历史窗口偏离程度的辅助判断，从而降低单一阈值带来的误报和漏报风险。

## 工程结构

```text
yuexing_edge/
├── app/        板端业务逻辑和线程入口
├── config/     配置文件和 systemd 服务文件
├── include/    公共头文件
├── model/      RKNN 模型、CPU 权重和模型交付文件
├── drivers/    传感器、I2C、蜂鸣器、Mongoose 等底层适配
├── docs/       架构、部署、训练、测试和演示文档
└── test/       驱动与基础模块测试程序
```

训练侧工程位于虚拟机，训练侧以板端真实采集数据作为正常环境基线，并结合场景化构造异常数据训练轻量级神经网络，并导出 ONNX、RKNN、CPU 权重、标准化参数和评估报告。板端工程只接收训练产物并执行推理。

## 板端运行流程

```mermaid
sequenceDiagram
  participant Sensor as 传感器
  participant Collector as 采集线程
  participant DB as SQLite
  participant AI as AI推理线程
  participant Fusion as 融合引擎
  participant Web as Web仪表盘
  participant MQTT as MQTT通信

  Sensor->>Collector: 温度 / 湿度 / 光照
  Collector->>DB: 写入历史数据
  Collector->>AI: 更新实时窗口
  AI->>AI: 构建 84 维时序特征
  AI->>Fusion: 输出异常概率
  Collector->>Fusion: 输入实时采样
  Fusion->>Web: 更新风险状态
  Fusion->>MQTT: 上报告警和环境数据
```

## AI 模型说明

模型输入为 84 维时序特征，基于连续 10 次采样构建，包含：

| 特征类型 | 维度 | 作用 |
| --- | ---: | --- |
| 原始采样值 | 30 | 保留最近 10 次温湿度、光照状态 |
| 相邻差分 | 27 | 表示短时间变化速度 |
| 均值和方差 | 18 | 表示多窗口统计稳定性 |
| 趋势斜率 | 9 | 表示 3、5、10 点窗口变化趋势 |

板端支持两种推理方式：

| 推理方式 | 说明 |
| --- | --- |
| RKNN / NPU 推理 | 优先使用 RV1126B NPU 执行模型推理 |
| CPU MLP 推理 | NPU 不可用时使用 CPU 权重降级推理 |

这种设计既体现 RV1126B 的边缘 AI 能力，也保证系统在推理环境不完整时仍具备基本异常判断能力。

## 模型文件

正式部署时，`model/` 目录建议包含：

```text
env_anomaly.rknn
mlp_weights.bin
scaler_mean.txt
scaler_scale.txt
model_manifest.json
```

| 文件 | 作用 |
| --- | --- |
| `env_anomaly.rknn` | RV1126B NPU 推理模型 |
| `mlp_weights.bin` | CPU 降级推理权重 |
| `scaler_mean.txt` | 84 维输入标准化均值 |
| `scaler_scale.txt` | 84 维输入标准化尺度 |
| `model_manifest.json` | 模型输入、输出、评估和部署说明 |

## 编译运行

### 编译

```bash
make clean
make
```

### 前台运行

```bash
sudo ./yuexing-edge
```

### 守护进程模式

```bash
sudo ./yuexing-edge -d

查看是否正常运行
ps aux | grep yuexing

停止运行
pkill yuexing-edge
```

### systemd 部署

```bash
将程序注册成 Linux 系统服务

sudo cp config/yuexing-edge.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable yuexing-edge
sudo systemctl restart yuexing-edge
 
特点:
开机自动启动 可以用 systemctl 管理 程序异常退出后可以配置自动重启
日志可以用 journalctl 查看

常用命令：
sudo systemctl start yuexing-edge
sudo systemctl stop yuexing-edge
sudo systemctl restart yuexing-edge
sudo systemctl status yuexing-edge
sudo journalctl -u yuexing-edge -f
```

## 测试程序

当前工程包含多个基础测试程序，用于验证传感器、外设和基础模块。

| 测试目标 | 作用 |
| --- | --- |
| `test_sht30` | 验证温湿度传感器读取 |
| `test_bh1750` | 验证光照传感器读取 |
| `test_buzzer` | 验证蜂鸣器 GPIO 控制 |
| `test_ringbuf` | 验证采集队列 |
| `test_config` | 验证配置文件解析 |
| `test_logger` | 验证日志模块 |
| `test_query` | 验证 SQLite 查询 |

## 项目特点

1. 基于国产 RV1126B 平台完成边缘侧部署。
2. 板端主程序采用全 C 语言开发，适合嵌入式长期运行。
3. 支持温湿度、光照等多传感器环境监测。
4. 使用 84 维时序特征进行轻量级 AI 异常趋势预测。
5. 采用规则告警、统计评分和 AI 结果融合，提高预警可靠性。
6. 支持 MQTT 云端上报、远程指令和断网缓存补发。
7. 内置纯 C Web 服务器，手机和电脑浏览器均可访问实时仪表盘。
8. 系统资源占用低，适合智慧园区、工业现场和农业大棚等边缘场景。
