int32 dereference(int32* value) {
    *value = 5;
    return *value;
}

int32* passthrough(int32* value) {
    return value;
}

int32 main() {
    int32* pointer = 0;
    int32** pointerToPointer = 0;
    int32* copy = passthrough(pointer);
    pointer = copy;
    return 0;
}
