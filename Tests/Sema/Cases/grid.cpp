namespace grid {
    constexpr int side = 2;
    struct Cell {
        int value;
        Cell(int n) : value(n) {}
        int get() const;
    };
    int Cell::get() const { return value; }
}
template<class T>
int read(const T& item) { return item.get(); }
int main() {
    grid::Cell c{3};
    int pixels[grid::side][grid::side] = {{read(c), 1}, {2, 3}};
    return pixels[0][0];
}
