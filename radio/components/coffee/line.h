// The JSON line to the grinder's Linux (line.c).
#pragma once

// The SDIO states the stock module reports in sdioStatus [firmware].
enum {
    COFFEE_SDIO_INIT = 1,
    COFFEE_SDIO_RUNNING = 2,
    COFFEE_SDIO_FAILED = 3,
    COFFEE_SDIO_RESTART = 4,
};

// The light started, breathing white, and the line's task with it.
void coffee_line_start(void);
// The SDIO link's state and its last error, sent to the host when it is alive.
void coffee_line_sdio(int state, int error);
