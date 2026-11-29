#pragma once

#include <stdbool.h>
#include <stdint.h>

void board_trial_boot(bool battery_empty);
void board_trial_report(void);
void board_trial_settle(void);
void board_trial_end(void);
void board_trial_fail(void);
bool board_trial_running(void);
void board_trial_session_starting(void);
bool board_trial_session_ended(void);
void board_trial_snapshot(uint32_t kind);
void board_trial_poll_power(uint32_t now_ms);
