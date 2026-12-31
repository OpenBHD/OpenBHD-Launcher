## Desktop launcher

Start the game, edit a mission or manage a dedicated server from the same desktop menu. Game files are not bundled.

### Choose a download

- **Windows**. Use Setup for an installed copy or Portable for an extracted folder.
- **Linux**. Use the AppImage or install the Flatpak bundle.
- **Component ZIPs**. The launcher uses these for verified installations. Extract the complete folder if installing manually.

### Before updating

Close running games and back up local changes. Keep the retail game separate. Check the [package guide](https://github.com/OpenBHD/OpenBHD-Launcher/blob/master/PACKAGING.md) for dependencies and desktop integration.

### Verify the download

Compare the package with `SHA256SUMS`. To verify its GitHub provenance, replace `FILE` with the downloaded filename.

```sh
gh attestation verify FILE --repo OpenBHD/OpenBHD-Launcher
```
