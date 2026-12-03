/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ap_sleep_cli.h
Description : CLI commands for AP sleep management.
History:
***************************************************************************/

#ifndef AP_SLEEP_CLI_H
#define AP_SLEEP_CLI_H

#ifdef __cplusplus
extern "C" {
#endif

void ap_sleep_cli_register(void);
const char *ap_sleep_cli_canonicalize_line(const char *input, char *scratch, unsigned long scratch_len);

#ifdef __cplusplus
}
#endif

#endif /* AP_SLEEP_CLI_H */


