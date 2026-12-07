#include "lsp_server.h"
#include <iostream>

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    nbuLSP::LspServer server(std::cin, std::cout);
    return server.run();
}
