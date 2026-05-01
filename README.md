# Litebase

<p align="center">
	<img src="assets/litebase-logo.png" alt="Litebase logo" width="220" />
</p>

<p align="center">
	A lightweight competitor to PostgreSQL. Local-first, fast to start, and easy to self-host.
</p>

<p align="center">
	<a href="docs/README.md">Docs</a> | <a href="docs/architecture.md">Architecture</a> | <a href="docs/storage.md">Storage</a> | <a href="docs/community.md">Community</a>
</p>

<p align="center">
	<a href="https://github.com/Iitebase/Litebase/actions/workflows/ci.yml"><img src="https://github.com/Iitebase/Litebase/actions/workflows/ci.yml/badge.svg" alt="CI" /></a>
	<a href="https://github.com/Iitebase/Litebase/actions/workflows/release.yml"><img src="https://github.com/Iitebase/Litebase/actions/workflows/release.yml/badge.svg" alt="Release" /></a>
	<a href="LICENSE"><img src="https://img.shields.io/badge/license-VPL%201.0-blue" alt="License" /></a>
</p>

## Why Litebase

- Minimal, auditable C codebase with predictable memory usage.
- Fast startup and a simple CLI for local-first workflows.
- Single file storage with atomic commits for safety.
- Familiar SQL surface without heavy complexity.

## Quickstart

1. Download a release for your OS from GitHub Releases.
2. Run the CLI: `./litebase path_to_db_file`.
3. Use SQL directly from the prompt.

For build-from-source and full usage, see docs/README.md.

## MVP SQL

- CREATE TABLE, INSERT, SELECT, UPDATE, DELETE
- WHERE with =, <, >, AND, OR
- ORDER BY (single column)
- LIMIT + OFFSET
- COUNT aggregate

## Architecture at a glance

- Parser -> Planner -> Execution engine -> Storage layer
- Clear module boundaries and testable APIs

Full details live in docs/architecture.md and docs/storage.md.

## Community

- Contributing: CONTRIBUTING.md
- Code of conduct: CODE_OF_CONDUCT.md
- Security: SECURITY.md
- Support: SUPPORT.md
- Governance: GOVERNANCE.md

Branch protection and release policy: docs/community.md

## Roadmap

- Index subsystem (B+ tree) and catalog metadata
- Optional WAL-based transactions
- More SQL expressions and operators

## License

VidArt Public License (VPL) v1.0. See LICENSE.
