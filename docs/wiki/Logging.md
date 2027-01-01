# Logging

```c
#include "sc_log.h"

int main(void) {
    if (sc_log_init(SC_LOG_FILE, SC_LOG_INFO, "app.log") != 0)
        sc_log_init(SC_LOG_CONSOLE, SC_LOG_INFO, NULL);
    sc_log_set_fallback(SC_LOG_CONSOLE, NULL);

    sc_log_message(SC_LOG_INFO, "started");
    sc_log_message(SC_LOG_WARN, "disk %d%% full", 91);
    sc_log_message(SC_LOG_DEBUG, "not shown: below the minimum level");

    sc_log_close();
    return 0;
}
```

| Target | Parameter | |
|---|---|---|
| `SC_LOG_CONSOLE` | `NULL` | standard output |
| `SC_LOG_FILE` | `"path"` | appends |
| `SC_LOG_NETWORK` | `"host:port"` | one TCP connection, one line per message |
| `SC_LOG_HTTP` | `"host:port/path"` | one POST request per message |

If the target fails, the message goes to the fallback.

- All functions are thread-safe. There is one logger per program.
- The compiler checks the format string, as for `printf`.
- A slow network target makes the caller wait, for at most `SC_LOG_TIMEOUT_MS`
  (1000) per step.
- Network traffic is not encrypted. Do not log secrets, and use these targets only
  in a network you trust.
- `log_init`, `LOG_INFO` and the other names without `sc_` are old. They will go
  away in 2.0. Define `SC_LOG_NO_LEGACY_NAMES` to hide them now.
