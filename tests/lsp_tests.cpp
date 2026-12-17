#include "json.h"
#include "lsp_server.h"
#include "nebula_index.h"
#include <gtest/gtest.h>
#include <sstream>
#include <string>
#include <utility>

using namespace nbuLSP;

namespace {

auto frameLsp(const std::string& Body) -> std::string {
    return "Content-Length: " + std::to_string(Body.size()) + "\r\n\r\n" + Body;
}

} // namespace

TEST(LspJsonTest, ParseAndDumpRoundtrip) {
    Json Obj = Json::object();
    Obj["id"] = 1;
    Obj["method"] = "initialize";
    Obj["flag"] = true;
    Obj["nothing"] = nullptr;
    Json Arr = Json::array();
    Arr.push_back("a");
    Arr.push_back(42);
    Obj["items"] = std::move(Arr);

    std::string const Dumped = Obj.dump();
    Json Parsed = Json::parse(Dumped);
    EXPECT_EQ(Parsed["id"].asInt(), 1);
    EXPECT_EQ(Parsed["method"].asString(), "initialize");
    EXPECT_TRUE(Parsed["flag"].asBool());
    EXPECT_TRUE(Parsed["nothing"].isNull());
    ASSERT_EQ(Parsed["items"].asArray().size(), 2U);
    EXPECT_EQ(Parsed["items"].asArray()[0].asString(), "a");
    EXPECT_EQ(Parsed["items"].asArray()[1].asInt(), 42);
}

TEST(LspIndexTest, DefinitionHoverReferencesAndInlayHints) {
    const std::string Src =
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

    auto const Idx = DocumentIndex::analyze("file:///test.ne", Src);
    for (const auto& D : Idx.diagnostics) {
        EXPECT_NE(D.severity, 1) << "Unexpected error diagnostic: " << D.message;
    }

    // Go to definition on `inc` in `inc(5)` (line 13, col 15)
    const SymbolDef* IncSym = Idx.findSymbolAt(Position{.line=13, .character=15});
    ASSERT_NE(IncSym, nullptr);
    EXPECT_EQ(IncSym->name, "inc");
    EXPECT_EQ(IncSym->defRange.start.line, 7);

    // Go to definition on `second` in `p.second` (line 12, col 6)
    const SymbolDef* SecSym = Idx.findSymbolAt(Position{.line=12, .character=6});
    ASSERT_NE(SecSym, nullptr);
    EXPECT_EQ(SecSym->name, "second");
    EXPECT_EQ(SecSym->defRange.start.line, 5);

    // Go to definition on `A` in `Flags::A` (line 14, col 21)
    const SymbolDef* EnumSym = Idx.findSymbolAt(Position{.line=14, .character=21});
    ASSERT_NE(EnumSym, nullptr);
    EXPECT_EQ(EnumSym->name, "A");
    EXPECT_EQ(EnumSym->defRange.start.line, 1);

    // Hover on `inc`
    Json Hover = Idx.getHover(Position{.line=13, .character=15});
    EXPECT_FALSE(Hover.isNull());
    EXPECT_NE(Hover["contents"]["value"].asString().find("uint32 inc(uint32 val)"), std::string::npos);

    // Inlay hints for `inc(5)` -> `val:`
    Json const Hints = Idx.getInlayHints(Range{.start={.line=0, .character=0}, .end={.line=20, .character=0}});
    ASSERT_EQ(Hints.asArray().size(), 1U);
    EXPECT_EQ(Hints.asArray()[0]["label"].asString(), "val:");
    EXPECT_EQ(Hints.asArray()[0]["position"]["line"].asInt(), 13);

    // References & Rename on `x` (line 13, col 11)
    auto const Refs = Idx.findReferencesAt(Position{.line=13, .character=11}, true);
    EXPECT_EQ(Refs.size(), 1U);
    Json Rename = Idx.getRename(Position{.line=13, .character=11}, "res");
    EXPECT_EQ(Rename["changes"]["file:///test.ne"].asArray().size(), 1U);

    // Document symbols
    Json const DocSyms = Idx.getDocumentSymbols();
    EXPECT_GE(DocSyms.asArray().size(), 4U); // Flags, Pair, inc, main
}

TEST(LspServerTest, InitializeDidOpenAndShutdownFlow) {
    std::string Input;
    Input += frameLsp(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})");
    Input += frameLsp(R"({"jsonrpc":"2.0","method":"initialized","params":{}})");
    Input += frameLsp(R"({"jsonrpc":"2.0","method":"textDocument/didOpen","params":{"textDocument":{"uri":"file:///a.ne","languageId":"nebula","version":1,"text":"int32 main() { return 0; }"}}})");
    Input += frameLsp(R"({"jsonrpc":"2.0","id":2,"method":"textDocument/hover","params":{"textDocument":{"uri":"file:///a.ne"},"position":{"line":0,"character":6}}})");
    Input += frameLsp(R"({"jsonrpc":"2.0","id":3,"method":"shutdown","params":null})");
    Input += frameLsp(R"({"jsonrpc":"2.0","method":"exit","params":null})");

    std::istringstream In(Input);
    std::ostringstream Out;
    LspServer Server(In, Out);
    int const Rc = Server.run();
    EXPECT_EQ(Rc, 0);

    std::string const Output = Out.str();
    EXPECT_NE(Output.find("\"definitionProvider\":true"), std::string::npos);
    EXPECT_NE(Output.find("\"inlayHintProvider\":true"), std::string::npos);
    EXPECT_NE(Output.find("textDocument/publishDiagnostics"), std::string::npos);
    EXPECT_NE(Output.find("int32 main()"), std::string::npos);
}
