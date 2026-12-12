# Changelog

All notable changes are listed here. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and versions follow [Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added
- `axtui package`: bundles the shared libraries an app needs, signs with a Developer ID and the hardened runtime, and
  makes a `.dmg` (an AppImage on Linux, a zip on Windows).
- `axtui notarize`: notarizes with Apple using a keychain profile or CI credentials, with `--no-wait` and `--check`.
- MIT license, contributing guide, changelog and CI.

### Changed
- The repository is split into `lib/` (with `include/` and `src/`), `desktop/` (`config/`, `host/`, `cli/`) and one
  folder per example with its own tests. All programs are built into `build/bin`.
- The GX interface prototype moved out of this repository.

## [0.1.0]

### Added
- The AXTUI library, its examples (hello, gallery, globe, sysmon, mag), and `axtui-host` with the `axtui` CLI.
