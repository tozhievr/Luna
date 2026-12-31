import std;
import cppls.text;
import cppls.pal;
import cppls.nav;

namespace
{

    namespace fs = std::filesystem;
    using namespace cppls::nav;
    int failures = 0;

    void check(bool c, std::string const& msg, std::string const& extra = {})
    {
        if (!c)
        {
            std::println("FAIL [cppls-nav]: {}", msg);
            if (!extra.empty())
            {
                std::println("   got: {}", extra.substr(0, 600));
            }
            ++failures;
        }
    }

    bool has(std::string const& s, std::string_view needle)
    {
        return s.find(needle) != std::string::npos;
    }

    void write(fs::path const& p, std::string_view text)
    {
        fs::create_directories(p.parent_path());
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        f << text;
    }

    constexpr std::string_view kMath =
        "export module app.math;\n"
        "/// Computes sum of two integers\n"
        "export int compute_sum(int a, int b) {\n"
        "  return a + b;\n"
        "}\n"
        "export struct Widget {\n"
        "  int size() const;\n"
        "  int width;\n"
        "};\n";

    constexpr std::string_view kOther =
        "export module app.other;\n"
        "export int zeta_helper() { return 7; }\n";

    Query make_query(
        fs::path const&       root,
        fs::path const&       file,
        std::string           text,
        std::uint32_t         line,
        std::uint32_t         ch,
        cppls::text::Encoding enc = cppls::text::Encoding::Utf16
    )
    {
        Query q;
        q.uri       = cppls::pal::path_to_uri(file.string());
        q.text      = std::move(text);
        q.line      = line;
        q.character = ch;
        q.enc       = enc;
        q.roots     = {root.string()};
        q.open_uris = {q.uri};
        return q;
    }

