# Blacksmith DXVK Patron (`frumplethrall/Blacksmith.dxvk.patron`)

[![Latest Release](https://img.shields.io/github/v/release/frumplethrall/Blacksmith.dxvk.patron?display_name=tag&label=Release)](https://github.com/frumplethrall/Blacksmith.dxvk.patron/releases/latest)

**Blacksmith DXVK Patron (`dxvk.patron`)** runs Direct3D 9, Direct3D 10, and Direct3D 11 Windows titles on Apple Silicon by pairing upstream **DXVK** (32-bit and 64-bit Windows DLLs) with [Blacksmith's Vulkan 1.4 Patron](https://github.com/frumplethrall/Blacksmith.vk.patron)—requiring no external Vulkan loader and no MoltenVK.

Rather than permanently mutating a game prefix, `dxvk.patron` stages only the DLLs corresponding to the capabilities it wins at launch and unwinds them cleanly when the game exits.

- **Capabilities Provided:** `driver.d3d9`, `driver.d3d10`, `driver.d3d11`
- **Requires:** `driver.vk` ([Blacksmith.vk.patron](https://github.com/frumplethrall/Blacksmith.vk.patron))
- **License:** [MIT License](LICENSE) (bundled upstream DXVK DLLs governed by the zlib License)

---

## How It Works

```mermaid
flowchart LR
    Game["Windows D3D9 / D3D10 / D3D11 Game\n(64-bit x64 or 32-bit i386)"]
    DLL["Bundled DXVK DLLs (Staged at Launch)\nd3d9.dll · d3d10*.dll · d3d11.dll · dxgi.dll"]
    VKPE["Blacksmith Vulkan Bridge\n(vulkan-1.dll)"]
    VKP["vk.patron (driver.vk)\nVulkan 1.4 → Metal 4"]

    Game --> DLL
    DLL --> VKPE
    VKPE --> VKP
```

### Capability-Arbitrated Staging
At launch, Blacksmith's pre-launch runner evaluates Patron priority and stages only the DLLs for capabilities `dxvk.patron` wins—so placing `d3d8.patron` ahead of `dxvk.patron` gives `d3d8.patron` sole ownership of Direct3D 8 while `dxvk.patron` continues handling Direct3D 9–11:

| Capability | Staged DLLs |
| :--- | :--- |
| `driver.d3d9` | `d3d8.dll`, `d3d9.dll` |
| `driver.d3d10` | `d3d10core.dll`, `d3d10.dll`, `d3d10_1.dll` |
| `driver.d3d11` | `d3d11.dll` |
| Shared DXGI (`driver.d3d10` / `driver.d3d11` / `driver.d3d12`) | `dxgi.dll` |

All staged files revert to stock automatically on process exit.

---

## Installation & Build

- **Blacksmith App:** Install `vk.patron` and `dxvk.patron` from the **Patrons** tab in [Blacksmith.app](https://github.com/frumplethrall/Blacksmith). Blacksmith verifies every archive against [`blacksmith-source.json`](blacksmith-source.json) before installing into `~/Library/Application Support/Blacksmith/Patrons/`.
- **Building from Source:** Requires Apple Silicon macOS and an installed [Blacksmith SDK](https://github.com/frumplethrall/Blacksmith.sdk) (`BLACKSMITH_SDK`, default `~/Library/Application Support/Blacksmith/SDK`):
  ```sh
  make fetch-dxvk  # Download and SHA-256 verify upstream DXVK Windows DLLs
  make             # Build self-contained dxvk.patron (MH_BUNDLE + Wine DLLs)
  make audit       # Verify bundle structure, single export, bundled DLLs, and codesign
  make test        # Run capability, policy arbitration, and manifest tests
  make install     # Install into ~/Library/Application Support/Blacksmith/Patrons/
  ```

---

## Licensing

- **Blacksmith DXVK Patron (`frumplethrall/Blacksmith.dxvk.patron`):** [MIT License](LICENSE) — covers the Patron bundle wrapper, manifests, and build tooling.
- **Upstream DXVK Binaries:** Redistributed unmodified from [doitsujin/dxvk](https://github.com/doitsujin/dxvk) under the **zlib/libpng License** (see [DXVK_LICENSE.txt](DXVK_LICENSE.txt)).
