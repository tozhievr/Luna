// Bounded one-shot delivery broker. Workers are caller-owned; no hidden
// threads.
export module light.ast.deferred;
import std;
export import light.ast.packet;

export namespace light::ast
{
    enum class DeliveryStatus : std::uint8_t
    {
        Committed,
        Stale,
        Rejected,
        Cancelled,
        Failed
    };
    enum class DeliveryPolicy : std::uint8_t
    {
        ExactRevision,
        SameSourceAndPath
    };

    struct DeliveryResult
    {
        DeliveryStatus status;
        std::uint64_t  revision = 0;
    };

    struct DeliveryTicket
    {
        std::uint64_t         broker = 0, serial = 0;
        friend constexpr bool operator==(DeliveryTicket, DeliveryTicket) =
            default;
    };

    struct DeliveryReceipt
    {
        DeliveryTicket                     ticket;
        std::shared_future<DeliveryResult> result;
    };

    struct BuildContext
    {
        Snapshot  base;
        NodePath  path;
        NodeId    expected;
        ByteRange range;

        [[nodiscard]] std::shared_ptr<Store> store() const noexcept
        {
            return base.store();
        }

        [[nodiscard]] SourceText source() const noexcept
        {
            return base.source();
        }
    };

    using DeferredBuilder =
        std::move_only_function<NodeId(BuildContext const&, std::stop_token)>;

    namespace deferred_detail
    {
        inline std::atomic<std::uint64_t> next_broker{1};
    }  // namespace deferred_detail

    class DeferredBroker final
    {
        enum class Phase : std::uint8_t
        {
            Queued,
            Running,
            Publishing,
            Cancelled
        };

        struct Work
        {
            BuildContext                 context;
            DeliveryPolicy               policy;
            DeferredBuilder              builder;
            std::promise<DeliveryResult> promise;
            std::stop_source             stop;
            Phase                        phase  = Phase::Queued;
            std::uint64_t                serial = 0;

            Work(BuildContext c, DeliveryPolicy p, DeferredBuilder b)
                : context(std::move(c))
                , policy(p)
                , builder(std::move(b))
            {}
        };

        std::uint64_t const id_ =
            store_detail::next_id(deferred_detail::next_broker);
        std::shared_ptr<Document> const document_;
        std::size_t const               max_pending_;
        mutable std::mutex              mutex_;
        std::map<std::uint64_t, std::shared_ptr<Work>>
                      work_;  // FIFO serial order
        std::uint64_t next_   = 1;
        bool          closed_ = false;

        [[nodiscard]] std::shared_ptr<Work> claim(DeliveryTicket ticket)
        {
            std::lock_guard lock(mutex_);
            if (closed_ || ticket.broker != id_)
            {
                return {};
            }
            auto i = work_.find(ticket.serial);
            if (i == work_.end() || i->second->phase != Phase::Queued)
            {
                return {};
            }
            i->second->phase = Phase::Running;
            return i->second;
        }

        [[nodiscard]] std::shared_ptr<Work> claim_next()
        {
            std::lock_guard lock(mutex_);
            if (closed_)
            {
                return {};
            }
            for (auto& [id, w] : work_)
            {
                if (w->phase == Phase::Queued && w->builder)
                {
                    w->phase = Phase::Running;
                    return w;
                }
            }
            return {};
        }

        // Cancellation wins until the transition Running -> Publishing. Never
        // hold the broker mutex while invoking a producer, a stop callback or
        // Document::materialize.
        void finish(
            std::shared_ptr<Work> const& w,
            std::optional<NodeId>        node,
            DeliveryStatus               failure
        )
        {
            {
                std::lock_guard lock(mutex_);
                if (w->phase == Phase::Cancelled)
                {
                    work_.erase(w->serial);
                    return;
                }
                w->phase = Phase::Publishing;
            }
            DeliveryResult result{failure, 0};
            if (node)
            {
                try
                {
                    auto& c     = w->context;
                    auto commit = w->policy == DeliveryPolicy::SameSourceAndPath
                                      ? document_->materialize_rebased(
                                            c.base,
                                            c.path,
                                            c.expected,
                                            *node
                                        )
                                      : document_->materialize(
                                            c.base,
                                            c.path,
                                            c.expected,
                                            *node
                                        );
                    result.status = commit.status == CommitStatus::Committed
                                        ? DeliveryStatus::Committed
                                        : DeliveryStatus::Stale;
                    if (commit.snapshot)
                    {
                        result.revision = commit.snapshot->revision();
                    }
                }
                catch (std::invalid_argument const&)
                {
                    result.status = DeliveryStatus::Rejected;
                }
                catch (std::out_of_range const&)
                {
                    result.status = DeliveryStatus::Rejected;
                }
                catch (...)
                {
                    result.status = DeliveryStatus::Failed;
                }
            }
            {
                std::lock_guard lock(mutex_);
                w->promise.set_value(result);
                work_.erase(w->serial);
            }
        }

