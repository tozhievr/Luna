import Abi;

int seed = 40;
int buffer[4096];

int increment()
{
    return seed + 1;
}

int value = increment();

int start(void* block)
{
    auto* call = static_cast<seal::CallFrame*>(block);
    if (!call || call->Version != 1) return 3;
    const char* text = "A";
    if (buffer[4095] || text[0] != 65 || value != 41) return 3;
    buffer[4095] = value + 1;
    return buffer[4095] == 42 ? 0 : 3;
}
