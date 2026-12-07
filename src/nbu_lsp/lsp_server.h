#ifndef NBU_LSP_SERVER_H
#define NBU_LSP_SERVER_H

#include "json.h"
#include "nebula_index.h"
#include <istream>
#include <ostream>
#include <string>
#include <unordered_map>

namespace nbuLSP {

class LspServer {
public:
    LspServer(std::istream& in, std::ostream& out);

    int run();
    bool handleMessage(const std::string& rawJson);

private:
    std::istream& in_;
    std::ostream& out_;
    bool shutdownRequested_ = false;
    bool exitRequested_ = false;
    std::unordered_map<std::string, DocumentIndex> documents_;

    void sendMessage(const Json& msg);
    void sendResponse(const Json& id, const Json& result);
    void sendError(const Json& id, int code, const std::string& message);
    void sendNotification(const std::string& method, const Json& params);
    void publishDiagnostics(const std::string& uri, const DocumentIndex& doc);
};

} // namespace nbuLSP

#endif
