int32 globC = 0;

int32 next() {
    globC += 1;
    return globC;
}

int32 main() {
    int32[3] array;
    for (int32 i = 0; i < 3; i += 1) {
        array[i] = i;
    }
    array[next()] += 1;
    array[next()] += 1;
    array[next()] += 1;
    return array[3];
}