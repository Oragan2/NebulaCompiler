enum Colors {
    Red,
    Green,
    Blue,
}

enum PageFlags {
    PRESENT = 1,
    WRITABLE = 2,
    USER = 4,
}

int32 main() {
    Colors color = Colors::Green;
    PageFlags flags = PageFlags::PRESENT;
    if (color == Colors::Green)
        return 1;
    return 0;
}
