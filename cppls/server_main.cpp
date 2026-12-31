#ifdef _MSC_VER
#pragma comment(linker, "/STACK:8388608")
#endif

import std;
import cppls.pal;
import cppls.front;

// Luna LS: LSP front process (stdio). Workers are spawned from --worker=<path>
// (default: luna-ls-worker next to this executable).
int main(int argc, char** argv)
{
    cppls::pal::set_stdio_binary();
    cppls::front::ServerOptions o{};
    std::filesystem::path       self =
        argc > 0 ? std::filesystem::path(argv[0]) : std::filesystem::path();
#ifdef _WIN32
    o.worker_exe = (self.parent_path() / "luna-ls-worker.exe").string();
#else
    o.worker_exe = (self.parent_path() / "luna-ls-worker").string();
#endif
    for (int i = 1; i < argc; ++i)
    {
        std::string_view a   = argv[i];
        auto             val = [&](std::string_view p)
        {
            return std::string(a.substr(p.size()));
        };
        if (a.starts_with("--worker="))
        {
            o.worker_exe = val("--worker=");
        }
        else if (a.starts_with("--workers="))
        {
            o.workers =
                static_cast<std::uint32_t>(std::stoul(val("--workers=")));
        }
        else if (a.starts_with("--analysis-budget-ms="))
        {
            o.analysis_budget_ms = static_cast<std::uint32_t>(
                std::stoul(val("--analysis-budget-ms="))
            );
        }
        else if (a.starts_with("--stdlib-dir="))
        {
            o.stdlib_dirs.push_back(val("--stdlib-dir="));
        }
        else if (a.starts_with("--nav-budget-ms="))
        {
            o.nav_budget_ms =
                static_cast<std::uint32_t>(std::stoul(val("--nav-budget-ms=")));
        }
        else if (a.starts_with("--workspace-budget-ms="))
        {
            o.workspace_budget_ms = static_cast<std::uint32_t>(
                std::stoul(val("--workspace-budget-ms="))
            );
        }
        else if (a == "--lang=ru")
        {
            o.language = "ru";
        }
        else if (a == "--push")
        {
            o.force_push = true;
        }
        else if (a == "--lint")
        {
            o.worker_args.push_back("--lint");
        }
        else if (a == "--test-hooks")
        {
            o.worker_args.push_back("--test-hooks");
        }
    }
    cppls::front::Server server(std::move(o), std::cout);
    return server.run(std::cin);
}
