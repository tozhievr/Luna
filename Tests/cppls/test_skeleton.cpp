import std;
import cppls.skeleton;
import cppls.nav;
import cppls.text;
import cppls.pal;

namespace
{

    namespace sk = cppls::skeleton;
    int failures = 0;

    void check(bool c, std::string const& msg, std::string const& extra = {})
    {
        if (!c)
        {
            std::println("FAIL [cppls-skeleton]: {}", msg);
            if (!extra.empty())
            {
                std::println("   {}", extra);
            }
            ++failures;
        }
    }

    sk::Symbol const* find(
        sk::Skeleton const& s,
        std::string_view    qualified,
        sk::Kind            k
    )
    {
        for (auto const& x : s.symbols)
        {
            if (x.qualified == qualified && x.kind == k)
            {
                return &x;
            }
        }
        return nullptr;
    }

    void test_declarations()
    {
        auto s = sk::analyze(
            "module;\n"
            "export module lib.core:impl;\n"
            "import std;\n"
            "export import lib.base;\n"
            "import :detail;\n"
            "\n"
            "/// A widget.\n"
            "/// Second line.\n"
            "export namespace ui::v1 {\n"
            "  /** Block doc\n"
            "   *  continues */\n"
            "  template <class T> requires std::integral<T>\n"
            "  struct Box : public Base, private Other<T> {\n"
            "    Box() = default;\n"
            "    ~Box();\n"
            "    T value() const noexcept { return v_; }\n"
            "    static int count;\n"
            "    int a = 1, *b = nullptr;\n"
            "  private:\n"
            "    T v_;\n"
            "    void hidden();\n"
            "  };\n"
            "  enum class Color : unsigned char { Red, Green = 2, Blue };\n"
            "  using Handle = Box<int>*;\n"
            "  template <class T> concept Small = sizeof(T) < 8;\n"
            "  auto make(int n, std::string const& name = \"x\") -> Box<int> { "
            "Box<int> b; return b; }\n"
            "  constexpr int limit = 42;\n"
            "  int (*callback)(int);\n"
            "  bool operator==(Box<int> const&, Box<int> const&);\n"
            "}\n"
            "int ui::v1::Box<int>::extra() { return 1; }\n"
        );
        check(
            s->module_name == "lib.core:impl",
            "module name with partition",
            s->module_name
        );
        check(
            s->imports.size() == 3 && s->imports[0].name == "std"
                && s->imports[1].exported && s->imports[1].name == "lib.base"
                && s->imports[2].name == "lib.core:detail",
            "imports incl. export import and partition",
            std::to_string(s->imports.size())
        );
        check(
            find(*s, "ui", sk::Kind::Namespace)
                && find(*s, "ui::v1", sk::Kind::Namespace),
            "nested namespace components"
        );
        auto* box = find(*s, "ui::v1::Box", sk::Kind::Struct);
        check(
            box && box->is_template && box->exported,
            "template struct, exported through namespace"
        );
        check(
            box && box->bases.size() == 2 && box->bases[0] == "Base"
                && box->bases[1] == "Other<T>",
            "bases",
            box ? box->bases[0] : ""
        );
        check(
            box && box->doc.find("Block doc") != std::string::npos
                && box->doc.find("continues") != std::string::npos,
            "block doc comment",
            box ? box->doc : ""
        );
        auto* ns = find(*s, "ui::v1", sk::Kind::Namespace);
        check(
            ns && ns->doc.find("A widget.\nSecond line.") != std::string::npos,
            "line doc comments joined",
            ns ? ns->doc : ""
        );
        auto* val = find(*s, "ui::v1::Box::value", sk::Kind::Method);
        check(
            val && val->is_const && val->type == "T" && val->is_public,
            "method: const, return type",
            val ? val->type : ""
        );
        check(
            find(*s, "ui::v1::Box::Box", sk::Kind::Method)
                && find(*s, "ui::v1::Box::~Box", sk::Kind::Method),
            "ctor/dtor"
        );
        auto* cnt = find(*s, "ui::v1::Box::count", sk::Kind::Field);
        check(cnt && cnt->is_static, "static field");
        auto* b = find(*s, "ui::v1::Box::b", sk::Kind::Field);
        check(
            find(*s, "ui::v1::Box::a", sk::Kind::Field) && b
                && b->type == "int *",
            "multiple declarators keep own pointer",
            b ? b->type : ""
        );
        auto* hid = find(*s, "ui::v1::Box::hidden", sk::Kind::Method);
        check(hid && !hid->is_public, "private section tracked");
        check(
            find(*s, "ui::v1::Color", sk::Kind::Enum)
                && find(*s, "ui::v1::Color::Green", sk::Kind::EnumValue)
                && find(*s, "ui::v1::Color::Blue", sk::Kind::EnumValue),
            "enum and enumerators"
        );
        auto* h = find(*s, "ui::v1::Handle", sk::Kind::Alias);
        check(
            h && h->alias_of == "Box<int>*",
            "using alias target",
            h ? h->alias_of : ""
        );
        check(find(*s, "ui::v1::Small", sk::Kind::Concept), "concept");
        auto* make = find(*s, "ui::v1::make", sk::Kind::Function);
        check(
            make && make->params.find("name") != std::string::npos,
            "function with trailing return type",
            make ? make->signature : ""
        );
        check(
            find(*s, "ui::v1::limit", sk::Kind::Variable),
            "constexpr variable"
        );
        check(
            find(*s, "ui::v1::callback", sk::Kind::Variable),
            "function pointer variable"
        );
        check(
            find(*s, "ui::v1::operator==", sk::Kind::Function),
            "operator function"
        );
        check(
            find(*s, "ui::v1::Box::extra", sk::Kind::Method),
            "out-of-line member definition resolves its owner"
        );

        // locals and params of `make`
        int n_param = 0, n_local = 0;
        for (auto const& l : s->locals)
        {
            if (l.name == "n" || l.name == "name")
            {
                ++n_param;
            }
            if (l.name == "b" && !l.is_param && l.type == "Box<int>")
            {
                ++n_local;
            }
        }
        check(
            n_param == 2 && n_local == 1,
            "params and locals recorded",
            std::format("{} {}", n_param, n_local)
        );
    }

