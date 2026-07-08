# 测试与实验记录

[TOC]

## 文档目的

本文档用于记录系统测试和实验结果，支撑设计报告中的可行性、完整性、可靠性和 AI 有效性。

测试材料建议保留以下证据：

| 材料 | 用途 |
| --- | --- |
| 终端启动日志 | 证明系统在 RV1126B 板端真实运行 |
| Web 仪表盘截图 | 展示实时数据、风险状态和告警状态 |
| SQLite 查询结果 | 证明本地数据留存 |
| MQTT 上报日志 | 证明远程通信能力 |
| 异常告警日志 | 证明预警闭环有效 |
| 模型评估结果 | 证明 AI 方法有效性 |
| 板端推理耗时日志 | 证明实时性 |

## 基础模块测试

当前工程包含以下测试程序：

| 测试目标 | 作用 | 建议结果 |
| --- | --- | --- |
| `test_sht30` | 验证温湿度传感器读取 | 可连续输出温度和湿度 |
| `test_bh1750` | 验证光照传感器读取 | 可连续输出 lux |
| `test_buzzer` | 验证蜂鸣器 GPIO 控制 | 蜂鸣器可正常响 |
| `test_ringbuf` | 验证采集队列 | push/pop 正常 |
| `test_config` | 验证配置文件解析 | 配置项读取正确 |
| `test_logger` | 验证日志模块 | 日志文件正常生成 |
| `test_query` | 验证 SQLite 查询 | 可读取历史数据 |

## 编译测试

```bash
make clean
make
```

逐项运行：

```bash
./test_sht30
./test_bh1750
./test_buzzer
./test_ringbuf
./test_config
./test_logger
./test_query
```

如果测试程序未全部保留，可至少完成以下验证：

```bash
./yuexing-edge
sqlite3 env.db "select * from env_data order by timestamp desc limit 5;"
curl http://127.0.0.1:8080/api/fusion
```

## 系统启动测试

运行主程序：

```bash
./yuexing-edge
```

日志中应看到类似信息：

```text
yuexing-edge starting
Config loaded from ./config.ini
Database initialized: ./env.db
Web server started on http://0.0.0.0:8080
MQTT connected to 127.0.0.1:1883
Scaler loaded from ./model (file mode)
CPU MLP loaded: 4 layers
AI predictor ready: mode=CPU feature_dim=84
AI thread started (CPU, 84-dim features)
Fusion engine initialized
Sensor collector started
```

如果使用 systemd：

```bash
sudo systemctl status yuexing-edge
sudo journalctl -u yuexing-edge -f
```

## Web 接口测试

访问实时仪表盘：

```text
http://<板端IP>:8080
```

检查融合状态接口：

```bash
curl http://<板端IP>:8080/api/fusion
curl http://<板端IP>:8080/api/stats
curl http://<板端IP>:8080/api/history
```

建议录制或截图以下内容：

| 页面或接口 | 证明内容 |
| --- | --- |
| Web 首页 | 浏览器可实时查看环境数据 |
| `/api/fusion` | 可查看规则、Z-Score、AI 和融合分数 |
| `/api/stats` | 可查看推理和事件统计 |
| `/api/history` | 可查看异常事件历史 |

## 模型训练结果

当前模型评估基于混合测试集完成。正常样本主要来自板端真实采集数据，异常样本包含基于实际场景构造的温度、湿度、光照异常。

当前数据集统计如下：

| 项目 | 数值 |
| --- | ---: |
| 原始采集数据 | 2820 条 |
| 正常样本 | 2811 条 |
| 构造异常样本 | 1513 条 |
| 总样本数 | 4324 条 |
| 特征维度 | 84 |

当前模型评估结果如下：

| 指标 | 数值 |
| --- | ---: |
| Accuracy | 0.9815 |
| Precision | 0.9736 |
| Recall | 0.9736 |
| F1 Score | 0.9736 |

推荐写入报告的表述：

> 模型使用板端真实采集数据作为正常环境基线，并结合场景化构造异常数据补充异常样本。在当前测试集上，轻量级 MLP 模型取得 Accuracy 0.9815、F1 Score 0.9736，说明 84 维时序特征能够有效表达环境变化趋势，具备板端部署和实时异常检测的可行性。

## 板端 AI 推理测试

当前最终演示采用 CPU 后端作为稳定运行方案。板端配置如下：

```ini
[ai]
enable = 1
mode = cpu
model = ./model/env_anomaly.rknn
cpu_weights = ./model/mlp_weights.bin
```

正常启动后应看到：

```text
Scaler loaded from ./model (file mode)
CPU MLP loaded: 4 layers
AI predictor ready: mode=CPU feature_dim=84
AI thread started (CPU, 84-dim features)
```

异常变化阶段的实测日志示例：

```text
AI(CPU): risk=0.748 alarm=1 count=1 time=0.31ms
AI(CPU): risk=0.862 alarm=1 count=3 time=0.18ms
AI(CPU): risk=0.980 alarm=1 count=4 time=0.17ms
```

