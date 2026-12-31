module;
#ifdef __linux__
#include <cerrno>
#include <cstdlib>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
export module light.driver.elf;
import std;
import light.driver.files;
import light.driver.options;

export namespace light::driver::detail
{
    // The system compiler driver supplies the host startup objects and runtime.
    // All user code has already been compiled by Luna.
    bool link_linux(DriverOptions const& opts, cg::ByteBuffer& bytes, cg::Diag& diag)
    {
        auto error = [&](std::string_view message)
        {
            cg::diag_error_msg(&diag, std::string(message));
            return false;
        };
#ifdef __linux__
        if (opts.entry != "main")
            return error("hosted Linux executables require main");
        auto dir = (std::filesystem::temp_directory_path() / "lunac-XXXXXX").string();
        if (!::mkdtemp(dir.data()))
            return error("cannot create temporary linker directory");
        struct Cleanup
        {
            std::string const& dir;
            ~Cleanup()
            {
                std::error_code ec;
                std::filesystem::remove_all(dir, ec);
            }
        } cleanup{dir};

        auto object = dir + "/input.o";
        auto output = dir + "/program";
        if (!write_file_bytes(object, bytes.view()))
            return error("cannot write temporary ELF object");
        std::vector<std::string> args{"clang++", "-fuse-ld=lld", "-no-pie", object};
        for (auto const& lib : opts.libraries)
            args.push_back(lib.find('/') == lib.npos ? "-l" + lib : lib);
        args.insert(args.end(), {"-o", output});
        std::vector<char*> argv;
        for (auto& arg : args)
            argv.push_back(arg.data());
        argv.push_back(nullptr);
        pid_t pid{};
        if (::posix_spawnp(&pid, argv.front(), nullptr, nullptr, argv.data(), ::environ))
            return error("cannot start clang++ for ELF linking");
        int status{};
        while (::waitpid(pid, &status, 0) < 0)
            if (errno != EINTR)
                return error("cannot wait for ELF linker");
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
            return error("ELF linking failed");
        if (!read_file_bytes(output, bytes.raw()))
            return error("cannot read linked ELF image");
        return true;
#else
        return error("ELF executable linking requires a Linux host");
#endif
    }
}
