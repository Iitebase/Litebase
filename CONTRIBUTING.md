# Contributing to Litebase

Thanks for helping build Litebase. We keep the project small, auditable, and easy to maintain.

## Ground rules

- C11 only, no compiler extensions unless justified.
- Prefer clarity over cleverness.
- Avoid new dependencies unless there is a strong reason.
- Keep changes focused and easy to review.

## Build and test

- Release build: `make`
- Debug build: `make debug`
- Tests: `make test`

### Windows (MSYS2)

Run in the MSYS2 MinGW64 shell:

- `pacman -S --needed mingw-w64-x86_64-gcc make`
- `make`
- `make test`

## Submitting a PR

- Open an issue first for non-trivial changes.
- Keep PRs small and focused.
- Include tests for new behavior or bug fixes.
- Update docs when behavior changes.

## Code style

- Follow existing file structure and naming.
- Use explicit error handling and clean ownership rules.
- Add comments only when logic is not obvious.

## Security

Please do not report security issues in public issues. See SECURITY.md.
