# Security

Report vulnerabilities in the current master branch through [GitHub private vulnerability reporting](https://github.com/OpenBHD/OpenBHD-Launcher/security/advisories/new). Include the commit, platform, affected tool, reproduction steps and expected impact. Use synthetic inputs and remove credentials and personal paths.

Treat missions, models, mod packages and multiplayer traffic as untrusted. Use a trusted private network for testing.

## Linux process restrictions

On supported kernels the launcher sets no-new-privileges and installs a seccomp filter before opening the window. It restricts privileged native system calls and uses Landlock to prevent device node creation. The launcher still needs ordinary file access to manage mods and start companion tools. Its syscall filter leaves compatibility architectures available for 32-bit Wine. Flatpak restricts the visible files separately.

Set `OPENBHD_SANDBOX=report` to print the detected Landlock ABI and filter status or `OPENBHD_SANDBOX=required` to stop if either layer is unavailable.
