struct Reader {
    virtual int read() const = 0;
    virtual ~Reader() = default;
};

struct Counter final : Reader {
    int value;
    Counter();
    explicit Counter(int initial);
    Counter(const Counter&) = delete;
    Counter(Counter&&) = default;
    Counter& operator=(const Counter&) = delete;
    ~Counter() override = default;

    int read() const override { return value; }
};

Counter::Counter() : Counter(0) {}
Counter::Counter(int initial) : value(initial) {}

int read(const Reader& r) { return r.read(); }

int main() {
    Counter first;
    Counter second{static_cast<Counter&&>(first)};
    return read(second);
}