    void test_determinism_and_public_hash()
    {
        std::string a = "export module m;\nexport int f(int x) { return x + 1; "
                        "}\nint hidden() { return 0; }\n";
        std::string b = "export module m;\nexport int f(int x) { return x + 2; "
                        "/* body changed */ }\nint hidden() { return 1; }\n";
        std::string c =
            "export module m;\nexport int f(long x) { return x + 1; }\n";
        auto sa = sk::analyze(a), sa2 = sk::analyze(a), sb = sk::analyze(b),
             sc = sk::analyze(c);
        check(
            sa->text_hash == sa2->text_hash
                && sa->public_hash == sa2->public_hash,
            "deterministic (R10)"
        );
        check(sa->text_hash != sb->text_hash, "text hash tracks any edit");
        check(
            sa->public_hash == sb->public_hash,
            "body-only edit keeps the public hash (early cutoff, 8.3)"
        );
        check(
            sa->public_hash != sc->public_hash,
            "signature change changes the public hash"
        );
    }

    void test_robustness()
    {
        // Truncated / garbage input must terminate and never throw.
        for (std::string_view src :
             {"export module",
              "namespace a { struct S { int f(",
              "template <class T",
              "enum E { A, B",
              "int x = ;;;; }}}",
              "struct { int a; } s;",
              "class",
              "operator",
              "int f() try { } catch (...) { }",
              "\"unterminated",
              "using",
              "template<> struct X<int> { };",
              "extern \"C\" { int c(); }"})
        {
            auto s = sk::analyze(src);
            (void)s;
        }
        check(true, "no crash on malformed input");
    }

