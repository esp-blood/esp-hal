# Agent guide

This checkout owns the ESP32-S3 native HAL and its runtime packages.
Begin with `git status --short --branch` and preserve unrelated edits.

## Scope and validation

Read [architecture](docs/architecture.md), [roadmap](docs/roadmap.md) and
[coverage](docs/parity.md). Keep target code independent of ESP-IDF and
product-specific configuration. Hardware facts need a source near their use.
Keep C ABI adapters narrow, with fixed-width types and explicit lifetimes.
Generate register constants in esp-pacs and refresh the snapshot via the
[PAC guide](docs/pac.md). Preserve independent test expectations.
Run `python3 tools/ci/check.py` and the affected [host and native suites](docs/ci.md).
For startup or compiler edits, run the complete native suite without ESP-IDF,
inspect the linked symbols, verify image layout and exercise QEMU.
Never flash emulator fixtures. Follow the [preview criteria](docs/roadmap.md#source-preview-criteria).

## Work in small verified steps

Follow the [pstack feature playbook](https://github.com/cursor/plugins/blob/af458a9b16b38f5777f6961c27cd628910380dfa/pstack/skills/poteto-mode/playbooks/feature.md)
within the owner's authorization.

1. Write the acceptance check first. Identify prerequisites, independent tasks,
   shared writes, and the smallest change each reviewer can verify.
2. Separate compiler, SDK, board, application, and test changes. Assign a
   single owner to shared build configuration and dependency locks.
3. Run the smallest relevant checks. Review the actual product of each stage.
   Record design decisions and their evidence in `docs/decisions.tsv`.
4. Review staged changes. Use the [commit rules](CONTRIBUTING.md). Use English
   for all commit messages, source, and engineering documents. Keep the two
   README files in sync. Only commit authorized work.
5. Stop at local review while private. Never push, post an issue, open a public
   PR, change visibility, or publish without explicit authorization.

Keep private logs, toolchains, binaries and device identifiers out of Git.
Separate host, build, emulation and physical observations. Device operations
need explicit current authorization and a confirmed target and interface.
Never erase by default. Follow the [private terms](LICENSE.md).
