#ifndef ACCEPTANCE_REGISTRY_H
#define ACCEPTANCE_REGISTRY_H

typedef void (*registry_callback)(void* context, int value);

void registry_set(registry_callback callback, void* context);
void registry_clear(void);
int registry_active(void);
void registry_fire(int value);

#endif
