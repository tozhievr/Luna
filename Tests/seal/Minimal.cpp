/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

import Types;
import Pack;
import Luna.IO;

int main()
{
    seal::u8 image[12000];
    seal::u64 size = 0;
    if (!seal::MakeMinimalX(image, sizeof(image), size)) return 1;
    return luna::io::Write(reinterpret_cast<const char*>(image), size) ? 0 : 2;
}
