import Luna.IO;
import Math.Series;

int main()
{
    unsigned long values[4] = {3, 7, 11, 21};
    if (!luna::io::Print("Sum = ")) return 1;
    if (!luna::io::Number(Sum(values, 4))) return 1;
    if (!luna::io::Print("\n")) return 1;
    return 0;
}
