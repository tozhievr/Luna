// RFC-0001 §6, Appendix A: query-based incremental model.
//
// Pure memoized functions with automatic dependency tracking, revision
// counter and "early cutoff" (a recomputed value with an unchanged content
// hash does not wake its dependents). A Db instance is single-threaded: each
// analysis worker owns one. Cancellation (R5) is cooperative via CancelToken.
export module cppls.query;

import std;

export namespace cppls::query
{

    using Hash     = std::uint64_t;
    using Revision = std::uint64_t;
    using Key      = std::string;

    [[nodiscard]] constexpr Hash fnv1a(
        std::string_view s,
        Hash             seed = 0xcbf2'9ce4'8422'2325ull
    ) noexcept
    {
        for (unsigned char c : s)
        {
            seed ^= c;
            seed *= 0x100'0000'01b3ull;
        }
        return seed;
    }

    [[nodiscard]] constexpr Hash combine(Hash a, Hash b) noexcept
    {
        return a ^ (b + 0x9e37'79b9'7f4a'7c15ull + (a << 6) + (a >> 2));
    }

    // ── Cancellation (R5) ────────────────────────────────────────────────────

    struct Cancelled final : std::exception
    {
        [[nodiscard]] char const* what() const noexcept override
        {
            return "query cancelled";
        }
    };

    struct CycleError final : std::runtime_error
    {
        explicit CycleError(std::string const& k)
            : std::runtime_error("query cycle at " + k)
        {}
    };

    class CancelToken
    {
      public:

        CancelToken()
            : flag_(std::make_shared<std::atomic<bool>>(false))
        {}

        void request() const noexcept
        {
            flag_->store(true, std::memory_order_release);
        }

        [[nodiscard]] bool requested() const noexcept
        {
            return flag_->load(std::memory_order_acquire);
        }

        void throw_if_requested() const
        {
            if (requested())
            {
                throw Cancelled{};
            }
        }

      private:

        std::shared_ptr<std::atomic<bool>> flag_;
    };

    // ── Hashing of query results ─────────────────────────────────────────────

    template <class V>
    [[nodiscard]] Hash hash_of(V const& v)
    {
        if constexpr (requires {
                          {
                              v.content_hash()
                          } -> std::convertible_to<Hash>;
                      })
        {
            return v.content_hash();
        }
        else if constexpr (requires { std::hash<V>{}(v); })
        {
            return static_cast<Hash>(std::hash<V>{}(v));
        }
        else
        {
            static_assert(
                sizeof(V) == 0,
                "query value needs content_hash() or std::hash"
            );
        }
    }

    template <class T>
    [[nodiscard]] Hash hash_of(std::vector<T> const& v)
    {
        Hash h = fnv1a("vec");
        for (auto const& e : v)
        {
            h = combine(h, hash_of(e));
        }
        return h;
    }

    // ── Database ─────────────────────────────────────────────────────────────

    struct Stats
    {
        std::uint64_t computes  = 0;  // closures actually executed
        std::uint64_t memo_hits = 0;  // verified in current revision
        std::uint64_t cutoffs = 0;  // deps verified unchanged without recompute
        std::uint64_t early_cutoff = 0;  // recomputed, value hash unchanged
    };

    class Db
    {
      public:

        explicit Db(CancelToken token = {})
            : token_(std::move(token))
        {}

        [[nodiscard]] Revision revision() const noexcept
        {
            return rev_;
        }

        [[nodiscard]] Stats const& stats() const noexcept
        {
            return stats_;
        }

        [[nodiscard]] CancelToken const& token() const noexcept
        {
            return token_;
        }

        void set_token(CancelToken t)
        {
            token_ = std::move(t);
        }

        // R5: poll in long loops of Sema / constexpr / instantiation.
        void check_cancelled() const
        {
            token_.throw_if_requested();
        }

        // Inputs: changing the hash bumps the revision.
        template <class V>
        bool set_input(Key const& key, V value)
        {
            Hash h  = hash_of(value);
            auto it = memos_.find(key);
            if (it == memos_.end())
            {
                ++rev_;
                Memo m;
                m.input       = true;
                m.value       = std::make_shared<V>(std::move(value));
                m.value_hash  = h;
                m.changed_at  = rev_;
                m.verified_at = rev_;
                memos_.emplace(key, std::move(m));
                return true;
            }
            Memo& m = it->second;
            if (m.value && m.value_hash == h)
            {
                return false;
            }
            ++rev_;
            m.input       = true;
            m.value       = std::make_shared<V>(std::move(value));
            m.value_hash  = h;
            m.changed_at  = rev_;
            m.verified_at = rev_;
            return true;
        }

        template <class V>
        [[nodiscard]] V const& input(Key const& key)
        {
            auto it = memos_.find(key);
            if (it == memos_.end() || !it->second.input)
            {
                throw std::logic_error("missing input query: " + key);
            }
            record_dep(key);
            return *std::static_pointer_cast<V>(it->second.value);
        }

        // Derived query. `fn` must be a pure function of other queries/inputs.
        template <class V, class F>
        [[nodiscard]] V const& get(Key const& key, F fn)
        {
            check_cancelled();
            auto it = memos_.find(key);
            if (it == memos_.end())
            {
                Memo m;
                m.recompute = [fn = std::move(fn), key](
                                  Db& db
                              ) -> std::pair<std::shared_ptr<void>, Hash>
                {
                    auto v = std::make_shared<V>(fn(db));
                    Hash h = hash_of(*v);
                    return {std::static_pointer_cast<void>(std::move(v)), h};
                };
                it = memos_.emplace(key, std::move(m)).first;
            }
            ensure(key);
            record_dep(key);
            return *std::static_pointer_cast<V>(memos_.find(key)->second.value);
        }

        void invalidate(Key const& key)
        {
            memos_.erase(key);
        }

        [[nodiscard]] std::size_t size() const noexcept
        {
            return memos_.size();
        }

        // Drops derived memos not verified within the last `keep` revisions
        // (LRU-ish, §12.4).
        std::size_t evict_stale(Revision keep)
        {
            std::size_t n = 0;
            for (auto it = memos_.begin(); it != memos_.end();)
            {
                if (!it->second.input && it->second.verified_at + keep < rev_)
                {
                    it = memos_.erase(it);
                    ++n;
                }
                else
                {
                    ++it;
                }
            }
            return n;
        }

      private:

        struct Memo
        {
            bool                  input = false;
            std::shared_ptr<void> value;
            Hash                  value_hash  = 0;
            Revision              verified_at = 0;
            Revision              changed_at  = 0;
            std::vector<Key>      deps;
            std::function<std::pair<std::shared_ptr<void>, Hash>(Db&)>
                recompute;
        };

        struct Frame
        {
            Key              key;
            std::vector<Key> deps;
        };

        void record_dep(Key const& key)
        {
            if (stack_.empty())
            {
                return;
            }
            auto& d = stack_.back().deps;
            if (std::find(d.begin(), d.end(), key) == d.end())
            {
                d.push_back(key);
            }
        }

        void ensure(Key const& key)
        {
            check_cancelled();
            Memo& m = memos_.at(key);
            if (m.verified_at == rev_ && m.value)
            {
                ++stats_.memo_hits;
                return;
            }
            if (m.input)
            {
                m.verified_at = rev_;
                return;
            }
            for (auto const& f : stack_)
            {
                if (f.key == key)
                {
                    throw CycleError(key);
                }
            }

            if (m.value)
            {
                // Deep verify: if no dependency changed since we last verified,
                // cut off.
                Revision         since   = m.verified_at;
                bool             changed = false;
                std::vector<Key> deps =
                    m.deps;  // copy: ensure() may rehash memos_
                stack_.push_back(Frame{key, {}});

                struct Pop
                {
                    Db* d;

                    ~Pop()
                    {
                        d->stack_.pop_back();
                    }
                } pop{this};

                for (auto const& d : deps)
                {
                    auto dit = memos_.find(d);
                    if (dit == memos_.end())
                    {
                        changed = true;
                        break;
                    }
                    if (!dit->second.input && !dit->second.recompute)
                    {
                        changed = true;
                        break;
                    }
                    ensure(d);
                    if (memos_.at(d).changed_at > since)
                    {
                        changed = true;
                        break;
                    }
                }
                if (!changed)
                {
                    memos_.at(key).verified_at = rev_;
                    ++stats_.cutoffs;
                    return;
                }
            }
            recompute(key);
        }

        void recompute(Key const& key)
        {
            auto fn = memos_.at(key).recompute;
            stack_.push_back(Frame{key, {}});
            std::pair<std::shared_ptr<void>, Hash> out;
            try
            {
                out = fn(*this);
            }
            catch (...)
            {
                stack_.pop_back();
                throw;
            }
            Frame fr = std::move(stack_.back());
            stack_.pop_back();
            ++stats_.computes;
            Memo& m    = memos_.at(key);
            bool  same = m.value && m.value_hash == out.second;
            if (same)
            {
                ++stats_.early_cutoff;
            }
            m.value       = std::move(out.first);
            m.value_hash  = out.second;
            m.deps        = std::move(fr.deps);
            m.verified_at = rev_;
            if (!same)
            {
                m.changed_at = rev_;
            }
        }

        std::unordered_map<Key, Memo> memos_;
        std::vector<Frame>            stack_;
        CancelToken                   token_;
        Stats                         stats_;
        Revision                      rev_ = 1;
    };

}  // namespace cppls::query
