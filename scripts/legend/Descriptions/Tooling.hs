module Descriptions.Tooling (files, symbols) where

files :: [(FilePath, String)]
files =
  [ ("Makefile", "Linux/macOS build: browser, launcher, tests, Go parts, package, install; `make legend`; VERSION")
  , ("CMakeLists.txt", "CMake build used by CI for macOS (.mm port) and Windows (WebView2 port); version")
  , ("scripts/driftline/deploy_driftd.sh", "Installs or updates the Driftline hosting service driftd on a VM over ssh")
  , ("scripts/driftline/publish_desktop.sh", "Signs a Driftline desktop release and uploads it to the R2 auto-updater")
  , ("scripts/installers/build_macos_pkg.sh", "Builds the macOS .pkg installer with pkgbuild and productbuild")
  , ("scripts/installers/horeyeus.iss", "Inno Setup 6 script for the Windows installer wizard")
  , ("scripts/installers/publish_update.sh", "Uploads CI build outputs of a version to R2 so installed browsers update")
  , ("scripts/installers/set_version.sh", "Writes a release version into Makefile, CMakeLists.txt and updater.hpp")
  , ("scripts/installers/smoke_macos.sh", "Installs a built .pkg on a clean Mac and checks start, pages and upgrade")
  , ("scripts/installers/smoke_windows.ps1", "Installs a built Windows setup on a clean PC and checks start, pages, upgrade")
  , ("tests/passkey_interop/build.sh", "Builds the passkey interop test harness with the Makefile compiler and flags")
  , ("scripts/legend/Legend.hs", "This legend: scans the C++ sources and prints files, sections, symbols, lines")
  , ("scripts/legend/Descriptions.hs", "Joins the legend description modules into the two tables Legend.hs reads")
  , ("scripts/legend/Descriptions/LinuxUi.hs", "Legend descriptions for the Linux GTK port, src/browser_ui.cpp")
  , ("scripts/legend/Descriptions/MacUi.hs", "Legend descriptions for the macOS port, src/browser_ui_macos.mm")
  , ("scripts/legend/Descriptions/WindowsUi.hs", "Legend descriptions for the Windows port, browser_ui.hpp, main, launcher")
  , ("scripts/legend/Descriptions/Passkeys.hs", "Legend descriptions for passkeys, the vault and the passkey interop test")
  , ("scripts/legend/Descriptions/Pages.hs", "Legend descriptions for the built-in horeyeus:// pages and their styles")
  , ("scripts/legend/Descriptions/Ai.hs", "Legend descriptions for the AI companion, src/ai_*.hpp")
  , ("scripts/legend/Descriptions/Core.hs", "Legend descriptions for config, updater, privacy, navigation, Go, tests")
  , ("scripts/legend/Descriptions/Tooling.hs", "Legend descriptions for build files and scripts (this file)")
  ]

symbols :: [(FilePath, [(String, String)])]
symbols = []
