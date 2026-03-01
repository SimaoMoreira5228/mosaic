#pragma once

#include <cstdint>
#include <iosfwd>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "lsp/diagnostics.hpp"
#include "lsp/json.hpp"

namespace mosaic::lsp {

class Server {
  public:
    Server(std::istream& input, std::ostream& output);

    int run();

  private:
    void handle_message(const Json& message);

    void handle_request(std::string_view method, const Json& id, const Json*);
    void handle_notification(std::string_view method, const Json* params);

    void initialize(const Json& id);

    void did_open(const Json* params);

    void did_change(const Json* params);

    void did_save(const Json* params);

    void did_close(const Json* params);

    void analyze_and_publish(const Document& document);

    void publish(const Document& document, const std::vector<FileDiagnostics>& files);

    void publish_internal_error(const Document& document, std::string_view message);

    void publish_diagnostics(std::string_view uri, Json items, const std::int64_t* version);

    void notify(std::string_view method, Json params);

    void respond(const Json& id, Json result);

    void respond_error(const Json& id, std::int64_t code, std::string_view message);

    std::istream& input_;
    std::ostream& output_;
    std::unordered_map<std::string, Document> documents_;
    std::unordered_map<std::string, std::vector<std::string>> published_;
    bool shutting_down_ = false;
    bool exit_requested_ = false;
    int exit_code_ = 0;
};

int run_stdio();

}
