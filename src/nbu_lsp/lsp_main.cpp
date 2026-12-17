#include "lsp_server.h"
#include <iostream>

auto main() -> int {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    nbuLSP::LspServer Server(std::cin, std::cout);
    return Server.run();
}
