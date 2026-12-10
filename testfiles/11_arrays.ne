int32[5] globalValues;

int32 main() {
    int32[5] values;
    for (int32 i = 0; i < 5; i = i + 1) {
        values[i] = i * 2;
        globalValues[i] = values[i] + 1;
    }
    int32 sum = 0;
    for (int32 j = 0; j < 5; j = j + 1) {
        sum = sum + globalValues[j];
    }
    return sum;
}
