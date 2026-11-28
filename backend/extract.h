#ifndef ORBIT_EXTRACT_H
#define ORBIT_EXTRACT_H
#include <stdbool.h>
#include <stddef.h>
/* Rename a regular file without ever replacing an existing name. */
int extract_publish_file(int from_dir, const char *from, int to_dir, const char *to);
/* Remove one of Orbit's own staging folders; never follows links. */
int extract_remove_tree(int parent, const char *name, const char *path);
/* A single name exFAT can store that is not one of Orbit's own (".orbit-"). */
bool extract_name_ok(const char *name);
#endif
