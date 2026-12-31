struct Source {
protected:
    int value;
    Source(int input) : value(input) {}
public:
    virtual int read() const = 0;
};

struct Counter final : public Source {
    Counter(int input) : Source(input) {}
    int read() const override { return value; }
};

int read(const Source& source) { return source.read(); }
int main() {
    Counter counter{42};
    return read(counter);
}
