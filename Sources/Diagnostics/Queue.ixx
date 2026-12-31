/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Diagnostics.Text;
export import std.slice;

export namespace luna::diag
{
    // A producer owns the queue. Only rendered UTF-8 survives delivery.
    // Pass the backing store to another thread only after synchronizing.
    class TextQueue
    {
        Buffer data_;
        std::size_t capacity_;
        std::size_t width_;
        std::size_t first_ = 0;
        std::size_t count_ = 0;

    public:
        TextQueue(Buffer storage, std::size_t width) noexcept
            : data_(storage), capacity_(width ? storage.size() / width : 0), width_(width)
        {
        }

        [[nodiscard]] auto size() const noexcept -> std::size_t
        {
            return count_;
        }

        [[nodiscard]] auto Front() const noexcept -> Text
        {
            if (!count_) return Text{};
            return content(data_.sub(first_ * width_, width_));
        }

        auto Pop() noexcept -> bool
        {
            if (!count_) return false;
            first_ = (first_ + 1) % capacity_;
            --count_;
            return true;
        }

        auto operator()(const Event& event, const Request& request) noexcept -> bool
        {
            if (count_ == capacity_) return false;
            std::size_t next = (first_ + count_) % capacity_;
            TextSink sink{};
            sink.buffer = data_.sub(next * width_, width_);
            if (!sink(event, request)) return false;
            ++count_;
            return true;
        }

        template <class Sink>
        auto flush(Sink& sink) -> bool
        {
            while (count_)
            {
                if (!sink(Front())) return false;
                Pop();
            }
            return true;
        }
    };
} // namespace luna::diag
