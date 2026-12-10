int32 main() {
    int32 sum = 0;
    for (int32 i = 0; i < 5; i = i + 1) {
        sum = sum + i;
    }
    for (int32 j = 0; j < 3; j = j + 1;) {
        sum = sum + j;
    }
    int32 k = 0;
    while (k < 2) {
        sum = sum + 1;
        k = k + 1;
    }
    return sum;
}
