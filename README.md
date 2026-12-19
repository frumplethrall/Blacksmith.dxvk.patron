# Blacksmith DXVK Patron (`frumplethrall/Blacksmith.dxvk.patron`)

The **DXVK Patron (`dxvk.patron`)** runs **Direct3D 9, Direct3D 10, and Direct3D 11** Windows games on Apple Silicon by pairing upstream **DXVK** (both 64-bit and 32-bit Windows DLLs) with Blacksmith's Vulkan 1.4 Patron (`vk.patron`) — with zero external Vulkan loader or MoltenVK.

- **Patron Version:** `0.1.1.0` (Minimum Blacksmith SDK: `0.4.0.0`, `sdk_abi = 1`)
- **Provides:** `driver.d3d9`, `driver.d3d10`, `driver.d3d11`
- **Requires:** `driver.vk` ([Blacksmith.vk.patron](https://github.com/frumplethrall/Blacksmith.vk.patron))
- **Category:** Graphics Driver *(Recommended)*

---

## How `dxvk.patron` Works

```mermaid
flowchart LR
    GAME["Windows D3D9 / D3D10 / D3D11 Game\n(64-bit x64 or 32-bit i386)"]
    DLL["Bundled DXVK DLLs (Staged Automatically)\nd3d9.dll · d3d10*.dll · d3d11.dll · dxgi.dll"]
    VKPE["Blacksmith vulkan-1.dll\n(Requires vulkan-1.dll Staged)"]
    VKP["vk.patron (driver.vk)\nVulkan 1.4 -> Metal 4"]

    GAME --> DLL
    DLL --> VKPE
    VKPE --> VKP
```

### Capability-Arbitrated DLL Staging
At launch, Blacksmith's Shopkeep runner inspects `dxvk.patron`'s static manifest (zero `dlopen`) and stages only the DLLs for capabilities `dxvk.patron` wins under `patrons.conf` (so if you install `d3d8.patron` ahead of `dxvk.patron`, `d3d8.patron` owns `d3d8.dll` cleanly while `dxvk.patron` still handles D3D9–D3D11):

| Capability | Bundled DLLs Staged |
| :--- | :--- |
| `driver.d3d9` | `d3d8.dll`, `d3d9.dll` |
| `driver.d3d10` | `d3d10core.dll`, `d3d10.dll`, `d3d10_1.dll` |
| `driver.d3d11` | `d3d11.dll` |
| Auxiliary (`driver.d3d10` / `driver.d3d11` / `driver.d3d12`) | `dxgi.dll` |

All staged DLLs unwind cleanly back to stock when the game exits.

---

## Installing (Players)

- **Recommended (1-Click):** Open [Blacksmith](https://github.com/frumplethrall/Blacksmith) → **03 PATRONS** → install **`vk.patron`** and **`dxvk.patron`**.
- **Manual:** Download `dxvk.patron.zip` from [Releases](https://github.com/frumplethrall/Blacksmith.dxvk.patron/releases), unzip `dxvk.patron`, and drop it into `~/Library/Application Support/Blacksmith/Patrons/`.

---

## Building, Auditing & Testing (Developers)

Built strictly against an installed **[Blacksmith SDK](https://github.com/frumplethrall/Blacksmith.sdk)** (`BLACKSMITH_SDK`, default `~/Library/Application Support/Blacksmith/SDK`):

```sh
make fetch-dxvk   # fetch & SHA-256 verify upstream DXVK Windows DLLs
make              # build self-contained build/dxvk.patron (MH_BUNDLE + Wine DLLs)
make audit        # verify MH_BUNDLE, 1 export, bundled DLLs, and deep codesign
make test         # run capability, policy arbitration, and manifest tests
make release      # stage verified Release Build/Patrons/dxvk.patron
make install      # install into ~/Library/Application Support/Blacksmith/Patrons/
```

---

## Valid Source & Releases

Ships a verified `blacksmith-source.json` (`kind = "patron"`) stamped with live SHA-256 checksums on every GitHub Release for automatic update detection in Blacksmith.
