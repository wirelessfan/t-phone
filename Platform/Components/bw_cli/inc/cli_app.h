/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : cli_app.h
Description : FreeRTOS command line startup and command registration.
History:
***************************************************************************/

#ifndef CLI_APP_H
#define CLI_APP_H

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*cli_app_write_fn_t)(void *ctx, const char *data, unsigned long len);

/* Canonical line cap; cli_app keeps at most this many input chars, so callers
 * must refuse longer lines instead of letting a truncated prefix run. */
#define CLI_INPUT_MAX_LEN         96u

void cli_app_start(void);
void cli_fs_register(void);
void mdm_chanctl_cli_register(void);
void u560_netmgr_register_cli(void);
void cli_app_emit_banner(cli_app_write_fn_t write_fn, void *ctx);
void cli_app_emit_prompt(cli_app_write_fn_t write_fn, void *ctx);
void cli_app_process_line(cli_app_write_fn_t write_fn, void *ctx, const char *line);
/* Synchronous output from the active command handler only. */
void cli_app_write(const char *data, unsigned long len);
void cli_app_printf(const char *format, ...);

#ifdef __cplusplus
}
#endif

#endif /* CLI_APP_H */
