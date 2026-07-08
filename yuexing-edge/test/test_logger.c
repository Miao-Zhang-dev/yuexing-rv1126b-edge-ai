#include "logger.h"

int main(void) {
    if (logger_init(".") < 0) return 1;

    logger_write(LOG_INFO, "Test INFO message");
    logger_write(LOG_WARN, "Test WARN message");
    logger_write(LOG_ERROR, "Test ERROR message");

    logger_close();
    return 0;
}
