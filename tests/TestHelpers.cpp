#include "TestHelpers.h"

#if defined(LEEOS_ENABLE_ALLOC_TRAP)
void* operator new(std::size_t size)
{
    if (leeos::test::g_allocTrapEnabled)
        ++leeos::test::g_allocCount;

    if (size == 0)
        size = 1;

    if (void* ptr = std::malloc(size))
        return ptr;

    throw std::bad_alloc();
}

void* operator new[](std::size_t size)
{
    return ::operator new(size);
}

void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

void operator delete[](void* ptr) noexcept
{
    std::free(ptr);
}

void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

void operator delete[](void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}
#endif
