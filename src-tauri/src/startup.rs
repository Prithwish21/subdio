//! "Keep ready after sign-in": one value under the current user's Run key.
//! The uninstaller removes it by the app's name.

use windows_registry::CURRENT_USER;

const RUN: &str = r"Software\Microsoft\Windows\CurrentVersion\Run";
const NAME: &str = "Subdio";
/// Start without showing the window.
pub const TRAY_FLAG: &str = "--tray";

pub fn is_enabled() -> bool {
    CURRENT_USER.open(RUN).and_then(|key| key.get_string(NAME)).is_ok()
}

pub fn set_enabled(enabled: bool) -> Result<(), String> {
    let write = || -> Result<(), Box<dyn std::error::Error>> {
        let key = CURRENT_USER.create(RUN)?;
        if enabled {
            let exe = std::env::current_exe()?;
            key.set_string(NAME, format!("\"{}\" {TRAY_FLAG}", exe.display()))?;
        } else if is_enabled() {
            key.remove_value(NAME)?;
        }
        Ok(())
    };
    write().map_err(|e| format!("Windows didn't allow that change: {e}"))
}
