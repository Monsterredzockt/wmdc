#define _POSIX_C_SOURCE 200809L
#include "xrandr_apply.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

int xrandr_apply_config(const DisplayApplyConfig *cfg) {
    if (!cfg || cfg->output[0] == '\0') {
        return -1;
    }

    char pos_buf[64] = {0};
    char rate_buf[32] = {0};
    const char *argv[16];
    int argc = 0;

    argv[argc++] = "xrandr";
    argv[argc++] = "--output";
    argv[argc++] = cfg->output;

    if (!cfg->enabled) {
        argv[argc++] = "--off";
    } else {
        if (cfg->mode[0] != '\0') {
            argv[argc++] = "--mode";
            argv[argc++] = cfg->mode;
        } else {
            argv[argc++] = "--auto";
        }

        if (cfg->rate_hz > 0.0) {
            snprintf(rate_buf, sizeof(rate_buf), "%.2f", cfg->rate_hz);
            argv[argc++] = "--rate";
            argv[argc++] = rate_buf;
        }

        snprintf(pos_buf, sizeof(pos_buf), "%dx%d", cfg->pos_x, cfg->pos_y);
        argv[argc++] = "--pos";
        argv[argc++] = pos_buf;

        if (cfg->primary) {
            argv[argc++] = "--primary";
        }
    }

    argv[argc] = NULL;

    pid_t pid = fork();
    if (pid < 0) {
        return -1;
    }

    if (pid == 0) {
        execvp("xrandr", (char *const *)argv);
        _exit(127);
    }

    int status = 0;
    if (waitpid(pid, &status, 0) < 0) {
        return -1;
    }

    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
        return 0;
    }
    return -1;
}