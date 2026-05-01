# Index Design (Planned)

Litebase MVP does not implement indexes, but the intended design is:

- B+ tree per indexed column
- Keys stored in sorted order with row ids as payload
- Leaf nodes linked for range scans
- Fanout sized to fit in a fixed 4KB page

The storage layer can later add index pages and catalog metadata for index definitions.
