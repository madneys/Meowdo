#ifndef MEOWDO_STORAGE_H
#define MEOWDO_STORAGE_H

#include "types.h"

/* Initialize paths (if custom_dir is NULL, uses XDG_DATA_HOME / ~/.local/share/meowdo) */
void storage_init_paths(AppPaths *paths, const char *custom_dir);

/* Individual load / save routines */
void storage_load_state(AppState *app);
void storage_save_state(const AppState *app);

void storage_load_todos(AppState *app);
void storage_save_todos(const AppState *app);

void storage_load_dated(AppState *app);
void storage_save_dated(const AppState *app);

void storage_load_monthly(AppState *app);
void storage_save_monthly(const AppState *app);

void storage_load_rules(AppState *app);
void storage_save_rules(const AppState *app);

void storage_load_tags(AppState *app);
void storage_save_tags(const AppState *app);

/* Load or save all data files */
void storage_load_all(AppState *app);
void storage_save_all(const AppState *app);

#endif /* MEOWDO_STORAGE_H */
