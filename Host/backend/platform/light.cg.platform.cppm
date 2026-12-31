module;

#if defined(_WIN32)
extern "C"
{
    void* __stdcall VirtualAlloc(
        void*              address,
        unsigned long long size,
        unsigned long      type,
        unsigned long      protect
    );
    int __stdcall VirtualFree(
        void*              address,
        unsigned long long size,
        unsigned long      type
    );
    void* __stdcall GetModuleHandleA(char const* module_name);
    void* __stdcall LoadLibraryA(char const* lib_file_name);
    void* __stdcall GetProcAddress(void* module, char const* proc_name);
}
#elif defined(__linux__)
#include <sys/mman.h>
#include <dlfcn.h>
#endif

export module light.cg.platform;

import std;

export namespace light::codegen
{
    [[nodiscard]] inline void* platform_alloc_executable(
        std::size_t size
    ) noexcept
    {
#if defined(_WIN32)
        // MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE
        return ::VirtualAlloc(nullptr, size, 0x3000ul, 0x40ul);
#elif defined(__linux__)
        auto p = ::mmap(nullptr, size, PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        return p == MAP_FAILED ? nullptr : p;
#else
        (void)size;
        return nullptr;
#endif
    }

    inline void platform_free_executable(
        void*       memory,
        std::size_t size
    ) noexcept
    {
#if defined(_WIN32)
        (void)size;
        // MEM_RELEASE
        ::VirtualFree(memory, 0, 0x8000ul);
#elif defined(__linux__)
        ::munmap(memory, size);
#else
        (void)memory;
        (void)size;
#endif
    }

    inline bool platform_publish_code(void* memory, std::size_t size) noexcept
    {
#if defined(__linux__)
        return !size || ::mprotect(memory, size, PROT_READ | PROT_EXEC) == 0;
#else
        (void)memory;
        (void)size;
        return true;
#endif
    }

    [[nodiscard]] constexpr bool platform_jit_available() noexcept
    {
#if defined(_WIN32) || (defined(__linux__) && defined(__x86_64__))
        return true;
#else
        return false;
#endif
    }

    [[nodiscard]] inline void* platform_resolve_symbol(
        std::string_view name
    ) noexcept
    {
#if defined(_WIN32)
        if (name.empty())
        {
            return nullptr;
        }
        std::string zname(name);
        auto        lookup_in = [&](void* mod) noexcept -> void*
        {
            if (mod == nullptr)
            {
                return nullptr;
            }
            if (void* p = ::GetProcAddress(mod, zname.c_str()))
            {
                return p;
            }
            if (name == "setjmp")
            {
                return ::GetProcAddress(mod, "_setjmp");
            }
            return nullptr;
        };
        if (void* p = lookup_in(::GetModuleHandleA(nullptr)))
        {
            return p;
        }
        for (char const* dll : {"ucrtbase.dll", "kernel32.dll"})
        {
            void* mod = ::GetModuleHandleA(dll);
            if (mod == nullptr)
            {
                mod = ::LoadLibraryA(dll);
            }
            if (void* p = lookup_in(mod))
            {
                return p;
            }
        }
        return nullptr;
#elif defined(__linux__)
        return ::dlsym(RTLD_DEFAULT, std::string(name).c_str());
#else
        (void)name;
        return nullptr;
#endif
    }

}  // namespace light::codegen
