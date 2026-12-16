#include "std_sqlite3.h"
#include <sqlite3.h>
#include <stdlib.h>
#include <string.h>

uint8_t *xstd_sqlite3_open(x_string path) {
    sqlite3 *db = NULL;
    if (sqlite3_open(xstr_to_cstr(path), &db) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return NULL;
    }
    return (uint8_t *)db;
}

void xstd_sqlite3_close(uint8_t *handle) {
    if (handle) sqlite3_close((sqlite3 *)handle);
}

bool xstd_sqlite3_exec(uint8_t *handle, x_string sql) {
    if (!handle) return false;
    char *errmsg = NULL;
    int rc = sqlite3_exec((sqlite3 *)handle, xstr_to_cstr(sql), NULL, NULL, &errmsg);
    if (errmsg) sqlite3_free(errmsg);
    return rc == SQLITE_OK;
}

int64_t xstd_sqlite3_query_int(uint8_t *handle, x_string sql) {
    if (!handle) return 0;
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2((sqlite3 *)handle, xstr_to_cstr(sql), -1, &stmt, NULL) != SQLITE_OK) return 0;
    int64_t result = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) result = sqlite3_column_int64(stmt, 0);
    sqlite3_finalize(stmt);
    return result;
}

x_string xstd_sqlite3_query_string(uint8_t *handle, x_string sql) {
    if (!handle) return xstr_from_cstr("");
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2((sqlite3 *)handle, xstr_to_cstr(sql), -1, &stmt, NULL) != SQLITE_OK) return xstr_from_cstr("");
    x_string result = xstr_from_cstr("");
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char *text = sqlite3_column_text(stmt, 0);
        int len = sqlite3_column_bytes(stmt, 0);
        result = xstr_from_bytes((const char *)text, len);
    }
    sqlite3_finalize(stmt);
    return result;
}
