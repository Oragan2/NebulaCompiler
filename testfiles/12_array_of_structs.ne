struct Pair {
    uint32 first,
    uint32 second,
}

int32 main() {
    Pair[3] pairs;
    pairs[0].first = 1;
    pairs[0].second = 2;
    pairs[1].first = 3;
    pairs[1].second = 4;
    return pairs[0].first + pairs[1].second;
}
