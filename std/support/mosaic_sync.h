#ifndef MOSAIC_SYNC_H
#define MOSAIC_SYNC_H

typedef long long mosaic_sync_handle;

mosaic_sync_handle mosaic_sync_mutex_new(void);
int mosaic_sync_mutex_lock(mosaic_sync_handle mutex);
int mosaic_sync_mutex_try_lock(mosaic_sync_handle mutex);
int mosaic_sync_mutex_unlock(mosaic_sync_handle mutex);
void mosaic_sync_mutex_free(mosaic_sync_handle mutex);

mosaic_sync_handle mosaic_sync_rwlock_new(void);
int mosaic_sync_rwlock_read_lock(mosaic_sync_handle lock);
int mosaic_sync_rwlock_try_read_lock(mosaic_sync_handle lock);
int mosaic_sync_rwlock_read_unlock(mosaic_sync_handle lock);
int mosaic_sync_rwlock_write_lock(mosaic_sync_handle lock);
int mosaic_sync_rwlock_try_write_lock(mosaic_sync_handle lock);
int mosaic_sync_rwlock_write_unlock(mosaic_sync_handle lock);
void mosaic_sync_rwlock_free(mosaic_sync_handle lock);

mosaic_sync_handle mosaic_sync_condvar_new(void);
int mosaic_sync_condvar_wait(mosaic_sync_handle condvar, mosaic_sync_handle mutex);
int mosaic_sync_condvar_signal(mosaic_sync_handle condvar);
int mosaic_sync_condvar_broadcast(mosaic_sync_handle condvar);
void mosaic_sync_condvar_free(mosaic_sync_handle condvar);

#endif
