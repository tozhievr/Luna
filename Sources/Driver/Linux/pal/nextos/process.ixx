// The host driver uses descriptors instead of the NextOS process queue.
export namespace pal
{
    struct ProcessQueue { unsigned reserved; };
}
export namespace next::abi
{
    enum class Syscall : unsigned long long { Exit = 2 };
}
