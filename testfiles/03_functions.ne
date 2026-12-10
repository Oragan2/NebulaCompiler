int32 increment(int32 value)
    return value + 1;

int32 add(int32 left, int32 right) {
    return left + right;
}

void noop() {}

int32 main() {
    noop();
    return increment(41) + add(1, 2);
}
