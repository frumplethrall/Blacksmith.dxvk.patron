# `dxvk.patron` — DXVK (D3D9 / D3D10 / D3D11 over Vulkan)

Independent Blacksmith Patron package (`MH_BUNDLE`) built strictly against the standalone Blacksmith SDK (zero Blacksmith source repository required).

- **Version:** `1.0.0`
- **Provides:** `driver.d3d9,driver.d3d10,driver.d3d11`
- **Requires:** `driver.vk`

## Build, Audit & Install

```sh
# Uses /Applications/Blacksmith/SDK by default (override with BLACKSMITH_SDK=...)
make
make audit
make test
make install   # installs into /Applications/Blacksmith/Patrons/
```
