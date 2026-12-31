use std::fs;

use zed_extension_api::{
    self as zed, settings::LspSettings, Architecture, DownloadedFileType, GithubReleaseOptions,
    LanguageServerId, Os, Result,
};

const SERVER_NAME: &str = "mosaic";
const BINARY_NAME: &str = "mosaic";
const REPOSITORY: &str = "SimaoMoreira5228/mosaic";

struct MosaicExtension {
    cached_binary_path: Option<String>,
}

fn binary_matches_release(path: &str, release_version: &str) -> bool {
    let Ok(output) = zed::process::Command::new(path).arg("--version").output() else {
        return false;
    };
    if output.status != Some(0) {
        return false;
    }
    let stdout = String::from_utf8_lossy(&output.stdout);
    let Some(first_line) = stdout.lines().next() else {
        return false;
    };
    let Some(version) = first_line.strip_prefix("mosaic ") else {
        return false;
    };
    version.trim() == release_version.trim_start_matches('v')
}

impl MosaicExtension {
    fn command(
        &mut self,
        language_server_id: &LanguageServerId,
        worktree: &zed::Worktree,
    ) -> Result<zed::Command> {
        let settings = LspSettings::for_worktree(SERVER_NAME, worktree).ok();
        let args = settings
            .as_ref()
            .and_then(|settings| settings.binary.as_ref())
            .and_then(|binary| binary.arguments.clone())
            .unwrap_or_else(|| vec!["lsp".to_string()]);

        if let Some(path) = settings
            .and_then(|settings| settings.binary)
            .and_then(|binary| binary.path)
        {
            return Ok(zed::Command {
                command: path,
                args,
                env: Default::default(),
            });
        }

        let system_path = worktree.which(BINARY_NAME);
        match self.resolve_compiler(language_server_id, system_path.as_deref()) {
            Ok(path) => Ok(zed::Command {
                command: path,
                args,
                env: Default::default(),
            }),
            Err(error) => Err(format!(
                "{error}. Set `lsp.mosaic.binary.path` to an existing Mosaic compiler."
            )),
        }
    }

    fn resolve_compiler(
        &mut self,
        language_server_id: &LanguageServerId,
        system_path: Option<&str>,
    ) -> Result<String> {
        if let Some(path) = &self.cached_binary_path {
            if fs::metadata(path).is_ok_and(|stat| stat.is_file()) {
                return Ok(path.clone());
            }
        }

        let (os, arch) = zed::current_platform();
        let is_windows = os == Os::Windows;
        let suffix = match (os, arch) {
            (Os::Windows, Architecture::X8664) => "x86_64-windows-msvc.zip",
            (Os::Linux, Architecture::X8664) => "x86_64-linux-gnu.zip",
            _ => {
                return Err(format!(
                    "no prebuilt Mosaic compiler is published for {:?} {:?}",
                    os, arch
                ));
            }
        };

        zed::set_language_server_installation_status(
            language_server_id,
            &zed::LanguageServerInstallationStatus::CheckingForUpdate,
        );

        let release = match zed::latest_github_release(
            REPOSITORY,
            GithubReleaseOptions {
                require_assets: true,
                pre_release: false,
            },
        ) {
            Ok(release) => release,
            Err(error) => {
                if let Some(path) = system_path {
                    return Ok(path.to_string());
                }
                if let Some(path) = self.find_cached_compiler(is_windows) {
                    self.cached_binary_path = Some(path.clone());
                    return Ok(path);
                }
                return Err(format!(
                    "failed to check for a Mosaic compiler update: {error}"
                ));
            }
        };

        if let Some(path) = system_path {
            if binary_matches_release(path, &release.version) {
                self.cached_binary_path = Some(path.to_string());
                return Ok(path.to_string());
            }
        }

        let Some(asset) = release
            .assets
            .iter()
            .find(|asset| asset.name.ends_with(suffix))
        else {
            if let Some(path) = system_path {
                return Ok(path.to_string());
            }
            if let Some(path) = self.find_cached_compiler(is_windows) {
                self.cached_binary_path = Some(path.clone());
                return Ok(path);
            }
            return Err(format!(
                "release {} has no asset ending in `{suffix}`",
                release.version
            ));
        };

        let version_dir = format!("compiler-{}", release.version);
        let binary_path = format!(
            "{}/bin/{}",
            version_dir,
            if is_windows { "mosaic.exe" } else { "mosaic" }
        );

        if !fs::metadata(&binary_path).is_ok_and(|stat| stat.is_file()) {
            zed::set_language_server_installation_status(
                language_server_id,
                &zed::LanguageServerInstallationStatus::Downloading,
            );
            zed::download_file(&asset.download_url, &version_dir, DownloadedFileType::Zip)
                .map_err(|error| format!("failed to download the Mosaic compiler: {error}"))?;
            zed::make_file_executable(&binary_path).map_err(|error| {
                format!("failed to make the Mosaic compiler executable: {error}")
            })?;
            self.remove_old_compilers(&version_dir);
        }

        self.cached_binary_path = Some(binary_path.clone());
        Ok(binary_path)
    }

    fn find_cached_compiler(&self, is_windows: bool) -> Option<String> {
        let binary = if is_windows {
            "bin/mosaic.exe"
        } else {
            "bin/mosaic"
        };
        let entries = fs::read_dir(".").ok()?;
        let mut candidates: Vec<String> = entries
            .flatten()
            .filter_map(|entry| {
                let name = entry.file_name().into_string().ok()?;
                if !name.starts_with("compiler-") {
                    return None;
                }
                let path = format!("{name}/{binary}");
                if fs::metadata(&path).is_ok_and(|stat| stat.is_file()) {
                    Some(path)
                } else {
                    None
                }
            })
            .collect();
        candidates.sort();
        candidates.pop()
    }

    fn remove_old_compilers(&self, keep: &str) {
        let Ok(entries) = fs::read_dir(".") else {
            return;
        };
        for entry in entries.flatten() {
            let Some(name) = entry.file_name().to_str().map(str::to_string) else {
                continue;
            };
            if name.starts_with("compiler-") && name != keep {
                fs::remove_dir_all(entry.path()).ok();
            }
        }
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
        language_server_id: &zed::LanguageServerId,
        worktree: &zed::Worktree,
    ) -> Result<zed::Command> {
        self.command(language_server_id, worktree)
    }

    fn language_server_workspace_configuration(
        &mut self,
        _language_server_id: &zed::LanguageServerId,
        worktree: &zed::Worktree,
    ) -> Result<Option<zed::serde_json::Value>> {
        LspSettings::for_worktree(SERVER_NAME, worktree).map(|settings| settings.settings)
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
