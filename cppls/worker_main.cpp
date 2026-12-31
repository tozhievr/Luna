#ifdef _MSC_VER
#pragma comment(linker, "/STACK:16777216")
#endif

import std;
import cppls.pal;
import cppls.worker;

int main(int argc, char** argv)
{
    cppls::pal::set_stdio_binary();
    cppls::worker::Options o{};
    for (int i = 1; i < argc; ++i)
    {
        if (std::string_view(argv[i]) == "--test-hooks")
        {
            o.test_hooks = true;
        }
        else if (std::string_view(argv[i]) == "--lint")
        {
            o.lint = true;
        }
    }
    cppls::worker::Worker w(o);
    return w.serve(std::cin, std::cout);
}
