#include "json.h"
#include "lsp_server.h"
#include "nebula_index.h"
#include <gtest/gtest.h>
#include <sstream>
#include <string>

using namespace nbuLSP;

namespace {

std::string frameLsp(const std::string& body) {
    return "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
}

} // namespace

TEST(LspJsonTest, ParseAndDumpRoundtrip) {
    Json obj = Json::object();
    obj["id"] = 1;
    obj["method"] = "initialize";
    obj["flag"] = true;
    obj["nothing"] = nullptr;
    Json arr = Json::array();
    arr.push_back("a");
    arr.push_back(42);
    obj["items"] = std::move(arr);

    std::string dumped = obj.dump();
    Json parsed = Json::parse(dumped);
    EXPECT_EQ(parsed["id"].asInt(), 1);
    EXPECT_EQ(parsed["method"].asString(), "initialize");
    EXPECT_TRUE(parsed["flag"].asBool());
    EXPECT_TRUE(parsed["nothing"].isNull());
    ASSERT_EQ(parsed["items"].asArray().size(), 2u);
    EXPECT_EQ(parsed["items"].asArray()[0].asString(), "a");
    EXPECT_EQ(parsed["items"].asArray()[1].asInt(), 42);
}

TEST(LspIndexTest, DefinitionHoverReferencesAndInlayHints) {
    const std::string src =
        "enum Flags {\n"
        "    A = 1\n"
        "}\n"
        "struct Pair {\n"
        "    uint32 first,\n"
        "    uint32 second,\n"
        "}\n"
        "uint32 inc(uint32 val) {\n"
        "    return val + 1;\n"
        "}\n"
        "int32 main() {\n"
        "    Pair p;\n"
        "    p.second = 12;\n"
        "    uint32 x = inc(5);\n"
        "    Flags f = Flags::A;\n"
        "    return 0;\n"
        "}\n";

    auto idx = DocumentIndex::analyze("file:///test.ne", src);
    for (const auto& d : idx.diagnostics) {
        EXPECT_NE(d.severity, 1) << "Unexpected error diagnostic: " << d.message;
    }

    // Go to definition on `inc` in `inc(5)` (line 13, col 15)
    const SymbolDef* incSym = idx.findSymbolAt(Position{13, 15});
    ASSERT_NE(incSym, nullptr);
    EXPECT_EQ(incSym->name, "inc");
    EXPECT_EQ(incSym->defRange.start.line, 7);

    // Go to definition on `second` in `p.second` (line 12, col 6)
    const SymbolDef* secSym = idx.findSymbolAt(Position{12, 6});
    ASSERT_NE(secSym, nullptr);
    EXPECT_EQ(secSym->name, "second");
    EXPECT_EQ(secSym->defRange.start.line, 5);

    // Go to definition on `A` in `Flags::A` (line 14, col 21)
    const SymbolDef* enumSym = idx.findSymbolAt(Position{14, 21});
    ASSERT_NE(enumSym, nullptr);
    EXPECT_EQ(enumSym->name, "A");
    EXPECT_EQ(enumSym->defRange.start.line, 1);

    // Hover on `inc`
    Json hover = idx.getHover(Position{13, 15});
    EXPECT_FALSE(hover.isNull());
    EXPECT_NE(hover["contents"]["value"].asString().find("uint32 inc(uint32 val)"), std::string::npos);

    // Inlay hints for `inc(5)` -> `val:`
    Json hints = idx.getInlayHints(Range{{0, 0}, {20, 0}});
    ASSERT_EQ(hints.asArray().size(), 1u);
    EXPECT_EQ(hints.asArray()[0]["label"].asString(), "val:");
    EXPECT_EQ(hints.asArray()[0]["position"]["line"].asInt(), 13);

    // References & Rename on `x` (line 13, col 11)
    auto refs = idx.findReferencesAt(Position{13, 11}, true);
    EXPECT_EQ(refs.size(), 1u);
    Json rename = idx.getRename(Position{13, 11}, "res");
    EXPECT_EQ(rename["changes"]["file:///test.ne"].asArray().size(), 1u);

    // Document symbols
    Json docSyms = idx.getDocumentSymbols();
    EXPECT_GE(docSyms.asArray().size(), 4u); // Flags, Pair, inc, main
}

TEST(LspServerTest, InitializeDidOpenAndShutdownFlow) {
    std::string input;
    input += frameLsp(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})");
    input += frameLsp(R"({"jsonrpc":"2.0","method":"initialized","params":{}})");
    input += frameLsp(R"({"jsonrpc":"2.0","method":"textDocument/didOpen","params":{"textDocument":{"uri":"file:///a.ne","languageId":"nebula","version":1,"text":"int32 main() { return 0; }"}}})");
    input += frameLsp(R"({"jsonrpc":"2.0","id":2,"method":"textDocument/hover","params":{"textDocument":{"uri":"file:///a.ne"},"position":{"line":0,"character":6}}})");
    input += frameLsp(R"({"jsonrpc":"2.0","id":3,"method":"shutdown","params":null})");
    input += frameLsp(R"({"jsonrpc":"2.0","method":"exit","params":null})");

    std::istringstream in(input);
    std::ostringstream out;
    LspServer server(in, out);
    int rc = server.run();
    EXPECT_EQ(rc, 0);

    std::string output = out.str();
    EXPECT_NE(output.find("\"definitionProvider\":true"), std::string::npos);
    EXPECT_NE(output.find("\"inlayHintProvider\":true"), std::string::npos);
    EXPECT_NE(output.find("textDocument/publishDiagnostics"), std::string::npos);
    EXPECT_NE(output.find("int32 main()"), std::string::npos);
}
