void poke(vaddr address, uint32 value) {
    write32(address, value);
}

uint32 peek(vaddr address) {
    return read32(address);
}

int32 main() {
    return 0;
}
