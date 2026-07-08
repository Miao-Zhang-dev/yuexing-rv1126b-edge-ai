# 配置文件说明

本目录保存板端运行所需的配置文件和 systemd 服务文件。

## 文件说明

| 文件 | 作用 |
| --- | --- |
| `config.ini` | 主配置文件模板，用于配置传感器阈值、采样周期、MQTT、数据库和 AI 模型路径 |
| `yuexing-edge.service` | systemd 服务文件，用于将 `yuexing-edge` 注册为开机自启动服务 |

## config.ini 说明

`config.ini` 可以放在程序运行目录，也可以放在：

```text
/etc/yuexing-edge/config.ini
```

程序启动时会按顺序查找配置文件。

## AI 配置建议

正式演示时建议启用 AI：

```ini
[ai]
enable = 1
mode = auto
model = ./model/env_anomaly.rknn
cpu_weights = ./model/mlp_weights.bin
```

| 配置项 | 说明 |
| --- | --- |
| `enable` | 是否启用 AI 推理，`1` 表示启用 |
| `mode` | 推理模式，`auto` 表示优先 NPU，失败后 CPU 降级 |
| `model` | RKNN 模型路径 |
| `cpu_weights` | CPU 降级推理权重路径 |

## systemd 部署

安装服务文件：

```bash
sudo cp config/yuexing-edge.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable yuexing-edge
sudo systemctl restart yuexing-edge
```

查看服务状态：

```bash
sudo systemctl status yuexing-edge
```

## 注意事项

- 修改 `config.ini` 后需要重启程序或 systemd 服务。
- 正式演示前应确认 AI 模型、CPU 权重和 scaler 文件都在 `model/` 目录下。
- 如果使用 systemd 运行，注意服务文件中的工作目录和可执行文件路径要与板端实际路径一致。
