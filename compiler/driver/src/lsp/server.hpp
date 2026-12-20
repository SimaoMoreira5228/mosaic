#pragma once

#include <cstdint>
#include <iosfwd>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "lsp/analysis/document_analysis.hpp"
#include "lsp/features/editing/code_actions.hpp"
#include "lsp/features/editing/completion.hpp"
#include "lsp/features/editing/inlay_hints.hpp"
#include "lsp/features/editing/semantic_tokens.hpp"
#include "lsp/features/navigation/features.hpp"
#include "lsp/features/navigation/references.hpp"
#include "lsp/protocol/json.hpp"
#include "lsp/protocol/position.hpp"

namespace mosaic::lsp {

class Server {
  public:
    Server(std::istream& input, std::ostream& output);

    int run();

  private:
    void handle_message(const Json& message);

    void handle_request(std::string_view method, const Json& id, const Json* params);
    void handle_notification(std::string_view method, const Json* params);

    void initialize(const Json& id, const Json* params);

    void hover_request(const Json& id, const Json* params);

    void definition_request(const Json& id, const Json* params);

    void completion_request(const Json& id, const Json* params);

    void semantic_tokens_request(const Json& id, const Json* params);

    void inlay_hint_request(const Json& id, const Json* params);

    void references_request(const Json& id, const Json* params);

    void rename_request(const Json& id, const Json* params);

    void code_action_request(const Json& id, const Json* params);

    void document_symbol_request(const Json& id, const Json* params);

    void workspace_symbol_request(const Json& id, const Json* params);

    void signature_help_request(const Json& id, const Json* params);

    void folding_range_request(const Json& id, const Json* params);

    void diagnostic_request(const Json& id, const Json* params);

    void document_highlight_request(const Json& id, const Json* params);

    void code_lens_request(const Json& id, const Json* params);

    void formatting_request(const Json& id, const Json* params);

    void prepare_call_hierarchy_request(const Json& id, const Json* params);

    void incoming_calls_request(const Json& id, const Json* params);

    void outgoing_calls_request(const Json& id, const Json* params);

    void did_open(const Json* params);

    void did_change(const Json* params);

    void did_save(const Json* params);

    void did_close(const Json* params);

    void did_change_configuration(const Json* params);

    void update_inlay_settings(const Json* settings);

    void analyze_project(const std::string& key);

    [[nodiscard]] std::vector<Document> gather_documents(const std::string& key) const;

    void publish_project(
        const std::string& key,
        const std::vector<Document>& documents,
        const std::vector<FileDiagnostics>& files
    );

    void clear_project(const std::string& key);

    void publish_diagnostics(std::string_view uri, Json items, const std::int64_t* version);

    Json internal_diagnostic(std::string_view message);

    void notify(std::string_view method, Json params);

    void respond(const Json& id, Json result);

    void respond_error(const Json& id, std::int64_t code, std::string_view message);

    std::istream& input_;
    std::ostream& output_;
    std::unordered_map<std::string, Document> documents_;
    std::unordered_map<std::string, std::vector<std::string>> published_;
    InlayHintSettings inlay_settings_;
    bool shutting_down_ = false;
    bool exit_requested_ = false;
    int exit_code_ = 0;
};

int run_stdio();

}
