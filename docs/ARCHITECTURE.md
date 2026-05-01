# Architecture

Litebase is organized into explicit, testable subsystems:

- Parser: tokenization and AST construction for SQL statements.
- Planner: schema binding and plan creation with resolved column indices.
- Execution engine: iterator-style operators for scan, filter, project, sort, limit, and aggregate.
- Storage: load/save of the single database file, row encoding, and atomic replacement.
- CLI: a small REPL that compiles statements into plans and executes them.

## Data Flow

SQL text -> tokenizer -> AST -> planner -> plan -> execution -> results or mutations

Each stage is a separate module with narrow C APIs so testing is possible in isolation.
