#include "cpu_detect.h"

uint detectCPUextensions(void) {
#if defined(SOUNDTOUCH_DISABLE_X86_OPTIMIZATIONS)
    return 0;
#else
    return 0;
#endif
}

void disableExtensions(uint /*dwDisableMask*/) {
}
