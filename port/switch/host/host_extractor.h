/*
HOST_EXTRACTOR.H

What the disc image reader (the game's port/linux/src/xiso.c, built in the
host with HALO_EXTRACTOR_STANDALONE) calls from the game's platform layer
past the platform_log its standalone guard declares: the maps and bink
folders of the data root, which host_main.c answers. build.py includes this
first in that one compile.
*/

#ifndef HOST_EXTRACTOR_H
#define HOST_EXTRACTOR_H

/* (platform.h's: the folder root/<name>, where the host looks for the maps
(root/maps/ui.map); 1 if it is there, or for _make, made) */
int platform_assets_folder(const char *root, const char *name, char *path, unsigned long size);
int platform_assets_folder_make(const char *root, const char *name, char *path, unsigned long size);

#endif
