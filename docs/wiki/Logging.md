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
| `SC_LOG_STDERR` | `NULL` | standard error, for programs that print their results |
| `SC_LOG_FILE` | `"path"` | appends |
| `SC_LOG_NETWORK` | `"host:port"` | one TCP connection, one line per message |
| `SC_LOG_HTTP` | `"host:port/path"` | one POST request per message |
| `SC_LOG_SYSLOG` | `NULL` | the system log of this computer (Linux, macOS) |
| `SC_LOG_SYSLOG` | `"host:port"` | a log server, one UDP packet per message (RFC 5424) |

If the target fails, the message goes to the fallback. A server that cannot be reached is
left alone for 5 seconds, so that not every message has to wait for it.

## Options

Call these after `sc_log_init`. `sc_log_close` resets them.

```c
#include "sc_log.h"

void set_up_log(void) {
    sc_log_init(SC_LOG_FILE, SC_LOG_INFO, "app.log");
    sc_log_set_format(SC_LOG_JSON);
    sc_log_set_rotation(10 * 1024 * 1024, 5);
    sc_log_start_async(1000, SC_LOG_WAIT);
}
```

**JSON.** One object per line, for programs that read logs:

```json
{"time":"2027-01-31T13:05:09.123Z","level":"INFO","message":"said \"hi\""}
```

Every line can be parsed, whatever a message contains: quotes and control characters
are escaped, and broken UTF-8 is replaced. With plain text, a message with a line
break in it looks like two messages.

**Rotation.** Before `app.log` gets larger than the limit, it becomes `app.log.1`,
the old `app.log.1` becomes `app.log.2`, and so on. The example keeps 5 old files.

**In the background.** `sc_log_message` then only puts the message into a queue, and
another thread writes it. With a full queue, `SC_LOG_WAIT` lets the caller wait.
`SC_LOG_DROP` drops the message, and the log says how many are missing. What is in
the queue is written when the program ends normally, but lost if it crashes: call
`sc_log_flush()` after messages that matter.

## Good to know

- All functions are thread-safe. There is one logger per program.
- The compiler checks the format string, as for `printf`.
- Unless you log in the background, a slow network target makes the caller wait, for
  at most `SC_LOG_TIMEOUT_MS` (1000) per step.
- `sc_log_set_name("app")` sets the name of your program in system logs.
- Network traffic is not encrypted. Do not log secrets, and use these targets only
  in a network you trust.
- The names without `sc_`, such as `log_init` and `LOG_INFO`, are gone since 2.0. Put
  `sc_` or `SC_` in front of them.