    void run()
    {
        auto root = fs::temp_directory_path() / "cppls_nav_test";
        fs::remove_all(root);
        write(root / "math.cppm", kMath);
        write(root / "other.cppm", kOther);
        write(
            root / ".build" / "junk.cppm",
            "export module junk.skipped;\nexport int junk() { return 0; }\n"
        );

        std::string app  = "import app.math;\n"
                           "// Привет 😀 мир\n"
                           "int main() {\n"
                           "  Widget w;\n"
                           "  return compute_sum(20, 22);\n"
                           "}\n";
        auto        file = root / "app.cpp";
        write(file, app);

        Navigator nav;
        auto      q     = make_query(root, file, app, 4, 12);
        auto      files = nav.prepare(q);
        check(
            files == 3,
            std::format("indexed 3 files, skipping .build (got {})", files)
        );

        // ── hover ──
        auto h = nav.hover(q);
        check(
            has(h, "Computes sum of two integers") && has(h, "compute_sum")
                && has(h, "app.math") && has(h, "\"range\""),
            "hover: signature, doc comment, module, range",
            h
        );
        auto q_none      = make_query(root, file, app, 0, 0);
        q_none.character = 1;  // inside `import` keyword
        check(nav.hover(q_none) == "null", "hover on keyword is null");

        // module hover
        auto qm = make_query(root, file, app, 0, 9);
        check(
            has(nav.hover(qm), "export module app.math"),
            "hover on imported module name",
            nav.hover(qm)
        );

        // ── definition ──
        auto d = nav.definition(q);
        check(
            has(d, "math.cppm") && has(d, "\"line\":2"),
            "definition: compute_sum -> math.cppm line 2",
            d
        );
        auto dm = nav.definition(qm);
        check(
            has(dm, "math.cppm"),
            "definition of module import -> module file",
            dm
        );
        auto ql = make_query(
            root,
            file,
            app,
            4,
            5
        );  // `w`-less: `return` keyword -> nothing
        check(
            nav.definition(ql) == "[]",
            "definition on keyword is empty",
            nav.definition(ql)
        );

        // local variable: hover + definition on `w` in `Widget w;`
        auto qw = make_query(root, file, app, 3, 9);
        auto dw = nav.definition(qw);
        check(
            has(dw, "app.cpp") && has(dw, "\"line\":3"),
            "definition of local -> its declaration",
            dw
        );
        check(
            has(nav.hover(qw), "Widget"),
            "hover on local shows its type",
            nav.hover(qw)
        );

        // ── position encodings: line with Cyrillic + emoji before the target
        // ──
        {
            std::string t =
                "import app.math;\nint r = /*Привет😀*/ compute_sum(1, 2);\n";
            std::string pre = "int r = /*Привет😀*/ ";
            auto        u16 = cppls::text::LineIndex(t)
                                  .to_position(
                                      t,
                                      17 + pre.size(),
                                      cppls::text::Encoding::Utf16
                                  )
                                  .character
                              + 2;
            auto        u8  = static_cast<std::uint32_t>(pre.size()) + 2;
            auto        a =
                make_query(root, file, t, 1, u16, cppls::text::Encoding::Utf16);
            (void)nav.prepare(a);
            auto b =
                make_query(root, file, t, 1, u8, cppls::text::Encoding::Utf8);
            check(
                has(nav.hover(a), "compute_sum"),
                "hover with utf-16 positions",
                nav.hover(a)
            );
            check(
                has(nav.hover(b), "compute_sum"),
                "hover with utf-8 positions",
                nav.hover(b)
            );
            // Range must come back in the same encoding the client uses.
            check(
                has(nav.hover(a), std::format("\"character\":{}", u16 - 2)),
                "utf-16 range start",
                nav.hover(a)
            );
            check(
                has(nav.hover(b), std::format("\"character\":{}", u8 - 2)),
                "utf-8 range start",
                nav.hover(b)
            );
        }

        // ── completion ──
        {
            std::string t = "import app.math;\nint main() {\n  comp\n}\n";
            auto        c = make_query(root, file, t, 2, 6);
            (void)nav.prepare(c);
            auto r = nav.completion(c);
            check(
                has(r, "\"compute_sum\"") && !has(r, "\"zeta_helper\""),
                "completion filters by prefix",
                r
            );
            check(
                !has(r, "additionalTextEdits"),
                "visible symbol needs no auto-import",
                r
            );

            std::string t2 = "import app.math;\nint main() {\n  zeta\n}\n";
            auto        c2 = make_query(root, file, t2, 2, 6);
            (void)nav.prepare(c2);
            auto r2 = nav.completion(c2);
            check(
                has(r2, "\"zeta_helper\"") && has(r2, "import app.other;")
                    && has(r2, "additionalTextEdits"),
                "completion of non-imported symbol adds `import app.other;`",
                r2
            );
            // inserted right after the existing import line (line 1, col 0)
            check(
                has(r2, "\"line\":1"),
                "import inserted after the last import",
                r2
            );

            // sorting: visible symbol before a not-yet-imported one for an
            // empty prefix
            std::string t3 = "import app.math;\nint main() {\n  \n}\n";
            auto        c3 = make_query(root, file, t3, 2, 2);
            (void)nav.prepare(c3);
            auto r3 = nav.completion(c3);
            auto pa = r3.find("\"label\":\"compute_sum\""),
                 pb = r3.find("\"label\":\"zeta_helper\"");
            check(
                pa != std::string::npos && pb != std::string::npos && pa < pb,
                "imported symbols rank before ones needing import",
                r3
            );
            check(has(r3, "\"label\":\"constexpr\""), "keywords offered", r3);

            // import context
            std::string t4 = "import app.\nint x;\n";
            auto        c4 = make_query(root, file, t4, 0, 11);
            (void)nav.prepare(c4);
            auto r4 = nav.completion(c4);
            check(
                has(r4, "\"label\":\"app.math\"")
                    && has(r4, "\"label\":\"app.other\"")
                    && !has(r4, "compute_sum"),
                "import context lists modules only",
                r4
            );
            check(
                has(r4, "\"insertText\":\"math\""),
                "dotted module prefix is not duplicated",
                r4
            );

            // member access
            std::string t5 =
                "import app.math;\nint main() {\n  Widget w;\n  w.\n}\n";
            auto c5 = make_query(root, file, t5, 3, 4);
            (void)nav.prepare(c5);
            auto r5 = nav.completion(c5);
            check(
                has(r5, "\"label\":\"size\"") && has(r5, "\"label\":\"width\"")
                    && !has(r5, "compute_sum"),
                "member completion: members only, no globals",
                r5
            );
        }

        // ── overlay and disk invalidation ──
        {
            std::string t = "import app.math;\nint fresh_overlay_fn() { return "
                            "1; }\nint main() {\n  fresh\n}\n";
            auto        c = make_query(root, file, t, 3, 7);
            (void)nav.prepare(c);
            check(
                has(nav.completion(c), "fresh_overlay_fn"),
                "unsaved overlay symbols are visible"
            );

            write(
                root / "math.cppm",
                std::string(kMath)
                    + "export int added_on_disk() { return 3; }\n"
            );
            std::string t2 = "import app.math;\nint main() {\n  added\n}\n";
            auto        c2 = make_query(root, file, t2, 2, 7);
            (void)nav.prepare(c2, /*force_scan=*/true);
            check(
                has(nav.completion(c2), "added_on_disk"),
                "disk change picked up (mtime/size invalidation)"
            );

            fs::remove(root / "other.cppm");
            (void)nav.prepare(c2, true);
            auto c3 = make_query(root, file, "int main() {\n  zeta\n}\n", 1, 6);
            (void)nav.prepare(c3, true);
            check(
                !has(nav.completion(c3), "zeta_helper"),
                "deleted file removed from the index"
            );
        }

        // ── closing a document drops its overlay ──
        {
            auto        other_file = root / "tmp_open.cpp";
            std::string unsaved =
                "int only_in_unsaved_buffer() { return 1; }\n";
            write(other_file, "int on_disk_version() { return 1; }\n");
            auto a = make_query(root, other_file, unsaved, 0, 0);
            (void)nav.prepare(a, true);
            auto probe =
                make_query(root, file, "int main() {\n  only_in\n}\n", 1, 9);
            probe.open_uris = {cppls::pal::path_to_uri(file.string()), a.uri};
            (void)nav.prepare(probe);
            check(
                has(nav.completion(probe), "only_in_unsaved_buffer"),
                "open doc overlay visible from another doc"
            );
            probe.open_uris = {
                cppls::pal::path_to_uri(file.string())
            };  // tmp_open.cpp closed
            (void)nav.prepare(probe);
            check(
                !has(nav.completion(probe), "only_in_unsaved_buffer"),
                "closed doc overlay dropped"
            );
        }

        fs::remove_all(root);
    }

