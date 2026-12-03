#ifndef STTYPES_H
#define STTYPES_H

#include <cstdint>
#include <stdexcept>

typedef unsigned int uint;
typedef unsigned long ulong;

#ifndef _WINDEF_
typedef int8_t sbyte;
typedef uint8_t ubyte;
#endif

#ifndef SOUNDTOUCH_INTEGER_SAMPLES
#ifndef SOUNDTOUCH_FLOAT_SAMPLES
#define SOUNDTOUCH_INTEGER_SAMPLES 1
#endif
#endif

#if defined(SOUNDTOUCH_INTEGER_SAMPLES)
namespace soundtouch {
typedef short SAMPLETYPE;
typedef long LONG_SAMPLETYPE;
} // namespace soundtouch
#else
namespace soundtouch {
typedef float SAMPLETYPE;
typedef double LONG_SAMPLETYPE;
} // namespace soundtouch
#endif

namespace soundtouch {

#ifdef STRICT_ALIGN
    #define SOUNDTOUCH_ALIGN_POINTER_16(x) (((uintptr_t)(x) + 15) & ~static_cast<uintptr_t>(15))
#else
    #define SOUNDTOUCH_ALIGN_POINTER_16(x) (((uintptr_t)(x) + 15) & ~static_cast<uintptr_t>(15))
#endif

#define ST_THROW_RT_ERROR(x) { throw std::runtime_error(x); }

} // namespace soundtouch

#endif // STTYPES_H
