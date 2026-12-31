/*
    NextOS - Contracts
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Vela.Wire;
import Vela.Crypto;
import Vela.Parser;

// Freestanding zero-allocation exact dependency binder & borrowed-memory window
// calculator conforming to RFC-0004 §§5.2, 6.3, and 11.1.
// Zero preprocessor directives, zero heap.

export namespace next::vela {

// RFC-0004 §6.3: W(e) = P + R(state_e) + R(scratch_e) + stack_e + C(M).
[[nodiscard]] constexpr auto compute_export_window(u64 page_bytes, u64 state, u64 scratch,
                                                   u64 stack, u64 child_max, u64& out_window) noexcept -> bool {
    u64 r_state = 0ull, r_scratch = 0ull;
    if (!checked_round_up(state, page_bytes, r_state)) return false;
    if (!checked_round_up(scratch, page_bytes, r_scratch)) return false;
    u64 total = page_bytes;
    if (!checked_add(total, r_state, total)) return false;
    if (!checked_add(total, r_scratch, total)) return false;
    if (!checked_add(total, stack, total)) return false;
    if (!checked_add(total, child_max, total)) return false;
    out_window = total;
    return true;
}

// RFC-0004 §6.4 step 2: quota = W + R(input_len) + R(output_cap).
[[nodiscard]] constexpr auto compute_call_quota(u64 window_bytes, u64 input_len,
                                                u64 output_cap, u64 page_bytes, u64& out_quota) noexcept -> bool {
    u64 r_in = 0ull, r_out = 0ull;
    if (!checked_round_up(input_len, page_bytes, r_in)) return false;
    if (!checked_round_up(output_cap, page_bytes, r_out)) return false;
    u64 total = window_bytes;
    if (!checked_add(total, r_in, total)) return false;
    if (!checked_add(total, r_out, total)) return false;
    out_quota = total;
    return true;
}

struct ResolvedSlot {
    u32      provider_node{0u};
    u32      give_index{0u};
    u64      target_rva{0ull};
    u64      window_bytes{0ull};
    CallMode mode{CallMode::Isolated};
};

struct BindNodeInput {
    ParsedImage const* image{nullptr};
    CallMode           requested_mode{CallMode::Isolated};
};

struct BindConfig {
    TargetProfile const* target{nullptr};
    ByteSlice const*     root_requests{nullptr};
    u32                  root_request_count{0u};
    Digest32 const*      revoked_builds{nullptr};
    usize                revoked_count{0u};
    Digest32 const*      trusted_direct_builds{nullptr};
    usize                trusted_direct_count{0u};
    bool                 require_no_unused_rays{true};
};

struct BindResult {
    u32 total_imports{0u};
    u32 max_depth{0u};
    u64 root_child_max{0ull};
    u64 meta_table_bytes{0ull};
};

namespace detail::binder {

[[nodiscard]] inline auto is_digest_in(Digest32 const& d, Digest32 const* list, usize n) noexcept -> bool {
    for (usize i = 0u; i < n; ++i) {
        if (digest_eq(d, list[i])) return true;
    }
    return false;
}

[[nodiscard]] inline auto find_give_by_name(ParsedImage const& img, StrView target_name,
                                            u32& out_idx, GiveEntry& out_give) noexcept -> bool {
    if (!img.give.present || img.give.count == 0ull) return false;
    u64 lo = 0ull;
    u64 hi = img.give.count;
    while (lo < hi) {
        u64 const mid = lo + (hi - lo) / 2ull;
        GiveEntry g{};
        if (!img.give_entry(mid, g)) return false;
        StrView gn{};
        if (!img.name_at(g.name, gn)) return false;
        int const cmp = str_cmp(gn, target_name);
        if (cmp == 0) {
            out_idx = static_cast<u32>(mid);
            out_give = g;
            return true;
        }
        if (cmp < 0) lo = mid + 1ull;
        else hi = mid;
    }
    return false;
}

} // namespace detail::binder

// Bind a Vela root (or standalone Ray graph if nodes[root_index] is a Ray)
// against its resolved Ray nodes. Max 257 nodes (1 Vela + up to 256 Rays).
// Optional caller-provided out_slots receives flattened slots for node root_index
// first (or all nodes via out_node_slot_offsets).
[[nodiscard]] inline auto bind_graph(BindNodeInput const* nodes, usize node_count,
                                     u32 root_index, BindConfig const& cfg,
                                     BindResult& out_res,
                                     ResolvedSlot* out_root_slots = nullptr,
                                     usize out_root_slot_cap = 0u,
                                     LoadDiag* diag = nullptr) noexcept -> LoadError {
    out_res = {};
    if (diag) *diag = {};

    if (!nodes || node_count == 0u || node_count > kMaxGraphRays + 1u) {
        set_diag(diag, LoadError::E_GRAPH, Stage::Bind);
        return LoadError::E_GRAPH;
    }
    if (root_index >= node_count) {
        set_diag(diag, LoadError::E_GRAPH, Stage::Bind);
        return LoadError::E_GRAPH;
    }

    u32 ray_count = 0u;
    u64 total_imports = 0ull;
    u64 total_meta = 0ull;

    for (usize i = 0u; i < node_count; ++i) {
        if (!nodes[i].image) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Bind, 0u, static_cast<u32>(i));
            return LoadError::E_LAYOUT;
        }
        ParsedImage const& img = *nodes[i].image;
        if (detail::binder::is_digest_in(img.header.build_id, cfg.revoked_builds, cfg.revoked_count)) {
            set_diag(diag, LoadError::E_REVOKED_BUILD, Stage::Bind, 0u, static_cast<u32>(i), &img.header.build_id);
            return LoadError::E_REVOKED_BUILD;
        }
        if (img.kind() == ImageKind::Ray) {
            ++ray_count;
            if (ray_count > kMaxGraphRays) {
                set_diag(diag, LoadError::E_GRAPH, Stage::Bind, 0u, static_cast<u32>(i), &img.header.build_id);
                return LoadError::E_GRAPH;
            }
        } else if (static_cast<u32>(i) != root_index) {
            // Multiple Vela executables in a single graph are forbidden.
            set_diag(diag, LoadError::E_GRAPH, Stage::Bind, 0u, static_cast<u32>(i), &img.header.build_id);
            return LoadError::E_GRAPH;
        }
        if (!checked_add(total_imports, img.take.count, total_imports) || total_imports > kMaxGraphImports) {
            set_diag(diag, LoadError::E_QUOTA, Stage::Bind, static_cast<u32>(DirType::Take), static_cast<u32>(i), &img.header.build_id);
            return LoadError::E_QUOTA;
        }
        if (!checked_add(total_meta, img.meta_table_bytes, total_meta) || total_meta > kMaxMetaTablesBytes) {
            set_diag(diag, LoadError::E_QUOTA, Stage::Bind, 0u, static_cast<u32>(i), &img.header.build_id);
            return LoadError::E_QUOTA;
        }
    }

    // Check unique (module_id, major) among all Ray nodes.
    for (usize i = 0u; i < node_count; ++i) {
        if (nodes[i].image->kind() != ImageKind::Ray) continue;
        VelaHeader const& hi = nodes[i].image->header;
        for (usize j = i + 1u; j < node_count; ++j) {
            if (nodes[j].image->kind() != ImageKind::Ray) continue;
            VelaHeader const& hj = nodes[j].image->header;
            if (digest_eq(hi.module_id, hj.module_id) && hi.api_major == hj.api_major) {
                set_diag(diag, LoadError::E_GRAPH, Stage::Bind, 0u, static_cast<u32>(j), &hj.build_id);
                return LoadError::E_GRAPH;
            }
        }
    }

    ParsedImage const& root = *nodes[root_index].image;

    // Validate root ASK table against canonical Manifest requests[i] (when Vela).
    if (root.kind() == ImageKind::Vela && (cfg.root_requests != nullptr || cfg.root_request_count != 0u || root.ask.present)) {
        if (root.ask.count != cfg.root_request_count) {
            set_diag(diag, LoadError::E_CONTRACT, Stage::Ask, static_cast<u32>(DirType::Ask), 0u, &root.header.build_id);
            return LoadError::E_CONTRACT;
        }
        for (u32 i = 0u; i < cfg.root_request_count; ++i) {
            AskEntry a{};
            if (!root.ask_entry(i, a) || a.request != i) {
                set_diag(diag, LoadError::E_CONTRACT, Stage::Ask, static_cast<u32>(DirType::Ask), i, &root.header.build_id);
                return LoadError::E_CONTRACT;
            }
            if (!cfg.root_requests) {
                set_diag(diag, LoadError::E_CONTRACT, Stage::Ask, static_cast<u32>(DirType::Ask), i, &root.header.build_id);
                return LoadError::E_CONTRACT;
            }
            Digest32 const expected = crypto::sha256(cfg.root_requests[i]);
            if (!digest_eq(a.digest, expected)) {
                set_diag(diag, LoadError::E_CONTRACT, Stage::Ask, static_cast<u32>(DirType::Ask), i, &root.header.build_id);
                return LoadError::E_CONTRACT;
            }
        }
    }

    // Resolve NEED adjacency for each node (max 257 nodes x 256 needs? Avoid 256KB stack; resolve on demand + cache DFS state).
    // Verify direct mode policy on Ray nodes requested directly by root.
    for (usize i = 0u; i < node_count; ++i) {
        if (nodes[i].requested_mode == CallMode::Direct) {
            ParsedImage const& img = *nodes[i].image;
            bool const flag_ok = (img.header.flags & kHeaderFlagDirectOk) != 0u;
            bool const pol_ok  = cfg.target ? cfg.target->allow_direct : false;
            bool const trust_ok = (cfg.trusted_direct_count > 0u) &&
                                  detail::binder::is_digest_in(img.header.build_id, cfg.trusted_direct_builds, cfg.trusted_direct_count);
            if (!flag_ok || !pol_ok || !trust_ok) {
                set_diag(diag, LoadError::E_POLICY, Stage::Bind, 0u, static_cast<u32>(i), &img.header.build_id);
                return LoadError::E_POLICY;
            }
        }
    }

    // Helper: resolve a single NEED entry of node `u`.
    auto resolve_need = [&](usize u, u64 need_idx, u32& out_prov, LoadError& err) noexcept -> bool {
        ParsedImage const& img = *nodes[u].image;
        NeedEntry n{};
        if (!img.need_entry(need_idx, n)) {
            err = LoadError::E_BOUNDS;
            set_diag(diag, err, Stage::Bind, static_cast<u32>(DirType::Need), static_cast<u32>(need_idx), &img.header.build_id);
            return false;
        }
        // Check revoked first even if missing in dictionary.
        if (detail::binder::is_digest_in(n.build_id, cfg.revoked_builds, cfg.revoked_count)) {
            err = LoadError::E_REVOKED_BUILD;
            set_diag(diag, err, Stage::Bind, static_cast<u32>(DirType::Need), static_cast<u32>(need_idx), &n.build_id);
            return false;
        }
        for (usize j = 0u; j < node_count; ++j) {
            ParsedImage const& cand = *nodes[j].image;
            if (digest_eq(cand.header.module_id, n.module_id) && cand.header.api_major == n.major) {
                if (cand.kind() != ImageKind::Ray) {
                    err = LoadError::E_GRAPH;
                    set_diag(diag, err, Stage::Bind, static_cast<u32>(DirType::Need), static_cast<u32>(need_idx), &img.header.build_id);
                    return false;
                }
                if (!digest_eq(cand.header.build_id, n.build_id) ||
                    cand.header.api_minor < n.min_minor ||
                    cand.header.api_minor > n.max_minor) {
                    err = LoadError::E_IMPORT;
                    set_diag(diag, err, Stage::Bind, static_cast<u32>(DirType::Need), static_cast<u32>(need_idx), &cand.header.build_id);
                    return false;
                }
                // Check ISA, page granularity, ABI, and CPU compatibility.
                if (cand.header.isa != img.header.isa ||
                    cand.header.page_shift != img.header.page_shift ||
                    cand.header.abi != img.header.abi) {
                    err = LoadError::E_TARGET;
                    set_diag(diag, err, Stage::Bind, static_cast<u32>(DirType::Need), static_cast<u32>(need_idx), &cand.header.build_id);
                    return false;
                }
                if (cfg.target) {
                    if ((cand.header.cpu & ~cfg.target->supported_cpu) != 0ull) {
                        err = LoadError::E_TARGET;
                        set_diag(diag, err, Stage::Bind, static_cast<u32>(DirType::Need), static_cast<u32>(need_idx), &cand.header.build_id);
                        return false;
                    }
                } else if (cand.header.cpu != img.header.cpu) {
                    err = LoadError::E_TARGET;
                    set_diag(diag, err, Stage::Bind, static_cast<u32>(DirType::Need), static_cast<u32>(need_idx), &cand.header.build_id);
                    return false;
                }
                out_prov = static_cast<u32>(j);
                return true;
            }
        }
        err = LoadError::E_IMPORT;
        set_diag(diag, err, Stage::Bind, static_cast<u32>(DirType::Need), static_cast<u32>(need_idx), &img.header.build_id);
        return false;
    };

    // First verify all NEED & TAKE edges structurally and semantically, while tracking reachability and cycles.
    // Iterative DFS using explicit stack (max 257 nodes) avoids deep C recursion.
    u8  color[257]{};     // 0=unvisited, 1=visiting, 2=done
    u32 topo_order[257]{};
    usize topo_len = 0u;
    u32 dfs_node[257]{};
    u64 dfs_next_need[257]{};
    usize sp = 0u;

    auto start_dfs = [&](u32 start, LoadError& err) noexcept -> bool {
        color[start] = 1u;
        dfs_node[sp] = start;
        dfs_next_need[sp] = 0ull;
        ++sp;
        while (sp > 0u) {
            u32 const u = dfs_node[sp - 1u];
            ParsedImage const& img = *nodes[u].image;
            u64 const ni = dfs_next_need[sp - 1u];
            if (ni < img.need.count) {
                dfs_next_need[sp - 1u] = ni + 1ull;
                u32 v = 0u;
                if (!resolve_need(u, ni, v, err)) return false;
                if (color[v] == 1u) {
                    err = LoadError::E_GRAPH;
                    set_diag(diag, err, Stage::Bind, static_cast<u32>(DirType::Need), static_cast<u32>(ni), &img.header.build_id);
                    return false;
                }
                if (color[v] == 0u) {
                    if (sp >= 257u) {
                        err = LoadError::E_GRAPH;
                        set_diag(diag, err, Stage::Bind, 0u, v);
                        return false;
                    }
                    color[v] = 1u;
                    dfs_node[sp] = v;
                    dfs_next_need[sp] = 0ull;
                    ++sp;
                }
            } else {
                color[u] = 2u;
                topo_order[topo_len++] = u;
                --sp;
            }
        }
        return true;
    };

    LoadError err = LoadError::Ok;
    if (!start_dfs(root_index, err)) return err;

    // Check unreachable/extra Ray modules.
    if (cfg.require_no_unused_rays) {
        for (usize i = 0u; i < node_count; ++i) {
            if (color[i] == 0u) {
                set_diag(diag, LoadError::E_GRAPH, Stage::Bind, 0u, static_cast<u32>(i), &nodes[i].image->header.build_id);
                return LoadError::E_GRAPH;
            }
        }
    } else {
        // Still cycle-check remaining nodes if caller relaxed unused-ray policy.
        for (usize i = 0u; i < node_count; ++i) {
            if (color[i] == 0u && !start_dfs(static_cast<u32>(i), err)) return err;
        }
    }

    // Reverse topological pass (dependencies appear earlier in topo_order):
    // compute chain depth, C(M), and base window W_base(M) = P + max(R(state_e)+R(scratch_e)+stack_e) + C(M),
    // and validate every TAKE against provider GIVE (name, contract SHA-256, min_revision).
    u32 depth[257]{};
    u64 child_max[257]{};
    u64 node_max_w[257]{};

    for (usize t = 0u; t < topo_len; ++t) {
        u32 const u = topo_order[t];
        ParsedImage const& img = *nodes[u].image;

        u32 max_child_depth = 0u;
        u64 c_m = 0ull;

        for (u64 ti = 0u; ti < img.take.count; ++ti) {
            TakeEntry tk{};
            if (!img.take_entry(ti, tk)) {
                set_diag(diag, LoadError::E_BOUNDS, Stage::Bind, static_cast<u32>(DirType::Take), static_cast<u32>(ti), &img.header.build_id);
                return LoadError::E_BOUNDS;
            }
            u32 prov = 0u;
            if (!resolve_need(u, tk.need, prov, err)) return err;
            ParsedImage const& pimg = *nodes[prov].image;

            StrView tname{};
            if (!img.name_at(tk.name, tname)) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Bind, static_cast<u32>(DirType::Take), static_cast<u32>(ti), &img.header.build_id);
                return LoadError::E_LAYOUT;
            }
            u32 gidx = 0u;
            GiveEntry gv{};
            if (!detail::binder::find_give_by_name(pimg, tname, gidx, gv)) {
                set_diag(diag, LoadError::E_IMPORT, Stage::Bind, static_cast<u32>(DirType::Take), static_cast<u32>(ti), &pimg.header.build_id);
                return LoadError::E_IMPORT;
            }
            if (!digest_eq(gv.contract, tk.contract) || gv.revision < tk.min_revision) {
                set_diag(diag, LoadError::E_CONTRACT, Stage::Bind, static_cast<u32>(DirType::Take), static_cast<u32>(ti), &pimg.header.build_id);
                return LoadError::E_CONTRACT;
            }
            u64 target_w = 0ull;
            if (!compute_export_window(pimg.page_bytes, gv.state, gv.scratch, gv.stack, child_max[prov], target_w)) {
                set_diag(diag, LoadError::E_BOUNDS, Stage::Window, static_cast<u32>(DirType::Give), gidx, &pimg.header.build_id);
                return LoadError::E_BOUNDS;
            }
            if (target_w > c_m) c_m = target_w;
            if (depth[prov] > max_child_depth) max_child_depth = depth[prov];

            if (u == root_index && out_root_slots && ti < out_root_slot_cap) {
                // Any call from an isolated Ray is forced to isolated (§6.1).
                CallMode effective_mode = nodes[prov].requested_mode;
                if (img.kind() == ImageKind::Ray && nodes[u].requested_mode == CallMode::Isolated) {
                    effective_mode = CallMode::Isolated;
                }
                out_root_slots[ti] = { prov, gidx, gv.target_rva, target_w, effective_mode };
            }
        }

        child_max[u] = c_m;
        if (img.kind() == ImageKind::Ray) {
            u32 const d = max_child_depth + 1u;
            if (d > kMaxGraphDepth) {
                set_diag(diag, LoadError::E_GRAPH, Stage::Bind, 0u, u, &img.header.build_id);
                return LoadError::E_GRAPH;
            }
            depth[u] = d;

            u64 mw = 0ull;
            for (u64 gi = 0u; gi < img.give.count; ++gi) {
                GiveEntry gv{};
                if (!img.give_entry(gi, gv)) {
                    set_diag(diag, LoadError::E_BOUNDS, Stage::Window, static_cast<u32>(DirType::Give), static_cast<u32>(gi), &img.header.build_id);
                    return LoadError::E_BOUNDS;
                }
                u64 w = 0ull;
                if (!compute_export_window(img.page_bytes, gv.state, gv.scratch, gv.stack, c_m, w)) {
                    set_diag(diag, LoadError::E_BOUNDS, Stage::Window, static_cast<u32>(DirType::Give), static_cast<u32>(gi), &img.header.build_id);
                    return LoadError::E_BOUNDS;
                }
                if (w > mw) mw = w;
            }
            node_max_w[u] = mw;
        } else {
            depth[u] = max_child_depth;
            if (depth[u] > kMaxGraphDepth) {
                set_diag(diag, LoadError::E_GRAPH, Stage::Bind, 0u, u, &img.header.build_id);
                return LoadError::E_GRAPH;
            }
        }
    }

    (void)node_max_w;
    out_res.total_imports    = static_cast<u32>(total_imports);
    out_res.max_depth        = depth[root_index];
    out_res.root_child_max   = child_max[root_index];
    out_res.meta_table_bytes = total_meta;
    return LoadError::Ok;
}

} // namespace next::vela
