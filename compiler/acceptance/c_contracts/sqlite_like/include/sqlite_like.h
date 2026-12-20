#ifndef MOSAIC_ACCEPTANCE_SQLITE_LIKE_H
#define MOSAIC_ACCEPTANCE_SQLITE_LIKE_H

#define SQLITE_OK 0
#define SQLITE_BUSY 5

typedef struct sqlite_like sqlite_like;

int sqlite_like_open(const char* path, sqlite_like** out);
int sqlite_like_close(sqlite_like* db);

#endif
