// NotepadSharp portability addition to the upstream hash library.
#pragma once
#if defined(__APPLE__)
#include <machine/endian.h>
#elif !defined(_MSC_VER)
#include <endian.h>
#endif