        template <class F>
        void run(std::shared_ptr<Work> const& w, F&& fn)
        {
            std::optional<NodeId> node;
            auto                  failure = DeliveryStatus::Failed;
            try
            {
                if (w->stop.stop_requested())
                {
                    failure = DeliveryStatus::Cancelled;
                }
                else if (
                    w->policy == DeliveryPolicy::ExactRevision
                    && !document_->is_current(w->context.base)
                )
                {
                    failure = DeliveryStatus::Stale;
                }
                else
                {
                    node = fn();
                }
            }
            catch (std::invalid_argument const&)
            {
                failure = DeliveryStatus::Rejected;
            }
            catch (std::out_of_range const&)
            {
                failure = DeliveryStatus::Rejected;
            }
            catch (...)
            {
                failure = DeliveryStatus::Failed;
            }
            finish(w, node, failure);
        }

      public:

        explicit DeferredBroker(
            std::shared_ptr<Document> d,
            std::size_t               max_pending = 1024
        )
            : document_(std::move(d))
            , max_pending_(max_pending)
        {
            if (!document_ || !max_pending_)
            {
                throw std::invalid_argument(
                    "Light AST: bad broker configuration"
                );
            }
        }

        DeferredBroker(DeferredBroker const&)            = delete;
        DeferredBroker& operator=(DeferredBroker const&) = delete;

        // The owner must join callers/workers before destruction (close()
        // itself is concurrent-safe).
        ~DeferredBroker()
        {
            close();
        }

        [[nodiscard]] DeliveryReceipt request(
            Snapshot        base,
            NodePath        path,
            DeferredBuilder build  = {},
            DeliveryPolicy  policy = DeliveryPolicy::ExactRevision
        )
        {
            if (policy != DeliveryPolicy::ExactRevision
                && policy != DeliveryPolicy::SameSourceAndPath)
            {
                throw std::invalid_argument(
                    "Light AST: unknown delivery policy"
                );
            }
            if (!document_->is_current(base))
            {
                throw std::invalid_argument(
                    "Light AST: ticket requires current snapshot"
                );
            }
            auto n = base.at(path);
            auto v = n.green();
            if (v.state() != NodeState::Partial
                && v.state() != NodeState::Deferred)
            {
                throw std::invalid_argument(
                    "Light AST: ticket requires partial/deferred occurrence"
                );
            }
            auto w = std::make_shared<Work>(
                BuildContext{base, std::move(path), n.id(), n.range()},
                policy,
                std::move(build)
            );
            auto            future = w->promise.get_future().share();
            std::lock_guard lock(mutex_);
            if (closed_)
            {
                throw std::logic_error("Light AST: broker closed");
            }
            if (work_.size() >= max_pending_
                || next_ == std::numeric_limits<std::uint64_t>::max())
            {
                throw std::length_error("Light AST: delivery queue budget");
            }
            for (auto& [id, other] : work_)
            {
                if (other->phase != Phase::Cancelled
                    && other->context.base == base
                    && other->context.path == w->context.path)
                {
                    throw std::logic_error(
                        "Light AST: duplicate occurrence ticket"
                    );
                }
            }
            w->serial = next_;
            work_.emplace(next_, w);
            ++next_;
            return {{id_, w->serial}, std::move(future)};
        }

        [[nodiscard]] bool deliver(DeliveryTicket ticket, NodeId replacement)
        {
            auto w = claim(ticket);
            if (!w)
            {
                return false;
            }
            run(w,
                [&]
                {
                    return replacement;
                });
            return true;
        }

        [[nodiscard]] bool deliver(
            DeliveryTicket    ticket,
            NodePacket const& packet,
            PacketLimits      limits = {}
        )
        {
            auto w = claim(ticket);
            if (!w)
            {
                return false;
            }
            run(w,
                [&]
                {
                    return ImportPacket(
                        *w->context.store(),
                        packet,
                        w->context.source(),
                        w->context.range,
                        limits
                    );
                });
            return true;
        }

        // Call on an executor thread (or synchronously). Returns false if no
        // local task is queued.
        [[nodiscard]] bool run_one()
        {
            auto w = claim_next();
            if (!w)
            {
                return false;
            }
            run(w,
                [&]
                {
                    return w->builder(w->context, w->stop.get_token());
                });
            return true;
        }

        [[nodiscard]] bool cancel(DeliveryTicket ticket)
        {
            std::shared_ptr<Work> w;
            {
                std::lock_guard lock(mutex_);
                if (ticket.broker != id_)
                {
                    return false;
                }
                auto i = work_.find(ticket.serial);
                if (i == work_.end())
                {
                    return false;
                }
                w = i->second;
                if (w->phase != Phase::Queued && w->phase != Phase::Running)
                {
                    return false;
                }
                bool queued = w->phase == Phase::Queued;
                w->phase    = Phase::Cancelled;
                w->promise.set_value({DeliveryStatus::Cancelled, 0});
                if (queued)
                {
                    work_.erase(i);
                }
            }
            w->stop.request_stop();
            return true;
        }

        void close()
        {
            {
                std::lock_guard lock(mutex_);
                closed_ = true;
            }
            for (;;)
            {
                std::optional<DeliveryTicket> t;
                {
                    std::lock_guard lock(mutex_);
                    for (auto& [id, w] : work_)
                    {
                        if (w->phase == Phase::Queued
                            || w->phase == Phase::Running)
                        {
                            t = DeliveryTicket{id_, id};
                            break;
                        }
                    }
                }
                if (!t)
                {
                    return;
                }
                static_cast<void>(cancel(*t));
            }
        }

        [[nodiscard]] std::size_t outstanding() const
        {
            std::lock_guard lock(mutex_);
            return work_.size();
        }
    };
}  // namespace light::ast
