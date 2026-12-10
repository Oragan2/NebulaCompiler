int32 main() {
    int32 a = 2 * 2 / 3;
    int32 b = 10 % 4;
    int32 c = 1 << 4;
    int32 d = 32 >> 2;
    int32 e = a + b * c;
    int32 f = e & 255 | d ^ 3;
    return e + f;
}