    void test_navigation_semantics()
    {
        namespace fs = std::filesystem;
        auto root    = fs::temp_directory_path() / "cppls_skeleton_nav";
        fs::remove_all(root);
        fs::create_directories(root);
        auto write = [&](char const* n, std::string_view t)
        {
            std::ofstream(root / n, std::ios::binary) << t;
        };
        write(
            "base.cppm",
            "export module sem.base;\n"
            "export struct Animal {\n"
            "  /// Number of legs\n"
            "  int legs() const;\n"
            "  int weight;\n"
            "};\n"
            "export struct Dog : Animal {\n"
            "  void bark();\n"
            "  Dog* self();\n"
            "};\n"
            "export using Pet = Dog;\n"
            "export Dog make_dog();\n"
        );
        auto        file = root / "use.cpp";
        std::string src  = "import sem.base;\n"
                           "int shadow = 1;\n"
                           "int run(Pet p) {\n"
                           "  auto d = make_dog();\n"
                           "  int shadow = 2;\n"
                           "  {\n"
                           "    Dog shadow;\n"
                           "    shadow.bark();\n"
                           "  }\n"
                           "  d.\n"
                           "  p.legs();\n"
                           "  d.self()->\n"
                           "  return shadow;\n"
                           "}\n";
        write("use.cpp", src);
        cppls::nav::Navigator nav;
        cppls::nav::Query     q;
        q.uri       = cppls::pal::path_to_uri(file.string());
        q.text      = src;
        q.roots     = {root.string()};
        q.open_uris = {q.uri};
        q.enc       = cppls::text::Encoding::Utf8;
        (void)nav.prepare(q, true);
        auto at = [&](std::uint32_t line, std::uint32_t ch)
        {
            auto c      = q;
            c.line      = line;
            c.character = ch;
            return c;
        };
        auto has = [](std::string const& s, std::string_view n)
        {
            return s.find(n) != std::string::npos;
        };

        // inherited member through an alias (`Pet` -> `Dog` -> `Animal`)
        auto h = nav.hover(at(10, 5));
        check(
            has(h, "legs") && has(h, "Number of legs"),
            "hover: inherited member via alias-typed parameter",
            h
        );
        // `auto d = make_dog()` deduced from the callee's return type -> `d.`
        // completes Dog + Animal members
        auto c = nav.completion(at(9, 4));
        check(
            has(c, "\"bark\"") && has(c, "\"legs\"") && has(c, "\"weight\""),
            "completion: auto deduced through call, bases included",
            c
        );
        check(!has(c, "make_dog"), "member completion has no globals", c);
        // chained call returning pointer
        auto c2 = nav.completion(at(11, 12));
        check(
            has(c2, "\"bark\"") && has(c2, "\"self\""),
            "completion after `d.self()->`",
            c2
        );
        // lexical shadowing: `shadow.bark()` uses the innermost declaration
        // (type Dog)
        auto d1 = nav.definition(at(7, 6));
        check(
            has(d1, "\"line\":6"),
            "definition picks the innermost shadowing local",
            d1
        );
        auto d2 = nav.definition(at(12, 10));
        check(
            has(d2, "\"line\":4"),
            "definition after the block sees the outer local",
            d2
        );
        // hover shows the deduced type
        auto h2 = nav.hover(at(3, 8));
        check(has(h2, "Dog"), "hover on auto local shows deduced type", h2);
        fs::remove_all(root);
    }

    // Smoke over a real corpus: must be fast and never crash. Pass a directory
    // as argv[1].
    void test_corpus(std::string const& dir)
    {
        namespace fs      = std::filesystem;
        std::size_t files = 0, bytes = 0, syms = 0, with_module = 0;
        auto        t0 = std::chrono::steady_clock::now();
        for (auto it = fs::recursive_directory_iterator(
                 dir,
                 fs::directory_options::skip_permission_denied
             );
             it != fs::recursive_directory_iterator();
             ++it)
        {
            if (it->is_directory()
                && (it->path().filename() == ".build"
                    || it->path().filename() == ".git"))
            {
                it.disable_recursion_pending();
                continue;
            }
            auto ext = it->path().extension().string();
            if (ext != ".cppm" && ext != ".cpp" && ext != ".ixx")
            {
                continue;
            }
            auto m = cppls::pal::MappedFile::open_read(it->path().string());
            if (!m || m->size() > (3u << 20))
            {
                continue;
            }
            auto s = sk::analyze(m->text());
            ++files;
            bytes += m->size();
            syms += s->symbols.size();
            with_module += !s->module_name.empty();
        }
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now() - t0
        )
                      .count();
        std::println(
            "corpus {}: {} files, {} KiB, {} symbols, {} modules, {} ms "
            "({:.1f} MiB/s)",
            dir,
            files,
            bytes / 1024,
            syms,
            with_module,
            ms,
            ms ? (bytes / 1048576.0) / (ms / 1000.0) : 0.0
        );
        check(files == 0 || syms > files, "corpus produced symbols");
    }

}  // namespace

int main(int argc, char** argv)
{
    test_declarations();
    test_determinism_and_public_hash();
    test_robustness();
    test_navigation_semantics();
    if (argc > 1)
    {
        test_corpus(argv[1]);
    }
    if (failures)
    {
        std::println("cppls skeleton tests FAILED ({} failures)", failures);
        return 1;
    }
    std::println("cppls skeleton tests PASSED");
    return 0;
}
