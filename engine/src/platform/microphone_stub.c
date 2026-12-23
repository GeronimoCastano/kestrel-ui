/* Android asks when SDL opens the microphone. Windows and Linux do not ask, and opening fails when the
 * person turned the microphone off. */
#include "../internal.h"

int kui_microphone_permission(char *why, size_t size) {
    (void)why; (void)size;
    return KUI_MICROPHONE_ALLOWED;
}

void kui_microphone_ask(void) {}
