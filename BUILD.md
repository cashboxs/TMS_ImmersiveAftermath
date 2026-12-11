# Build

I use Windows x64, VS 18/MSVC, Ninja, CMake 3.24+, C++23 and vcpkg. Set `VCPKG_ROOT` to your vcpkg checkout. The supplied Release preset uses `/MD`, `x64-windows-static-md` and host triplet `x64-windows`. I pin CommonLibSSE-NG and its dependencies through the overlay, source lock and vcpkg registry baseline; keep these files unchanged.

Obtain the exact `src/SKSEMenuFramework.h` used for my build before compiling (see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for the source and SHA-256).

```powershell
cmake --preset release
cmake --build --preset release
```

Output: `build/release/TMS_ImmersiveAftermath.dll`. NG generates Query/Version; my project supplies Load. The overlay enables SE/AE/VR builds, but I exclude the raw VR capture path. Check imports, exports and OpenVR deployment requirements. There is no automatic installation.

Compile the three PSC files in `Source/` with the matching Skyrim/SKSE, OStim and PO3 Papyrus Extender script sources and Creation Kit/Papyrus compiler. My ESP and external runtime assets are not included here. Preserve the ESP identity, FormIDs and runtime resources. When upgrading from pre-4.0.7, replace the DLL, `TMS_IANativeUtils.pex` and `TMS_ImmersiveAftermathQuest.pex` together; the player alias script is unchanged. Update outside active scenes or pending recovery.

## Build record

- Source baseline: 4.0.7.0.
- CommonLibSSE-NG: 12.1.0, commit `8ffc2b74af015f837de53cc02b0cb470a15678e4`.
- vcpkg baseline: `f95cdc13d26e75a4d860bc2d1594afba27643888`.
- Previously observed toolchain: MSVC 19.51.36256.0 / Windows SDK 10.0.26100.0.

The overlay and source lock are included. Record the actual release toolchain and installed dependency versions/licenses for the distributed build. I provide source and build configuration, not a one-click build package.