    // ── signatureHelp / references / rename ──────────────────────────────────

    struct Cur
    {
        std::string   text;
        std::uint32_t line = 0, ch = 0;
    };

    // `|` marks the cursor; it is removed from the text (byte columns => use
    // with the utf-8 encoding).
    Cur cursor(std::string t)
    {
        auto p = t.find('|');
        Cur  c;
        if (p == std::string::npos)
        {
            c.text = std::move(t);
            return c;
        }
        t.erase(p, 1);
        for (std::size_t i = 0; i < p; ++i)
        {
            if (t[i] == '\n')
            {
                ++c.line;
                c.ch = 0;
            }
            else
            {
                ++c.ch;
            }
        }
        c.text = std::move(t);
        return c;
    }

    std::size_t count_of(std::string const& s, std::string_view needle)
    {
        std::size_t n = 0, p = 0;
        while ((p = s.find(needle, p)) != std::string::npos)
        {
            ++n;
            p += needle.size();
        }
        return n;
    }

    void run_sig_refs_rename()
    {
        auto root = fs::temp_directory_path() / "cppls_nav_edit_test";
        fs::remove_all(root);
        write(
            root / "lib.cppm",
            "export module sig.lib;\n"
            "/// Adds numbers\n"
            "export int add(int a, int b);\n"
            "export int add(int a, int b, int c);\n"
            "export struct Point {\n"
            "  Point(int x, int y);\n"
            "  ~Point();\n"
            "  int x;\n"
            "  int y;\n"
            "};\n"
            "export int global_counter = 0;\n"
        );
        // does not import sig.lib: its own `global_counter` and `add` are
        // unrelated symbols
        write(
            root / "other.cpp",
            "int global_counter = 5;\nint add(int a) { return a + "
            "global_counter; }\nint z = add(global_counter);\n"
        );

        auto use_file = root / "use.cpp";
        auto utf8     = cppls::text::Encoding::Utf8;
        auto base     = std::string(
            "import sig.lib;\n"
            "int run() {\n"
            "  int total = add(1, 2);\n"
            "  Point p(3, 4);\n"
            "  int local = total + p.x;\n"
            "  return add(total, local) + global_counter;\n"
            "}\n"
        );
        write(use_file, base);

        Navigator nav;
        auto      at = [&](std::string marked)
        {
            auto c = cursor(std::move(marked));
            auto q = make_query(root, use_file, c.text, c.line, c.ch, utf8);
            (void)nav.prepare(q, true);
            return q;
        };
        auto with = [&](std::string const& needle_before,
                        std::string const& marker_line)
        {
            // marked copy of `base`: replaces the first occurrence of
            // needle_before by marker_line
            auto t = base;
            auto p = t.find(needle_before);
            t.replace(p, needle_before.size(), marker_line);
            return t;
        };

        // ── signatureHelp ──
        {
            auto r = nav.signature_help(at(with("add(1, 2);", "add(1, |2);")));
            check(
                has(r, "\"activeParameter\":1")
                    && has(r, "\"activeSignature\":0")
                    && has(r, "add(int a, int b)")
                    && has(r, "add(int a, int b, int c)")
                    && has(r, "Adds numbers"),
                "signatureHelp: overloads, active parameter after the first "
                "comma",
                r
            );
            check(
                has(r, "\"parameters\"") && has(r, "\"label\":["),
                "signatureHelp: parameter label offsets",
                r
            );
            auto r0 = nav.signature_help(at(with("add(1, 2);", "add(|1, 2);")));
            check(
                has(r0, "\"activeParameter\":0"),
                "signatureHelp: first argument",
                r0
            );
            auto r2 =
                nav.signature_help(at(with("add(1, 2);", "add(1, 2, |);")));
            check(
                has(r2, "\"activeSignature\":1")
                    && has(r2, "\"activeParameter\":2"),
                "signatureHelp: third argument selects the 3-parameter "
                "overload",
                r2
            );
            auto rn = nav.signature_help(
                at(with("add(1, 2);", "add(1, add(2, |3));"))
            );
            check(
                has(rn, "\"activeParameter\":1"),
                "signatureHelp: innermost call wins",
                rn
            );
            auto rc = nav.signature_help(
                at(with("Point p(3, 4);", "Point p(3, |4);"))
            );
            check(
                has(rc, "Point(int x, int y)")
                    && has(rc, "\"activeParameter\":1"),
                "signatureHelp: constructor via declaration",
                rc
            );
            check(
                nav.signature_help(at(with("add(1, 2);", "add(1, 2);|")))
                    == "null",
                "signatureHelp: after the closing paren is null"
            );
            check(
                nav.signature_help(at(
                    with("int total = add(1, 2);", "int total = \"add(1, |\";")
                )) == "null",
                "signatureHelp: inside a string is null"
            );
            check(
                nav.signature_help(at(with(
                    "int total = add(1, 2);",
                    "int total = /* add(1, | */ 0;"
                ))) == "null",
                "signatureHelp: inside a comment is null"
            );
            check(
                nav.signature_help(at(with(
                    "int total = add(1, 2);",
                    "if (total |) {}\n  int total2 = 0;"
                ))) == "null",
                "signatureHelp: `if (` is not a call"
            );
        }

        // ── references ──
        {
            auto q =
                at(with("int total = add(1, 2);", "int to|tal = add(1, 2);"));
            auto r = nav.references(q);
            check(
                count_of(r, "use.cpp") == 3,
                "references: local has declaration + 2 uses",
                r
            );
            q.include_declaration = false;
            r                     = nav.references(q);
            check(
                count_of(r, "use.cpp") == 2,
                "references: includeDeclaration=false drops the declaration",
                r
            );

            auto qa = at(with("add(total, local)", "ad|d(total, local)"));
            auto ra = nav.references(qa);
            check(
                count_of(ra, "lib.cppm") == 1 && count_of(ra, "use.cpp") == 2,
                "references: the 2-argument overload only (declaration + 2 "
                "calls)",
                ra
            );
            check(
                !has(ra, "other.cpp"),
                "references: a file that does not import the module is not a "
                "reference",
                ra
            );
            qa.include_declaration = false;
            ra                     = nav.references(qa);
            check(
                count_of(ra, "lib.cppm") == 0 && count_of(ra, "use.cpp") == 2,
                "references: declarations excluded across files",
                ra
            );

            auto qg = at(with("global_counter;", "global_|counter;"));
            auto rg = nav.references(qg);
            check(
                count_of(rg, "lib.cppm") == 1 && count_of(rg, "use.cpp") == 1
                    && !has(rg, "other.cpp"),
                "references: variable, unrelated same-named variable excluded",
                rg
            );

            auto qp = at(with("Point p(3, 4);", "Poi|nt p(3, 4);"));
            auto rp = nav.references(qp);
            // struct name, constructor, destructor name token, and the use
            check(
                count_of(rp, "lib.cppm") == 3 && count_of(rp, "use.cpp") == 1,
                "references: class includes ctor and dtor tokens",
                rp
            );

            auto qx = at(with("p.x;", "p.|x;"));
            auto rx = nav.references(qx);
            check(
                count_of(rx, "lib.cppm") == 1 && count_of(rx, "use.cpp") == 1,
                "references: member through a typed local",
                rx
            );

            check(
                nav.references(at(with("int total", "in|t total"))) == "[]",
                "references: keyword has none"
            );
        }

        // ── prepareRename ──
        {
            auto p = nav.prepare_rename(
                at(with("add(total, local)", "ad|d(total, local)"))
            );
            check(
                p.ok && has(p.json, "\"placeholder\":\"add\"")
                    && has(p.json, "\"range\""),
                "prepareRename: range and placeholder",
                p.json + p.error
            );
            auto pk = nav.prepare_rename(at(with("int total", "in|t total")));
            check(
                !pk.ok && !pk.error.empty(),
                "prepareRename: keyword is refused",
                pk.json
            );
            auto pm = nav.prepare_rename(at("import sig.|lib;\nint x;\n"));
            check(
                pm.ok && has(pm.json, "sig.lib"),
                "prepareRename: a workspace module is renamable",
                pm.error
            );
            auto pn = nav.prepare_rename(at("import nope.|x;\nint x;\n"));
            check(!pn.ok, "prepareRename: unknown module is refused", pn.json);
        }

        // ── rename ──
        {
            auto q =
                at(with("int total = add(1, 2);", "int to|tal = add(1, 2);"));
            q.new_name = "sum_total";
            auto r     = nav.rename(q);
            check(
                r.ok && count_of(r.json, "\"newText\":\"sum_total\"") == 3
                    && has(r.json, "\"changes\""),
                "rename local: 3 edits, `changes` form",
                r.json + r.error
            );

            q.new_name = "local";
            auto c1    = nav.rename(q);
            check(
                !c1.ok && has(c1.error, "local"),
                "rename local: collision with another local is refused",
                c1.error
            );
            q.new_name = "global_counter";
            auto c2    = nav.rename(q);
            check(
                !c2.ok,
                "rename local: capture of a visible global is refused",
                c2.error
            );
            q.new_name = "9lives";
            check(!nav.rename(q).ok, "rename: invalid identifier refused");
            q.new_name = "class";
            check(!nav.rename(q).ok, "rename: keyword refused");
            q.new_name = "total";
            auto same  = nav.rename(q);
            check(
                same.ok && same.json == "null",
                "rename to the same name is a no-op",
                same.json
            );

            // symbol across files, documentChanges + annotations for files that
            // are not open
            auto qs     = at(with("Point p(3, 4);", "Poi|nt p(3, 4);"));
            qs.new_name = "Vec";
            qs.edit_document_changes = true;
            qs.edit_annotations      = true;
            auto rs                  = nav.rename(qs);
            check(
                rs.ok && count_of(rs.json, "\"newText\":\"Vec\"") == 4,
                "rename class: struct, ctor, dtor and use",
                rs.json + rs.error
            );
            check(
                has(rs.json, "\"documentChanges\"")
                    && has(rs.json, "\"changeAnnotations\"")
                    && has(rs.json, "\"annotationId\":\"cppls.unopened\""),
                "rename: files that are not open get a confirmation annotation",
                rs.json
            );
            check(
                has(rs.json, "\"version\":null"),
                "rename: unopened file has a null version",
                rs.json
            );
            qs.edit_annotations      = false;
            qs.edit_document_changes = false;
            auto rs2                 = nav.rename(qs);
            check(
                rs2.ok && has(rs2.json, "\"changes\"")
                    && !has(rs2.json, "changeAnnotations"),
                "rename: plain `changes` form for simple clients",
                rs2.json
            );

            // member rename and conflicts
            auto qm     = at(with("p.x;", "p.|x;"));
            qm.new_name = "px";
            auto rm     = nav.rename(qm);
            check(
                rm.ok && count_of(rm.json, "\"newText\":\"px\"") == 2,
                "rename member: declaration and `p.x`",
                rm.json + rm.error
            );
            qm.new_name = "y";
            auto cm     = nav.rename(qm);
            check(
                !cm.ok && has(cm.error, "y"),
                "rename member: existing sibling is a conflict",
                cm.error
            );

            auto qa     = at(with("add(total, local)", "ad|d(total, local)"));
            qa.new_name = "plus";
            auto ra     = nav.rename(qa);
            check(
                ra.ok && count_of(ra.json, "\"newText\":\"plus\"") == 4,
                "rename overloads together",
                ra.json + ra.error
            );
            qa.new_name = "global_counter";
            check(
                !nav.rename(qa).ok,
                "rename function onto an existing name is refused"
            );

            // read-only roots (standard library) cannot be edited
            qa.new_name       = "plus";
            qa.readonly_roots = {root.string()};
            auto ro           = nav.rename(qa);
            check(
                !ro.ok,
                "rename: read-only root is refused",
                ro.json + ro.error
            );
            auto prr = [&]
            {
                auto c = qa;
                return nav.prepare_rename(c);
            }();
            check(
                !prr.ok,
                "prepareRename: read-only root is refused",
                prr.json
            );
        }

        // ── russian messages ──
        {
            auto q =
                at(with("int total = add(1, 2);", "int to|tal = add(1, 2);"));
            q.new_name = "1x";
            q.russian  = true;
            auto r     = nav.rename(q);
            check(
                !r.ok && has(r.error, "идентификатор"),
                "rename: refusal text is localized",
                r.error
            );
        }

        fs::remove_all(root);
    }

