#include "lb_storage.h"
#include "lb_util.h"

#include <errno.h>

#ifdef _WIN32
#include <windows.h>
#include <io.h>
#else
#include <unistd.h>
#endif

#define LB_MAGIC "LITEBASE"
#define LB_MAGIC_LEN 8
#define LB_VERSION 1
#define LB_MAX_TABLES 1024
#define LB_MAX_COLUMNS 256
#define LB_MAX_NAME_LEN 128
#define LB_MAX_TEXT_LEN (1024u * 1024u)

typedef struct {
    char magic[LB_MAGIC_LEN];
    uint32_t version;
    uint32_t table_count;
    uint32_t file_crc;
    uint32_t reserved;
} LB_FileHeader;

static bool lb_write_bytes(FILE *f, const void *data, size_t len, uint32_t *crc, LB_Error *err) {
    if (len == 0) {
        return true;
    }
    if (fwrite(data, 1, len, f) != len) {
        lb_error_set(err, LB_ERR_IO, "failed to write file");
        return false;
    }
    if (crc) {
        *crc = lb_fnv1a32((const uint8_t *)data, len, *crc);
    }
    return true;
}

static bool lb_write_u16(FILE *f, uint16_t v, uint32_t *crc, LB_Error *err) {
    uint8_t buf[2];
    buf[0] = (uint8_t)(v & 0xFFu);
    buf[1] = (uint8_t)((v >> 8) & 0xFFu);
    return lb_write_bytes(f, buf, sizeof(buf), crc, err);
}

static bool lb_write_u32(FILE *f, uint32_t v, uint32_t *crc, LB_Error *err) {
    uint8_t buf[4];
    buf[0] = (uint8_t)(v & 0xFFu);
    buf[1] = (uint8_t)((v >> 8) & 0xFFu);
    buf[2] = (uint8_t)((v >> 16) & 0xFFu);
    buf[3] = (uint8_t)((v >> 24) & 0xFFu);
    return lb_write_bytes(f, buf, sizeof(buf), crc, err);
}

static bool lb_write_u64(FILE *f, uint64_t v, uint32_t *crc, LB_Error *err) {
    uint8_t buf[8];
    buf[0] = (uint8_t)(v & 0xFFu);
    buf[1] = (uint8_t)((v >> 8) & 0xFFu);
    buf[2] = (uint8_t)((v >> 16) & 0xFFu);
    buf[3] = (uint8_t)((v >> 24) & 0xFFu);
    buf[4] = (uint8_t)((v >> 32) & 0xFFu);
    buf[5] = (uint8_t)((v >> 40) & 0xFFu);
    buf[6] = (uint8_t)((v >> 48) & 0xFFu);
    buf[7] = (uint8_t)((v >> 56) & 0xFFu);
    return lb_write_bytes(f, buf, sizeof(buf), crc, err);
}

static bool lb_write_header(FILE *f, const LB_FileHeader *header, LB_Error *err) {
    if (!lb_write_bytes(f, header->magic, LB_MAGIC_LEN, NULL, err)) {
        return false;
    }
    if (!lb_write_u32(f, header->version, NULL, err)) {
        return false;
    }
    if (!lb_write_u32(f, header->table_count, NULL, err)) {
        return false;
    }
    if (!lb_write_u32(f, header->file_crc, NULL, err)) {
        return false;
    }
    if (!lb_write_u32(f, header->reserved, NULL, err)) {
        return false;
    }
    return true;
}

static bool lb_read_bytes(FILE *f, void *out, size_t len, uint32_t *crc, LB_Error *err) {
    if (len == 0) {
        return true;
    }
    if (fread(out, 1, len, f) != len) {
        lb_error_set(err, LB_ERR_IO, "failed to read file");
        return false;
    }
    if (crc) {
        *crc = lb_fnv1a32((const uint8_t *)out, len, *crc);
    }
    return true;
}

