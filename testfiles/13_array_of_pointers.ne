int32*[4] table;

int32 main() {
    int32* local = 0;
    table[0] = local;
    local = table[0];
    return 0;
}
