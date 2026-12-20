#include "sqlite_like.h"

#include <stdlib.h>

struct sqlite_like {
    int busy;
};

int sqlite_like_open(const char* path, sqlite_like** out) {
    if (out == 0) {
        return 1;
    }
    sqlite_like* db = malloc(sizeof(*db));
    if (db == 0) {
        *out = 0;
        return 1;
    }
    db->busy = path != 0 && path[0] == 'b';
    *out = db;
    return db->busy ? SQLITE_BUSY : SQLITE_OK;
}

int sqlite_like_close(sqlite_like* db) {
    if (db == 0) {
        return SQLITE_OK;
    }
    if (db->busy) {
        return SQLITE_BUSY;
    }
    free(db);
    return SQLITE_OK;
}

void ignored_close(sqlite_like* db) {
    sqlite_like_close(db);
}

void checked_close(sqlite_like* db) {
    int status = sqlite_like_close(db);
    if (status != SQLITE_OK) {
        return;
    }
}