static bool lb_read_u16(FILE *f, uint16_t *out, uint32_t *crc, LB_Error *err) {
    uint8_t buf[2];
    if (!lb_read_bytes(f, buf, sizeof(buf), crc, err)) {
        return false;
    }
    *out = (uint16_t)buf[0] | ((uint16_t)buf[1] << 8);
    return true;
}

static bool lb_read_u32(FILE *f, uint32_t *out, uint32_t *crc, LB_Error *err) {
    uint8_t buf[4];
    if (!lb_read_bytes(f, buf, sizeof(buf), crc, err)) {
        return false;
    }
    *out = (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) | ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
    return true;
}

static bool lb_read_u64(FILE *f, uint64_t *out, uint32_t *crc, LB_Error *err) {
    uint8_t buf[8];
    if (!lb_read_bytes(f, buf, sizeof(buf), crc, err)) {
        return false;
    }
    *out = (uint64_t)buf[0] | ((uint64_t)buf[1] << 8) | ((uint64_t)buf[2] << 16) | ((uint64_t)buf[3] << 24) |
           ((uint64_t)buf[4] << 32) | ((uint64_t)buf[5] << 40) | ((uint64_t)buf[6] << 48) | ((uint64_t)buf[7] << 56);
    return true;
}

static bool lb_read_header(FILE *f, LB_FileHeader *header, LB_Error *err) {
    if (!lb_read_bytes(f, header->magic, LB_MAGIC_LEN, NULL, err)) {
        return false;
    }
    if (!lb_read_u32(f, &header->version, NULL, err)) {
        return false;
    }
    if (!lb_read_u32(f, &header->table_count, NULL, err)) {
        return false;
    }
    if (!lb_read_u32(f, &header->file_crc, NULL, err)) {
        return false;
    }
    if (!lb_read_u32(f, &header->reserved, NULL, err)) {
        return false;
    }
    return true;
}

static bool lb_fsync(FILE *f, LB_Error *err) {
    if (!f) {
        return false;
    }
    if (fflush(f) != 0) {
        lb_error_set(err, LB_ERR_IO, "fflush failed");
        return false;
    }
#ifdef _WIN32
    int fd = _fileno(f);
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    if (h == INVALID_HANDLE_VALUE) {
        lb_error_set(err, LB_ERR_IO, "invalid file handle");
        return false;
    }
    if (!FlushFileBuffers(h)) {
        lb_error_set(err, LB_ERR_IO, "FlushFileBuffers failed");
        return false;
    }
#else
    int fd = fileno(f);
    if (fd < 0 || fsync(fd) != 0) {
        lb_error_set(err, LB_ERR_IO, "fsync failed");
        return false;
    }
#endif
    return true;
}

