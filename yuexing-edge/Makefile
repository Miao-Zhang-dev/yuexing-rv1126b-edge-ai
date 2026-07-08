CC       = gcc
CFLAGS   = -Wall -Wextra -O2 -I./include -I./app -Wno-aggressive-loop-optimizations -Wno-format-truncation
LDFLAGS = -lgpiod -lpthread -lsqlite3 -lmosquitto -lm -lrknnrt

# ========== 可执行目标 ==========
.PHONY: all clean

all: test_sht30 test_bh1750 test_buzzer test_ringbuf \
     test_config test_logger test_query yuexing-edge

# ---------- 传感器测试 ----------
test_sht30: test/test_sht30.c drivers/sht30.c drivers/i2c_wrapper.c
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

test_bh1750: test/test_bh1750.c drivers/bh1750.c drivers/i2c_wrapper.c
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# ---------- 外设测试 ----------
test_buzzer: test/test_buzzer.c drivers/buzzer.c
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# ---------- 组件测试 ----------
test_ringbuf: test/test_ringbuf.c app/ringbuf.c
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

test_config: test/test_config.c app/config.c
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

test_logger: test/test_logger.c app/logger.c
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

test_query: test/test_query.c
	$(CC) $(CFLAGS) -o $@ $^ -lsqlite3

# ---------- 主程序（增强版：融合引擎 + 增强Web仪表盘） ----------
yuexing-edge: app/main.c \
    drivers/sht30.c drivers/bh1750.c drivers/i2c_wrapper.c \
    drivers/buzzer.c app/ringbuf.c app/alarm.c app/logger.c \
    app/config.c app/database.c app/mqtt_client.c app/ai_predictor.c \
    app/watchdog.c app/web_server.c app/fusion_engine.c drivers/mongoose.c
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# ---------- 清理 ----------
clean:
	rm -f test_sht30 test_bh1750 test_buzzer test_ringbuf \
	      test_config test_logger test_query yuexing-edge
	rm -f drivers/*.o app/*.o
