# Build OpenBHD Launcher with Docker

Run this command from the launcher checkout with Docker Buildx on an x64 Linux builder. Docker Desktop users should select Linux containers.

```sh
docker buildx build --platform linux/amd64 -f Dockerfile.build --output type=local,dest=dist/OpenBHD-Launcher .
```

The Ubuntu 26.04 build compiles the Linux and Windows x64 launchers and runs the native Linux tests on an isolated session bus. The final stage exports files only. It needs no game data, Wine, GPU or display.

Keep the exported folder beside the built OpenBHD client and server.

* On Windows, run `OpenBHD.exe`.
* On Linux, install the [desktop dependencies](README.md#native-linux), then run `./OpenBHD` inside the exported folder.

The standard build omits the optional retail Vulkan bridge. To embed the bridge, use the [Windows launcher build instructions](README.md#build-the-windows-launcher) with the renderer export as `BHD_DXVK`.

Use a new output folder for a clean export. Add new build inputs to the allowlist in `.dockerignore`.
