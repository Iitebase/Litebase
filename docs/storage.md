# Storage Format

Litebase uses a single file with a simple binary layout. All integers are little-endian.

## File Header

- Magic: 8 bytes: "LITEBASE"
- Version: uint32
- Table count: uint32
- File CRC: uint32 (FNV-1a over payload)
- Reserved: uint32

## Table Section

For each table:

- table_name_len: uint16
- table_name: bytes
- column_count: uint16
- row_count: uint64

For each column:

- column_name_len: uint16
- column_name: bytes
- column_type: uint8 (1=int, 2=float, 3=text, 4=bool)

For each row:

- null_bitmap: ceil(column_count/8)
- for each non-null column:
  - int: int64
  - float: IEEE-754 double
  - bool: uint8
  - text: uint32 length + bytes

## Durability

Every statement is committed by writing a new temp file, fsyncing, and atomically replacing the old file. This guarantees either the old or new file is present after crashes.

## Corruption Handling

- Header magic and version checks
- File CRC verification
- Length bounds for names and text
