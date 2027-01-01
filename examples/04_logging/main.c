/*
 * Example: Logging
 * Build:  cc -I../../include -o example main.c
 *
 * Demonstrates the SaferCode logging system.
 */
#include <stdio.h>
#include "sc_log.h"

int main(void) {
    printf("=== Logging Example ===\n\n");

    /* Initialize logging to console with INFO level */
    printf("Initializing logger...\n");
    sc_log_init(SC_LOG_CONSOLE, SC_LOG_INFO, NULL);

    /* Log messages at different levels */
    printf("\nLogging messages:\n");
    sc_log_message(SC_LOG_DEBUG, "This is a DEBUG message (should be filtered out)");
    sc_log_message(SC_LOG_INFO, "This is an INFO message");
    sc_log_message(SC_LOG_WARN, "This is a WARN message");
    sc_log_message(SC_LOG_ERROR, "This is an ERROR message");

    /* Change log level to DEBUG */
    printf("\nChanging to DEBUG level...\n");
    sc_log_change(SC_LOG_CONSOLE, SC_LOG_DEBUG, NULL);

    printf("\nLogging messages again (DEBUG now visible):\n");
    sc_log_message(SC_LOG_DEBUG, "Now this DEBUG message is visible");
    sc_log_message(SC_LOG_INFO, "Another INFO message");

    /* Use printf-style formatting */
    printf("\nFormatted messages:\n");
    sc_log_message(SC_LOG_INFO, "Value: %d, String: %s", 42, "hello");
    sc_log_message(SC_LOG_WARN, "Array index %d out of bounds %d", 10, 5);

    /* Close the logger */
    printf("\nClosing logger...\n");
    sc_log_close();

    printf("\nDone!\n");

    return 0;
}