    // ── templates, subscripts, overloads, comments, modules ──────────────────

    void run_semantics()
    {
        auto root = fs::temp_directory_path() / "cppls_nav_sem_test";
        fs::remove_all(root);
        write(
            root / "tpl.cppm",
            "export module tpl.lib;\n"
            "export struct Item { int value; void ping(); };\n"
            "export template <class T> struct Holder {\n"
            "  T item;\n"
            "  T& at(int i);\n"
            "  T& operator[](int i);\n"
            "  T get() const;\n"
            "};\n"
            "export template <class T> struct Derived2 : Holder<T> {};\n"
        );
        write(
            root / "ov.cppm",
            "export module ov.lib;\n"
            "import tpl.lib;\n"
            "/// Calls put with every element\n"
            "export void put(int v);\n"
            "export void put(std::string s);\n"
            "export void put(Item it);\n"
            "export void put(int a, int b);\n"
        );
        auto        file = root / "use.cpp";
        auto        utf8 = cppls::text::Encoding::Utf8;
        std::string base = "import tpl.lib;\n"
                           "import ov.lib;\n"
                           "void f() {\n"
                           "  Holder<Item> h;\n"
                           "  Derived2<Item> d;\n"
                           "  Item it;\n"
                           "  put(1);\n"
                           "  put(\"s\");\n"
                           "  put(it);\n"
                           "  put(1, 2);\n"
                           "  h.item.value;\n"
                           "}\n";
        write(file, base);
        Navigator nav;
        auto      at = [&](std::string marked)
        {
            auto c = cursor(std::move(marked));
            auto q = make_query(root, file, c.text, c.line, c.ch, utf8);
            (void)nav.prepare(q, true);
            return q;
        };
        auto with = [&](std::string const& needle, std::string const& marked)
        {
            auto t = base;
            t.replace(t.find(needle), needle.size(), marked);
            return t;
        };

        // template arguments flow into member types
        auto c1 = nav.completion(at(with("h.item.value;", "h.item.|")));
        check(
            has(c1, "\"label\":\"ping\"") && has(c1, "\"label\":\"value\""),
            "completion: member typed by a template parameter "
            "(Holder<Item>::item)",
            c1
        );
        auto c2 = nav.completion(at(with("h.item.value;", "h[0].|")));
        check(
            has(c2, "\"label\":\"ping\""),
            "completion: operator[] result with T=Item",
            c2
        );
        auto c3 = nav.completion(at(with("h.item.value;", "h.at(1).|")));
        check(
            has(c3, "\"label\":\"ping\""),
            "completion: method returning T&",
            c3
        );
        auto c4 = nav.completion(at(with("h.item.value;", "d.get().|")));
        check(
            has(c4, "\"label\":\"ping\""),
            "completion: member inherited from Holder<T> through "
            "Derived2<Item>",
            c4
        );
        auto hv = nav.hover(at(with("h.item.value;", "h.item.va|lue;")));
        check(
            has(hv, "int value"),
            "hover: member reached through a template parameter",
            hv
        );

        // overload selection by argument types and arity
        auto d_str = nav.definition(at(with("put(\"s\");", "pu|t(\"s\");")));
        check(
            count_of(d_str, "ov.cppm") == 1 && has(d_str, "\"line\":4"),
            "definition: string literal picks put(std::string)",
            d_str
        );
        auto d_int = nav.definition(at(with("put(1);", "pu|t(1);")));
        check(
            count_of(d_int, "ov.cppm") == 1 && has(d_int, "\"line\":3"),
            "definition: int literal picks put(int)",
            d_int
        );
        auto d_item = nav.definition(at(with("put(it);", "pu|t(it);")));
        check(
            count_of(d_item, "ov.cppm") == 1 && has(d_item, "\"line\":5"),
            "definition: a local of record type picks put(Item)",
            d_item
        );
        auto d_two = nav.definition(at(with("put(1, 2);", "pu|t(1, 2);")));
        check(
            count_of(d_two, "ov.cppm") == 1 && has(d_two, "\"line\":6"),
            "definition: arity picks put(int, int)",
            d_two
        );
        auto refs = nav.references(at(with("put(it);", "pu|t(it);")));
        check(
            count_of(refs, "ov.cppm") == 1 && count_of(refs, "use.cpp") == 1,
            "references: only the overload under the cursor",
            refs
        );
        auto sig = nav.signature_help(at(with("put(it);", "put(it, |);")));
        check(
            has(sig, "\"activeSignature\":3"),
            "signatureHelp: second argument selects the 2-parameter overload",
            sig
        );
        auto sig2 = nav.signature_help(at(with("put(it);", "put(\"x|\");")));
        check(
            sig2 == "null",
            "signatureHelp: cursor inside a string literal argument",
            sig2
        );

        // rename: every overload, and the documentation comment that mentions
        // it
        auto q                  = at(with("put(it);", "pu|t(it);"));
        q.new_name              = "emit";
        q.edit_document_changes = true;
        q.edit_annotations      = true;
        auto r                  = nav.rename(q);
        check(
            r.ok && count_of(r.json, "\"newText\":\"emit\"") == 9,
            "rename: 4 declarations, 4 calls and 1 comment mention",
            r.json + r.error
        );
        check(
            has(r.json, "\"annotationId\":\"cppls.comments\"")
                && has(r.json, "Mentions in documentation comments"),
            "rename: comment edits are annotated",
            r.json
        );
        q.edit_annotations = false;
        auto r2            = nav.rename(q);
        check(
            r2.ok && count_of(r2.json, "\"newText\":\"emit\"") == 9
                && !has(r2.json, "annotationId"),
            "rename: comment edits without annotation support",
            r2.json + r2.error
        );

        // module rename
        auto qm = at(with("import ov.lib;", "import ov.|lib;"));
        auto pm = nav.prepare_rename(qm);
        check(
            pm.ok && has(pm.json, "\"placeholder\":\"ov.lib\""),
            "prepareRename: module name",
            pm.json + pm.error
        );
        qm.new_name = "ov.api";
        auto rm     = nav.rename(qm);
        check(
            rm.ok && count_of(rm.json, "\"newText\":\"ov.api\"") == 2
                && has(rm.json, "ov.cppm") && has(rm.json, "use.cpp"),
            "rename module: declaration and import",
            rm.json + rm.error
        );
        qm.new_name = "tpl.lib";
        check(
            !nav.rename(qm).ok,
            "rename module onto an existing module is refused"
        );
        qm.new_name = "9.bad";
        check(!nav.rename(qm).ok, "rename module: invalid name refused");

        fs::remove_all(root);
    }

}  // namespace

int main()
{
    run();
    run_sig_refs_rename();
    run_semantics();
    if (failures)
    {
        std::println("cppls nav tests FAILED ({} failures)", failures);
        return 1;
    }
    std::println("cppls nav tests PASSED");
    return 0;
}
