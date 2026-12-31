export unsigned long Sum(unsigned long* data, long count)
{
    unsigned long total = 0;
    for (long i = 0; i < count; ++i) total += data[i];
    return total;
}