当前板端 CPU 推理耗时：

```text
0.08 ms - 0.31 ms
```

当前采样周期：

```text
2000 ms
```

结论：

```text
CPU 推理耗时远小于采样周期，能够满足板端实时环境异常检测需求。
```

## NPU 后端验证

系统保留 RKNN 模型文件和 NPU 后端接口，已经完成以下验证：

| 验证项 | 结果 |
| --- | --- |
| ONNX 导出 | 成功 |
| RKNN 转换 | 成功 |
| target_platform | rv1126b |
| 板端 RKNN 加载 | 成功 |
| NPU 初始化 | 成功 |
| NPU 推理接口 | 可运行 |

NPU 初始化日志示例：

```text
NPU initialized (RKNN, 58726 bytes)
AI predictor ready: mode=NPU feature_dim=84
AI thread started (NPU, 84-dim features)
```

由于当前模型为轻量级 MLP，CPU 后端已可在 0.5 ms 内完成推理。为保证比赛演示稳定性，最终演示采用 CPU 后端；NPU 后端作为后续扩展更复杂模型的接口保留。

## 现场异常实验建议

| 实验 | 操作方式 | 观察指标 |
| --- | --- | --- |
| 温度异常 | 使用热源靠近温湿度传感器 | 温度变化、AI 分数、融合分数、告警时间 |
| 光照异常 | 遮挡或强光照射 BH1750 | lux 变化、Z-Score 分数、融合分数 |
| 湿度扰动 | 改变局部湿度环境 | 湿度变化、规则告警、AI 输出 |
| 正常运行 | 保持稳定环境连续运行 | 误报次数、CPU 占用、内存占用 |
| 断网恢复 | 断开网络后恢复 MQTT | 本地缓存数量、恢复后补发结果 |

## 演示前检查清单

### 模型文件检查

```bash
ls model/env_anomaly.rknn
ls model/mlp_weights.bin
ls model/scaler_mean.txt
ls model/scaler_scale.txt
ls model/model_manifest.json
```

### AI 配置检查

```ini
[ai]
enable = 1
mode = cpu
model = ./model/env_anomaly.rknn
cpu_weights = ./model/mlp_weights.bin
```

### 运行状态检查

```bash
ps aux | grep yuexing-edge
tail -f yuexing_$(date +%Y%m%d).log
```

如果使用 systemd：

```bash
sudo systemctl status yuexing-edge
sudo journalctl -u yuexing-edge -f
```

### Web 接口检查

```bash
curl http://127.0.0.1:8080/api/fusion
curl http://127.0.0.1:8080/api/stats
curl http://127.0.0.1:8080/api/history
```

### 数据库检查

```bash
sqlite3 env.db "select * from env_data order by timestamp desc limit 5;"
```

### 资源占用检查

```bash
free -h
df -h
ps aux | grep yuexing-edge
```

## 记录表

| 指标 | 记录值 | 备注 |
| --- | --- | --- |
| 正常运行时长 | 1 小时 6 分 41 秒 | 日志时间：2026-07-05 00:08:50 至 01:15:31 |
| 采样总数 | 1947 条 | 根据日志中的环境采样记录统计 |
| MQTT 上报次数 | 799 次 | 日志中 `MQTT published` 统计 |
| 误报次数 | 0 次 | 正常环境下未出现 AI 告警、融合告警、规则告警 |
| AI 告警次数 | 0 次 | `AI(CPU): ... alarm=1` 统计为 0 |
| 融合告警次数 | 0 次 | `Fusion alarm` 统计为 0 |
| 规则告警次数 | 0 次 | `Alarm WARN/CRITICAL triggered` 统计为 0 |
| CPU 推理次数 | 1938 次 | AI 线程完成稳定推理 |
| CPU 推理耗时 | 0.08 ms - 0.44 ms | 平均约 0.177 ms |
| 正常温度范围 | 27.3 °C - 28.2 °C | 长稳测试期间环境温度稳定 |
| 正常湿度范围 | 59.2% - 62.0% | 长稳测试期间湿度稳定 |
| 正常光照范围 | 36 lx - 54 lx | 光照存在小幅波动，但未触发告警 |
| AI 风险分数 | 0.000 | 日志显示正常环境下 AI 风险稳定为 0 |
| 最大 Z-Score 分数 | 1.000 | 短时波动出现，但融合后未告警 |
| 最大融合分数 | 0.300 | 低于 0.5 告警阈值 |
| CPU 占用 | 低于 0.5% | 与官网提交信息保持一致 |
| 内存占用 | 约 7 MB | 与官网提交信息保持一致 |
| 板端可用内存 | 约 2.8 GiB | `free -h` 实测 |
| 根分区可用空间 | 约 643 MB | `df -h` 实测 |
| `/userdata` 可用空间 | 约 47 GB | 可用于大文件和备份 |
