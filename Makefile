# Standalone Blacksmith Patron: dxvk.patron
# Builds strictly against an installed Blacksmith SDK (zero Blacksmith repo access).

BLACKSMITH_SDK      ?= $(HOME)/Library/Application Support/Blacksmith/SDK
PATRONS_INSTALL_DIR ?= $(HOME)/Library/Application Support/Blacksmith/Patrons
DESTDIR             ?=
RELEASE_DIR         ?= $(abspath $(CURDIR)/../..)/Release Build

_BS_SP              := $(subst ,, )
include $(subst $(_BS_SP),\$(_BS_SP),$(BLACKSMITH_SDK))/share/blacksmith-sdk.mk

PATRON_NAME     := dxvk
PATRON_TITLE    := DXVK (D3D9 / D3D10 / D3D11 over Vulkan)
PATRON_VERSION  := 0.1.1.1
PATRON_PROVIDES := driver.d3d9,driver.d3d10,driver.d3d11
PATRON_REQUIRES := driver.vk
VK_PATRON ?= ../vk.patron/build/vk.patron
VULKAN_SDK_ROOT ?= $(firstword $(wildcard $(HOME)/VulkanSDK/*/macOS /usr/local))
VK_ICD_INC := -I$(VULKAN_SDK_ROOT)/include

DXVK_UPSTREAM_VER    := 3.2.1
DXVK_UPSTREAM_SHA256 := 18798917339c189a6b310f7f72a52fb85bbffc3b2c947b7934b5d271e522405c
DXVK_UPSTREAM_URL    := https://github.com/doitsujin/dxvk/releases/download/v$(DXVK_UPSTREAM_VER)/dxvk-$(DXVK_UPSTREAM_VER).tar.gz
DXVK_TARBALL         ?=
DXVK_DLLS            := d3d8.dll d3d9.dll d3d10core.dll d3d11.dll dxgi.dll

BUILD         := build
OBJ           := $(BUILD)/obj
WINE_DIR      := $(BUILD)/wine
WINE_CONF     := wine/dxvk_wine.conf
WINE_SENTINEL := $(WINE_DIR)/.dxvk_$(DXVK_UPSTREAM_VER)_ok
BUNDLE        := $(BUILD)/$(PATRON_NAME).patron
BUNDLE_BIN    := $(BUNDLE)/Contents/MacOS/$(PATRON_NAME)

C_SRCS     := src/p_dxvk_session.c src/p_dxvk_loader.c src/p_dxvk_core.c
OBJS       := $(patsubst src/%.c,$(OBJ)/%.o,$(C_SRCS))
ENTRY_OBJ  := $(OBJ)/p_entry_$(PATRON_NAME).o
LOCAL_INC  := -Iinclude -Isrc

.PHONY: all fetch-dxvk audit test install release clean

all: $(BUNDLE_BIN)

fetch-dxvk: $(WINE_SENTINEL)

$(OBJ) $(BUILD):
	@mkdir -p $@

$(WINE_SENTINEL): | $(BUILD)
	@rm -rf "$(BUILD)/dxvk_dl" "$(WINE_DIR)"
	@mkdir -p "$(BUILD)/dxvk_dl" "$(WINE_DIR)/x64" "$(WINE_DIR)/i386"
	@if [ -n "$(DXVK_TARBALL)" ] && [ -f "$(DXVK_TARBALL)" ]; then \
		cp "$(DXVK_TARBALL)" "$(BUILD)/dxvk_dl/dxvk.tar.gz"; \
	else \
		curl -fsSL "$(DXVK_UPSTREAM_URL)" -o "$(BUILD)/dxvk_dl/dxvk.tar.gz"; \
	fi
	@got=$$(shasum -a 256 "$(BUILD)/dxvk_dl/dxvk.tar.gz" | awk '{print $$1}'); \
	if [ "$$got" != "$(DXVK_UPSTREAM_SHA256)" ]; then \
		echo "[FAIL] fetch-dxvk: SHA-256 mismatch (got $$got, want $(DXVK_UPSTREAM_SHA256))"; \
		rm -rf "$(BUILD)/dxvk_dl" "$(WINE_DIR)"; exit 1; \
	fi
	@tar -xzf "$(BUILD)/dxvk_dl/dxvk.tar.gz" -C "$(BUILD)/dxvk_dl" --strip-components=1
	@for d in $(DXVK_DLLS); do \
		test -f "$(BUILD)/dxvk_dl/x64/$$d" || { echo "[FAIL] missing upstream x64/$$d"; rm -rf "$(BUILD)/dxvk_dl" "$(WINE_DIR)"; exit 1; }; \
		test -f "$(BUILD)/dxvk_dl/x32/$$d" || { echo "[FAIL] missing upstream x32/$$d"; rm -rf "$(BUILD)/dxvk_dl" "$(WINE_DIR)"; exit 1; }; \
		cp "$(BUILD)/dxvk_dl/x64/$$d" "$(WINE_DIR)/x64/$$d"; \
		cp "$(BUILD)/dxvk_dl/x32/$$d" "$(WINE_DIR)/i386/$$d"; \
	done
	@rm -rf "$(BUILD)/dxvk_dl"
	@touch "$@"
	@echo "[OK] Staged verified upstream DXVK v$(DXVK_UPSTREAM_VER) (x64 + i386) -> $(WINE_DIR)/"

$(OBJ)/%.o: src/%.c | $(OBJ)
	$(BS_CC) $(BS_PATRON_CFLAGS) $(LOCAL_INC) -DP_PATRON_VERSION_STR='"$(PATRON_VERSION)"' -MMD -MP -c $< -o $@

$(ENTRY_OBJ): $(BS_SDK_ENTRY_C_MK) | $(OBJ)
	$(BS_CC) $(BS_PATRON_CFLAGS) -DBS_PATRON_ENTRY_FN=p_$(PATRON_NAME)_get_contract_v1 \
		-DBS_PATRON_META_STEM='"$(PATRON_NAME)"' -DBS_PATRON_META_TITLE='"$(PATRON_TITLE)"' \
		-c "$<" -o $@

$(BUNDLE_BIN): $(OBJS) $(ENTRY_OBJ) $(WINE_SENTINEL) $(WINE_CONF) $(BS_SDK_HOST_LIB_MK) LICENSE DXVK_LICENSE.txt | $(BUILD)
	$(BS_CC) $(BS_PATRON_LDFLAGS) -o $(OBJ)/$(PATRON_NAME).bin $(OBJS) $(ENTRY_OBJ) "$(BS_SDK_HOST_LIB)"
	"$(BS_SDK_PACK)" --name "$(PATRON_NAME)" --bin "$(OBJ)/$(PATRON_NAME).bin" --out "$(BUNDLE)" \
		--title "$(PATRON_TITLE)" --version "$(PATRON_VERSION)" \
		--min-sdk "$(BS_PATRON_MIN_SDK)" \
		--provides "$(PATRON_PROVIDES)" --requires "$(PATRON_REQUIRES)" \
		--wine-dir "$(WINE_DIR)" --wine-conf "$(WINE_CONF)"
	@mkdir -p "$(BUNDLE)/Contents/Resources/licenses"
	@cp LICENSE "$(BUNDLE)/Contents/Resources/licenses/PATRON_MIT_LICENSE.txt"
	@cp DXVK_LICENSE.txt "$(BUNDLE)/Contents/Resources/licenses/DXVK_LICENSE.txt"
	@codesign --force --sign - "$(BUNDLE)" >/dev/null 2>&1
	@rm -f "$(OBJ)/$(PATRON_NAME).bin"

audit: all
	@test -f $(BUNDLE_BIN) || { echo "[FAIL] missing $(BUNDLE_BIN)"; exit 1; }
	@test -f $(BUNDLE)/Contents/Info.plist || { echo "[FAIL] missing Info.plist"; exit 1; }
	@test -f $(BUNDLE)/Contents/Resources/manifest.conf || { echo "[FAIL] missing manifest.conf"; exit 1; }
	@grep -qx 'version = $(PATRON_VERSION)' $(BUNDLE)/Contents/Resources/manifest.conf || { echo "[FAIL] manifest version != $(PATRON_VERSION)"; exit 1; }
	@grep -qx 'min_sdk_version = $(BS_PATRON_MIN_SDK)' $(BUNDLE)/Contents/Resources/manifest.conf || { echo "[FAIL] manifest min_sdk_version != $(BS_PATRON_MIN_SDK)"; exit 1; }
	@[ "$$(plutil -extract BSFullVersion raw $(BUNDLE)/Contents/Info.plist 2>/dev/null)" = "$(PATRON_VERSION)" ] || { echo "[FAIL] Info.plist BSFullVersion != $(PATRON_VERSION)"; exit 1; }
	@for arch in x64 i386; do \
		for d in $(DXVK_DLLS); do \
			f="$(BUNDLE)/Contents/Resources/wine/$$arch/$$d"; \
			test -s "$$f" || { echo "[FAIL] missing bundled Wine PE $$f"; exit 1; }; \
		done; \
	done
	@grep -q '^wine_requires_staged = vulkan-1\.dll$$' $(BUNDLE)/Contents/Resources/manifest.conf || { echo "[FAIL] missing wine_requires_staged in manifest.conf"; exit 1; }
	@grep -q '^wine_override = native$$' $(BUNDLE)/Contents/Resources/manifest.conf || { echo "[FAIL] missing wine_override in manifest.conf"; exit 1; }
	@grep -q '^wine_cap_dll = driver\.d3d9' $(BUNDLE)/Contents/Resources/manifest.conf || { echo "[FAIL] missing driver.d3d9 wine_cap_dll"; exit 1; }
	@grep -q '^wine_cap_dll = driver\.d3d10' $(BUNDLE)/Contents/Resources/manifest.conf || { echo "[FAIL] missing driver.d3d10 wine_cap_dll"; exit 1; }
	@grep -q '^wine_cap_dll = driver\.d3d11' $(BUNDLE)/Contents/Resources/manifest.conf || { echo "[FAIL] missing driver.d3d11 wine_cap_dll"; exit 1; }
	@grep -q '^wine_aux_dll = dxgi\.dll' $(BUNDLE)/Contents/Resources/manifest.conf || { echo "[FAIL] missing dxgi.dll wine_aux_dll"; exit 1; }
	@otool -hv $(BUNDLE_BIN) | grep -q 'BUNDLE' || { echo "[FAIL] $(BUNDLE_BIN) is not MH_BUNDLE"; exit 1; }
	@exp=$$(nm -gU $(BUNDLE_BIN) | awk '{print $$3}' | sort); \
	  [ "$$exp" = "_bs_forge_plugin_get_abi_v1" ] || { echo "[FAIL] bad exports: $$exp"; exit 1; }
	@bad_fw=$$(otool -L $(BUNDLE_BIN) | tail -n +2 | grep -E '/System/Library/Frameworks/' || true); \
	  [ -z "$$bad_fw" ] || { echo "[FAIL] forbidden Apple framework: $$bad_fw"; exit 1; }
	@bad_dep=$$(otool -L $(BUNDLE_BIN) | tail -n +2 | grep -vE '^[[:space:]]*(/usr/lib/|@rpath/|@loader_path/)' || true); \
	  [ -z "$$bad_dep" ] || { echo "[FAIL] unexpected dylib dep: $$bad_dep"; exit 1; }
	@otool -L $(BUNDLE_BIN) | tail -n +2 | awk '{print $$1}' | grep -qx '@rpath/blacksmith.bsmith' || { echo "[FAIL] missing @rpath/blacksmith.bsmith dep"; exit 1; }
	@bad_dylib=$$(otool -L $(BUNDLE_BIN) | tail -n +2 | awk '{print $$1}' | grep '\.dylib$$' | grep -vE '^(/System/|/usr/lib/)' || true); \
	  [ -z "$$bad_dylib" ] || { echo "[FAIL] legacy non-system .dylib dep (must use .bsmith): $$bad_dylib"; exit 1; }
	@if nm -u $(BUNDLE_BIN) | grep -E '_bs_(core|host|ingress|window|surface_window|anvil|tongs|cast|smelter)_|_core_(sync|resource|shader|cmd|polish|display)_'; then \
	  echo "[FAIL] forbidden direct Blacksmith internal symbol import!"; exit 1; \
	fi
	@if nm -m $(OBJS) $(ENTRY_OBJ) | grep -E '__DATA,__(data|bss|common)' | grep -v '__DATA,__const' | grep -v 'non-external ltmp'; then \
	  echo "[FAIL] Rule-6 mutable global detected!"; exit 1; \
	fi
	@codesign --verify --deep --strict $(BUNDLE) || { echo "[FAIL] codesign verify failed"; exit 1; }
	@python3 "$(BS_SDK_SOURCE_AUDIT)" --check-source blacksmith-source.json --patron-manifest "$(BUNDLE)/Contents/Resources/manifest.conf" --version-header "$(BS_SDK_INCDIR)/bs_abi_version.h"
	@echo "[PASS] $(PATRON_NAME).patron standalone SDK audit clean (MH_BUNDLE, 1 export, 0 frameworks, 0 globals, 10/10 x64+i386 DXVK PE DLLs bundled, source manifest & codesign OK)"

test: all
	$(BS_CC) $(BS_HOST_CFLAGS) -Iinclude $(VK_ICD_INC) tests/test_p_dxvk_gpu.c $(BS_HOST_LDFLAGS) -o $(BUILD)/test_p_dxvk_gpu
	@test -d "$(VK_PATRON)" || { echo "[SKIP] vk.patron not found at $(VK_PATRON)"; exit 0; }
	@mkdir -p $(BUILD)/test_patrons && rm -rf $(BUILD)/test_patrons/* && cp -R $(BUNDLE) "$(VK_PATRON)" $(BUILD)/test_patrons/
	BS_CORE_STRICT=1 MTL_DEBUG_LAYER=1 $(BUILD)/test_p_dxvk_gpu $(BUNDLE) "$(VK_PATRON)" $(BUILD)/test_patrons

install: all
	@mkdir -p "$(DESTDIR)$(PATRONS_INSTALL_DIR)"
	@rm -rf "$(DESTDIR)$(PATRONS_INSTALL_DIR)/$(PATRON_NAME).patron"
	@cp -R "$(BUNDLE)" "$(DESTDIR)$(PATRONS_INSTALL_DIR)/"
	@echo "[OK] Installed $(PATRON_NAME).patron -> $(DESTDIR)$(PATRONS_INSTALL_DIR)/"

release: audit
	@mkdir -p "$(RELEASE_DIR)/Patrons" "$(BUILD)/release"
	@rm -rf "$(RELEASE_DIR)/Patrons/$(PATRON_NAME).patron" "$(BUILD)/release/$(PATRON_NAME).patron.zip" "$(BUILD)/release/blacksmith-source.json"
	@cp -R "$(BUNDLE)" "$(RELEASE_DIR)/Patrons/"
	@codesign --verify --deep --strict "$(RELEASE_DIR)/Patrons/$(PATRON_NAME).patron" || { echo "[FAIL] codesign verify failed on released $(PATRON_NAME).patron"; exit 1; }
	@/usr/bin/ditto -c -k --keepParent "$(BUNDLE)" "$(BUILD)/release/$(PATRON_NAME).patron.zip"
	@python3 "$(BS_SDK_SOURCE_AUDIT)" --stamp-release \
		--source blacksmith-source.json \
		--out "$(BUILD)/release/blacksmith-source.json" \
		--tag "v$(PATRON_VERSION)" \
		--version "$(PATRON_VERSION)" \
		--asset "patron=$(BUILD)/release/$(PATRON_NAME).patron.zip"
	@echo "[OK] Staged $(PATRON_NAME).patron release -> $(RELEASE_DIR)/Patrons/$(PATRON_NAME).patron & $(BUILD)/release/$(PATRON_NAME).patron.zip"

clean:
	rm -rf $(BUILD)

-include $(OBJS:.o=.d)
