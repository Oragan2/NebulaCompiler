int32 classify(int32 value) {
    if (value == 0)
        return 0;
    else if (value < 0)
        return 1;
    else if (value < 10)
        return 2;
    else
        return 3;
}

int32 main() {
    int32 value = 2;
    if (value == 2)
        value = classify(value);
    else
        value = 0;
    return value;
}
