use zed_extension_api::{self as zed, Result, settings::LspSettings};

const SERVER_NAME: &str = "mosaic";
const BINARY_NAME: &str = "mosaic";

struct MosaicExtension {
    cached_binary_path: Option<String>,
}

impl MosaicExtension {
    fn command(&mut self, worktree: &zed::Worktree) -> Result<zed::Command> {
        let binary = LspSettings::for_worktree(SERVER_NAME, worktree)
            .ok()
            .and_then(|settings| settings.binary);

        let args = binary
            .as_ref()
            .and_then(|binary| binary.arguments.clone())
            .unwrap_or_else(|| vec!["lsp".to_string()]);

        if let Some(path) = binary.and_then(|binary| binary.path) {
            return Ok(zed::Command {
                command: path,
                args,
                env: Default::default(),
            });
        }

        if let Some(path) = self.cached_binary_path.clone() {
            return Ok(zed::Command {
                command: path,
                args,
                env: Default::default(),
            });
        }

        if let Some(path) = worktree.which(BINARY_NAME) {
            self.cached_binary_path = Some(path.clone());
            return Ok(zed::Command {
                command: path,
                args,
                env: Default::default(),
            });
        }

        Err("`mosaic` was not found on PATH. Build Mosaic and add the compiler binary to PATH, or set `lsp.mosaic.binary.path` in your Zed settings.".to_string())
    }
}

impl zed::Extension for MosaicExtension {
    fn new() -> Self {
        Self {
            cached_binary_path: None,
        }
    }

    fn language_server_command(
        &mut self,
        _language_server_id: &zed::LanguageServerId,
        worktree: &zed::Worktree,
    ) -> Result<zed::Command> {
        self.command(worktree)
    }

    fn language_server_workspace_configuration(
        &mut self,
        _language_server_id: &zed::LanguageServerId,
        worktree: &zed::Worktree,
    ) -> Result<Option<zed::serde_json::Value>> {
        LspSettings::for_worktree(SERVER_NAME, worktree)
            .map(|settings| settings.settings)
    }

    fn language_server_initialization_options(
        &mut self,
        _language_server_id: &zed::LanguageServerId,
        worktree: &zed::Worktree,
    ) -> Result<Option<zed::serde_json::Value>> {
        LspSettings::for_worktree(SERVER_NAME, worktree)
            .map(|settings| settings.initialization_options)
    }
}

zed::register_extension!(MosaicExtension);
