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


