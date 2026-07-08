# 板端部署说明

[TOC]

## 部署目标

目标平台: ELF-RV1126B。

本工程部署目标是在 RV1126B 板端形成完整的智能环境监测与边缘 AI 网关闭环：

```text
传感器采集
  -> 本地数据存储
  -> 84 维时序特征
  -> RKNN/NPU 推理
  -> 融合预警
  -> MQTT 通信
  -> Web 实时展示
  -> 断网缓存和恢复补发
```

## 工程边界

| 工程 | 作用 |
| --- | --- |
| `yuexing-edge` | 板端运行主工程 |
| `yuexing-model` | 训练侧工程，用于训练、导出和转换模型 |

## 依赖环境

板端需要具备以下运行环境或库：

| 依赖 | 用途 |
| --- | --- |
| `gcc` | 编译 C 工程 |
| `pthread` | 多线程运行 |
| `sqlite3` | 本地数据库 |
| `mosquitto` | MQTT 通信 |
| `libgpiod` | GPIO 控制蜂鸣器 |
| `rknnrt` | RV1126B NPU 推理运行时 |

## 模型文件同步

从训练侧 `yuexing-model/output/` 复制模型产物到板端工程。

如果在虚拟机中操作，并通过网络同步到 RV1126B 板端，可使用：

```bash
cd ~/yuexing-model

scp output/env_anomaly.rknn \
    output/mlp_weights.bin \
    output/scaler_mean.txt \
    output/scaler_scale.txt \
    output/model_manifest.json \
    elf@192.168.137.2:/home/elf/yuexing-edge/model/
```

正式部署时，板端 `model/` 目录建议包含：

```text
model/
├── env_anomaly.rknn
├── mlp_weights.bin
├── scaler_mean.txt
├── scaler_scale.txt
├── model_manifest.json
└── evaluation_report.json
```

说明：

```text
env_anomaly.rknn       RKNN 格式模型文件，保留用于 NPU 后端和后续扩展
mlp_weights.bin        CPU 后端推理权重文件
scaler_mean.txt        训练集标准化均值
scaler_scale.txt       训练集标准化尺度
model_manifest.json    模型结构、输入维度和部署信息说明
evaluation_report.json 模型测试指标记录
```

## 配置文件

板端 `config.ini` 中的 AI 配置建议为：

```ini
[ai]
enable = 1
mode = auto
model = ./model/env_anomaly.rknn
cpu_weights = ./model/mlp_weights.bin
```

| 配置项 | 含义 |
| --- | --- |
| `enable = 1` | 启用 AI 推理 |
| `mode = auto` | 优先 NPU，失败后 CPU 降级 |
| `model` | RKNN 模型路径 |
| `cpu_weights` | CPU 推理权重路径 |

传感器和采样配置示例：

```ini
[temperature]
high = 35.0

[humidity]
low = 30.0
high = 70.0

[lux]
high = 50000

[sample]
interval_ms = 2000
```

MQTT 配置示例：

```ini
[mqtt]
broker = 127.0.0.1
port = 1883
topic = yuexing/env
```

当前项目最终演示采用 CPU 后端作为稳定运行方案。实测 CPU 单次推理耗时约 0.08 ms 至 0.31 ms，远小于 2 s 采样周期，能够满足板端实时环境异常检测需求。

## 编译运行

进入板端工程目录：

```bash
cd ~/yuexing-edge
```

编译：

```bash
make clean
make
```

前台运行：

```bash
sudo ./yuexing-edge
```

守护进程模式：

```bash
sudo ./yuexing-edge -d
```

## systemd 部署

复制服务文件：

```bash
sudo cp config/yuexing-edge.service /etc/systemd/system/
```

重新加载服务：

```bash
sudo systemctl daemon-reload
```

设置开机自启：

```bash
sudo systemctl enable yuexing-edge
```

启动服务：

```bash
sudo systemctl restart yuexing-edge
```

查看状态：

```bash
sudo systemctl status yuexing-edge
```

## 部署验证

### 查看日志

```bash
tail -f yuexing_$(date +%Y%m%d).log
```

### 访问 Web 仪表盘

```text
http://<板端IP>:8080
```

### 查看融合状态

```bash
curl http://<板端IP>:8080/api/fusion
curl http://<板端IP>:8080/api/stats
curl http://<板端IP>:8080/api/history
```

### 查看数据库

```bash
sqlite3 env.db "select * from env_data order by timestamp desc limit 5;"
```

## 常见问题

### AI 没有启动

检查以下项目：

- `config.ini` 中 `[ai] enable = 1`。
- RKNN 模型路径是否正确。
- `mlp_weights.bin` 是否存在。
- `librknnrt` 是否能被程序加载。
- 模型是否与 RV1126B 平台匹配。

### 日志提示 scaler 文件缺失

说明 `scaler_mean.txt` 和 `scaler_scale.txt` 没有复制到模型目录。程序会进入自适应标准化模式，但正式演示建议补齐这两个文件。

### Web 页面可以访问但没有 AI 分数

检查以下项目：

- AI 线程是否启动。
- 是否已经积累 10 次采样窗口。
- 模型文件是否加载成功。
- `/api/fusion` 中 `ai_available` 是否为 1。

### MQTT 无法上报

检查以下项目：

- broker 地址和端口是否正确。
- 板端网络是否正常。
- mosquitto 服务是否启动。
- 防火墙是否阻止 1883 端口。
