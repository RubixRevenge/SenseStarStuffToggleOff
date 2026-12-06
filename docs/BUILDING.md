# Building

## Prerequisites

- Visual Studio with the MSVC v145 C++ toolset and Windows 10 SDK.
- SFSE v0.2.21 source/header checkout at commit `48535cc4306ab345252bf740c20a1c6194929b0e`. Set `SfseInclude` to the directory containing `PluginAPI.h`; do not copy SFSE binaries into this project.

## Build

From a Visual Studio Developer PowerShell in the snapshot root:

```powershell
$sfseInclude = 'C:\path\to\sfse\src'
MSBuild SenseStarStuffToggleOff.slnx /t:Build /p:Configuration=Release /p:Platform=x64 "/p:SfseInclude=$sfseInclude"
```

The `tests/PowerPolicyTests.vcxproj` project builds the engine-independent Power policy and retirement regression tests. Controlled inputs exercise policy decisions, ownership checks, bounded capacity and rejection paths. Recipient discovery and rendered highlight removal in Starfield require separate gameplay evidence. The plugin project is a utility project when `SfseInclude` is not supplied; it becomes the DLL build when the SFSE header path is set.

No external game binaries, SFSE binaries, or game audio assets are bundled. See [third-party notice](../SFSE-PluginAPI-Notice.txt).

