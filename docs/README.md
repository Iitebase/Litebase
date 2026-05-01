# Litebase Docs

## Overview

Litebase is a lightweight competitor to PostgreSQL focused on local-first and small deployments. It is not a PostgreSQL clone, and it keeps the core feature set intentionally small.

## Build

- Release build: `make`
- Debug build: `make debug`
- Tests: `make test`

### Windows (MSYS2)

Run in the MSYS2 MinGW64 shell:

- `pacman -S --needed mingw-w64-x86_64-gcc make`
- `make`
- `make test`

## Run

`./litebase path_to_db_file`

Example session:

```
CREATE TABLE users (id INT, name TEXT, active BOOL);
INSERT INTO users (id, name, active) VALUES (1, 'Ada', true);
SELECT id, name FROM users WHERE active = true ORDER BY id LIMIT 10;
```

## SQL Support (MVP)

- CREATE TABLE
- INSERT
- SELECT
- UPDATE
- DELETE
- WHERE with =, <, >, AND, OR
- ORDER BY (single column)
- LIMIT + OFFSET
- COUNT aggregate

## Storage

- Single database file with atomic replacement commits
- Var-length TEXT with length prefix
- Simple corruption checks (magic, version, checksum)

Details: [storage.md](storage.md)

## Architecture

Details: [architecture.md](architecture.md)

## Releases

Auto releases are created on every push to main/master with a deterministic codename.

Naming scheme:

- Release name: `Litebase <Codename> YYYY-MM-DD`
- Tag: `litebase-<codename>-YYYYMMDD-<shortsha>`

Packages:

- Linux/macOS: tar.gz
- Windows: zip + MSI installer + EXE installer

## Community

- Contributing: [CONTRIBUTING.md](../CONTRIBUTING.md)
- Code of conduct: [CODE_OF_CONDUCT.md](../CODE_OF_CONDUCT.md)
- Security: [SECURITY.md](../SECURITY.md)
- Support: [SUPPORT.md](../SUPPORT.md)
- Governance: [GOVERNANCE.md](../GOVERNANCE.md)

Branch protection and release policy: [community.md](community.md)

## Limitations

- No indexes in MVP (design only)
- No joins
- No constraints (no PRIMARY KEY, NOT NULL)
- No multi-statement transactions
