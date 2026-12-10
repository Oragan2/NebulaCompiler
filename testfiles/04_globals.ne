int32 counter = 0;
uint32 flags = 7;
int64 total = 9000000000;
float32 ratio = 1.5;
float64 precise = 2.25;
int32[4] table;
int32* pointer;

int32 main() {
    counter = counter + 1;
    flags = flags + 1;
    total = total + 1;
    table[0] = counter;
    pointer = 0;
    return counter;
}
