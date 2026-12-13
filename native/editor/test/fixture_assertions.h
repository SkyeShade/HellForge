#pragma once

/* These fixtures use assertions to execute checks even in an optimized editor build. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