static bool lb_atomic_replace(const char *tmp_path, const char *dst_path, LB_Error *err) {
#ifdef _WIN32
    if (!MoveFileExA(tmp_path, dst_path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        lb_error_set(err, LB_ERR_IO, "MoveFileEx failed");
        return false;
    }
#else
    if (rename(tmp_path, dst_path) != 0) {
        lb_error_set(err, LB_ERR_IO, "rename failed");
        return false;
    }
#endif
    return true;
}

LB_Result lb_storage_load(LB_Database *db, LB_Error *err) {
    if (!db || !db->path) {
        lb_error_set(err, LB_ERR_INTERNAL, "invalid db");
        return LB_ERR_INTERNAL;
    }

    FILE *f = fopen(db->path, "rb");
    if (!f) {
        lb_error_set(err, LB_ERR_IO, "failed to open database");
        return LB_ERR_IO;
    }

    LB_FileHeader header;
    if (!lb_read_header(f, &header, err)) {
        fclose(f);
        return LB_ERR_IO;
    }

    if (memcmp(header.magic, LB_MAGIC, LB_MAGIC_LEN) != 0 || header.version != LB_VERSION) {
        fclose(f);
        lb_error_set(err, LB_ERR_CORRUPT, "invalid database header");
        return LB_ERR_CORRUPT;
    }
    if (header.table_count > LB_MAX_TABLES) {
        fclose(f);
        lb_error_set(err, LB_ERR_CORRUPT, "table count too large");
        return LB_ERR_CORRUPT;
    }

    uint32_t crc = 2166136261u;

    db->table_count = 0;
    db->tables = NULL;

    if (header.table_count == 0) {
        fclose(f);
        return LB_OK;
    }

    db->tables = (LB_Table *)calloc(header.table_count, sizeof(LB_Table));
    if (!db->tables) {
        fclose(f);
        lb_error_set(err, LB_ERR_OOM, "out of memory");
        return LB_ERR_OOM;
    }

    for (uint32_t t = 0; t < header.table_count; ++t) {
        LB_Table *table = &db->tables[t];
        uint16_t name_len = 0;
        if (!lb_read_u16(f, &name_len, &crc, err)) {
            fclose(f);
            return LB_ERR_IO;
        }
        if (name_len == 0 || name_len > LB_MAX_NAME_LEN) {
            fclose(f);
            lb_error_set(err, LB_ERR_CORRUPT, "invalid table name length");
            return LB_ERR_CORRUPT;
        }
        char name_buf[LB_MAX_NAME_LEN + 1];
        if (!lb_read_bytes(f, name_buf, name_len, &crc, err)) {
            fclose(f);
            return LB_ERR_IO;
        }
        name_buf[name_len] = '\0';

        uint16_t col_count = 0;
        if (!lb_read_u16(f, &col_count, &crc, err)) {
            fclose(f);
            return LB_ERR_IO;
        }
        if (col_count == 0 || col_count > LB_MAX_COLUMNS) {
            fclose(f);
            lb_error_set(err, LB_ERR_CORRUPT, "invalid column count");
            return LB_ERR_CORRUPT;
        }

        uint64_t row_count = 0;
        if (!lb_read_u64(f, &row_count, &crc, err)) {
            fclose(f);
            return LB_ERR_IO;
        }

        LB_Result res = lb_schema_init(&table->schema, name_buf, col_count, err);
        if (res != LB_OK) {
            fclose(f);
            return res;
        }

        for (uint16_t c = 0; c < col_count; ++c) {
            uint16_t col_name_len = 0;
            if (!lb_read_u16(f, &col_name_len, &crc, err)) {
                fclose(f);
                return LB_ERR_IO;
            }
            if (col_name_len == 0 || col_name_len > LB_MAX_NAME_LEN) {
                fclose(f);
                lb_error_set(err, LB_ERR_CORRUPT, "invalid column name length");
                return LB_ERR_CORRUPT;
            }
            char col_name_buf[LB_MAX_NAME_LEN + 1];
            if (!lb_read_bytes(f, col_name_buf, col_name_len, &crc, err)) {
                fclose(f);
                return LB_ERR_IO;
            }
            col_name_buf[col_name_len] = '\0';

            uint8_t type = 0;
            if (!lb_read_bytes(f, &type, 1, &crc, err)) {
                fclose(f);
                return LB_ERR_IO;
            }
            if (type < LB_TYPE_INT || type > LB_TYPE_BOOL) {
                fclose(f);
                lb_error_set(err, LB_ERR_CORRUPT, "invalid column type");
                return LB_ERR_CORRUPT;
            }

            table->schema.columns[c].name = lb_strdup(col_name_buf, err);
            if (!table->schema.columns[c].name) {
                fclose(f);
                return LB_ERR_OOM;
            }
            table->schema.columns[c].type = (LB_Type)type;
        }

        if (row_count > 0) {
            table->rows = (LB_Row *)calloc((size_t)row_count, sizeof(LB_Row));
            if (!table->rows) {
                fclose(f);
                lb_error_set(err, LB_ERR_OOM, "out of memory");
                return LB_ERR_OOM;
            }
        }
        table->row_count = row_count;

        uint32_t bitmap_len = (col_count + 7u) / 8u;
        uint8_t *bitmap = NULL;
        if (bitmap_len > 0) {
            bitmap = (uint8_t *)malloc(bitmap_len);
            if (!bitmap) {
                fclose(f);
                lb_error_set(err, LB_ERR_OOM, "out of memory");
                return LB_ERR_OOM;
            }
        }

        for (uint64_t r = 0; r < row_count; ++r) {
            LB_Row *row = &table->rows[r];
            row->values = (LB_Value *)calloc(col_count, sizeof(LB_Value));
            if (!row->values) {
                free(bitmap);
                fclose(f);
                lb_error_set(err, LB_ERR_OOM, "out of memory");
                return LB_ERR_OOM;
            }

            if (bitmap_len > 0) {
                if (!lb_read_bytes(f, bitmap, bitmap_len, &crc, err)) {
                    free(bitmap);
                    fclose(f);
                    return LB_ERR_IO;
                }
            }

            for (uint32_t c = 0; c < col_count; ++c) {
                bool is_null = false;
                if (bitmap_len > 0) {
                    uint8_t byte = bitmap[c / 8u];
                    is_null = (byte >> (c % 8u)) & 1u;
                }
                if (is_null) {
                    row->values[c] = lb_value_null();
                    continue;
                }

                LB_Type type = table->schema.columns[c].type;
                switch (type) {
                    case LB_TYPE_INT: {
                        uint64_t tmp = 0;
                        if (!lb_read_u64(f, &tmp, &crc, err)) {
                            free(bitmap);
                            fclose(f);
                            return LB_ERR_IO;
                        }
                        row->values[c] = lb_value_int((int64_t)tmp);
                        break;
                    }
                    case LB_TYPE_FLOAT: {
                        uint64_t bits = 0;
                        if (!lb_read_u64(f, &bits, &crc, err)) {
                            free(bitmap);
                            fclose(f);
                            return LB_ERR_IO;
                        }
                        double val = 0.0;
                        memcpy(&val, &bits, sizeof(double));
                        row->values[c] = lb_value_float(val);
                        break;
                    }
                    case LB_TYPE_BOOL: {
                        uint8_t b = 0;
                        if (!lb_read_bytes(f, &b, 1, &crc, err)) {
                            free(bitmap);
                            fclose(f);
                            return LB_ERR_IO;
                        }
                        row->values[c] = lb_value_bool(b ? 1 : 0);
                        break;
                    }
                    case LB_TYPE_TEXT: {
                        uint32_t len = 0;
                        if (!lb_read_u32(f, &len, &crc, err)) {
                            free(bitmap);
                            fclose(f);
                            return LB_ERR_IO;
                        }
                        if (len > LB_MAX_TEXT_LEN) {
                            free(bitmap);
                            fclose(f);
                            lb_error_set(err, LB_ERR_CORRUPT, "text length too large");
                            return LB_ERR_CORRUPT;
                        }
                        char *buf = (char *)malloc(len + 1);
                        if (!buf) {
                            free(bitmap);
                            fclose(f);
                            lb_error_set(err, LB_ERR_OOM, "out of memory");
                            return LB_ERR_OOM;
                        }
                        if (!lb_read_bytes(f, buf, len, &crc, err)) {
                            free(buf);
                            free(bitmap);
                            fclose(f);
                            return LB_ERR_IO;
                        }
                        buf[len] = '\0';
                        row->values[c].type = LB_TYPE_TEXT;
                        row->values[c].as.s.data = buf;
                        row->values[c].as.s.len = len;
                        break;
                    }
                    default:
                        free(bitmap);
                        fclose(f);
                        lb_error_set(err, LB_ERR_CORRUPT, "invalid column type");
                        return LB_ERR_CORRUPT;
                }
            }
        }

        free(bitmap);
        db->table_count += 1;
    }

    if (crc != header.file_crc) {
        fclose(f);
        lb_error_set(err, LB_ERR_CORRUPT, "checksum mismatch");
        return LB_ERR_CORRUPT;
    }

    fclose(f);
    return LB_OK;
}

LB_Result lb_storage_save(LB_Database *db, LB_Error *err) {
    if (!db || !db->path) {
        lb_error_set(err, LB_ERR_INTERNAL, "invalid db");
        return LB_ERR_INTERNAL;
    }
    if (db->read_only) {
        lb_error_set(err, LB_ERR_TXN, "database is read-only");
        return LB_ERR_TXN;
    }

    size_t path_len = strlen(db->path);
    char *tmp_path = (char *)malloc(path_len + 5);
    if (!tmp_path) {
        lb_error_set(err, LB_ERR_OOM, "out of memory");
        return LB_ERR_OOM;
    }
    snprintf(tmp_path, path_len + 5, "%s.tmp", db->path);

    FILE *f = fopen(tmp_path, "wb");
    if (!f) {
        free(tmp_path);
        lb_error_set(err, LB_ERR_IO, "failed to create temp file");
        return LB_ERR_IO;
    }

    LB_FileHeader header;
    memcpy(header.magic, LB_MAGIC, LB_MAGIC_LEN);
    header.version = LB_VERSION;
    header.table_count = db->table_count;
    header.file_crc = 0;
    header.reserved = 0;

    if (!lb_write_header(f, &header, err)) {
        fclose(f);
        free(tmp_path);
        return LB_ERR_IO;
    }

    uint32_t crc = 2166136261u;

    for (uint32_t t = 0; t < db->table_count; ++t) {
        const LB_Table *table = &db->tables[t];
        uint16_t name_len = (uint16_t)strlen(table->schema.name);
        if (name_len == 0 || name_len > LB_MAX_NAME_LEN) {
            fclose(f);
            free(tmp_path);
            lb_error_set(err, LB_ERR_SCHEMA, "invalid table name length");
            return LB_ERR_SCHEMA;
        }
        if (!lb_write_u16(f, name_len, &crc, err) ||
            !lb_write_bytes(f, table->schema.name, name_len, &crc, err)) {
            fclose(f);
            free(tmp_path);
            return LB_ERR_IO;
        }

        if (table->schema.column_count == 0 || table->schema.column_count > LB_MAX_COLUMNS) {
            fclose(f);
            free(tmp_path);
            lb_error_set(err, LB_ERR_SCHEMA, "invalid column count");
            return LB_ERR_SCHEMA;
        }

        if (!lb_write_u16(f, (uint16_t)table->schema.column_count, &crc, err) ||
            !lb_write_u64(f, table->row_count, &crc, err)) {
            fclose(f);
            free(tmp_path);
            return LB_ERR_IO;
        }

        for (uint32_t c = 0; c < table->schema.column_count; ++c) {
            const LB_Column *col = &table->schema.columns[c];
            uint16_t col_name_len = (uint16_t)strlen(col->name);
            if (col_name_len == 0 || col_name_len > LB_MAX_NAME_LEN) {
                fclose(f);
                free(tmp_path);
                lb_error_set(err, LB_ERR_SCHEMA, "invalid column name length");
                return LB_ERR_SCHEMA;
            }
            uint8_t type = (uint8_t)col->type;
            if (!lb_write_u16(f, col_name_len, &crc, err) ||
                !lb_write_bytes(f, col->name, col_name_len, &crc, err) ||
                !lb_write_bytes(f, &type, 1, &crc, err)) {
                fclose(f);
                free(tmp_path);
                return LB_ERR_IO;
            }
        }

        uint32_t bitmap_len = (table->schema.column_count + 7u) / 8u;
        uint8_t *bitmap = NULL;
        if (bitmap_len > 0) {
            bitmap = (uint8_t *)calloc(bitmap_len, 1);
            if (!bitmap) {
                fclose(f);
                free(tmp_path);
                lb_error_set(err, LB_ERR_OOM, "out of memory");
                return LB_ERR_OOM;
            }
        }

        for (uint64_t r = 0; r < table->row_count; ++r) {
            if (bitmap_len > 0) {
                memset(bitmap, 0, bitmap_len);
            }
            const LB_Row *row = &table->rows[r];
            for (uint32_t c = 0; c < table->schema.column_count; ++c) {
                if (row->values[c].type == LB_TYPE_NULL) {
                    bitmap[c / 8u] |= (uint8_t)(1u << (c % 8u));
                }
            }
            if (bitmap_len > 0) {
                if (!lb_write_bytes(f, bitmap, bitmap_len, &crc, err)) {
                    free(bitmap);
                    fclose(f);
                    free(tmp_path);
                    return LB_ERR_IO;
                }
            }

            for (uint32_t c = 0; c < table->schema.column_count; ++c) {
                const LB_Value *val = &row->values[c];
                if (val->type == LB_TYPE_NULL) {
                    continue;
                }
                switch (table->schema.columns[c].type) {
                    case LB_TYPE_INT:
                        if (!lb_write_u64(f, (uint64_t)val->as.i, &crc, err)) {
                            free(bitmap);
                            fclose(f);
                            free(tmp_path);
                            return LB_ERR_IO;
                        }
                        break;
                    case LB_TYPE_FLOAT: {
                        uint64_t bits = 0;
                        double dv = val->as.f;
                        memcpy(&bits, &dv, sizeof(double));
                        if (!lb_write_u64(f, bits, &crc, err)) {
                            free(bitmap);
                            fclose(f);
                            free(tmp_path);
                            return LB_ERR_IO;
                        }
                        break;
                    }
                    case LB_TYPE_BOOL: {
                        uint8_t b = val->as.b ? 1u : 0u;
                        if (!lb_write_bytes(f, &b, 1, &crc, err)) {
                            free(bitmap);
                            fclose(f);
                            free(tmp_path);
                            return LB_ERR_IO;
                        }
                        break;
                    }
                    case LB_TYPE_TEXT: {
                        uint32_t len = val->as.s.len;
                        if (len > LB_MAX_TEXT_LEN) {
                            free(bitmap);
                            fclose(f);
                            free(tmp_path);
                            lb_error_set(err, LB_ERR_SCHEMA, "text length too large");
                            return LB_ERR_SCHEMA;
                        }
                        if (!lb_write_u32(f, len, &crc, err) ||
                            !lb_write_bytes(f, val->as.s.data, len, &crc, err)) {
                            free(bitmap);
                            fclose(f);
                            free(tmp_path);
                            return LB_ERR_IO;
                        }
                        break;
                    }
                    default:
                        free(bitmap);
                        fclose(f);
                        free(tmp_path);
                        lb_error_set(err, LB_ERR_SCHEMA, "invalid column type");
                        return LB_ERR_SCHEMA;
                }
            }
        }

        free(bitmap);
    }

    header.file_crc = crc;
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        free(tmp_path);
        lb_error_set(err, LB_ERR_IO, "failed to seek header");
        return LB_ERR_IO;
    }
    if (!lb_write_header(f, &header, err)) {
        fclose(f);
        free(tmp_path);
        return LB_ERR_IO;
    }

    if (!lb_fsync(f, err)) {
        fclose(f);
        free(tmp_path);
        return LB_ERR_IO;
    }
    fclose(f);

    if (!lb_atomic_replace(tmp_path, db->path, err)) {
        free(tmp_path);
        return LB_ERR_IO;
    }

    free(tmp_path);
    db->dirty = false;
    return LB_OK;
}
