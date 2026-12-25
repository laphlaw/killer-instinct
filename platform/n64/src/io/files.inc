/* Asset handles over the ROM filesystem or an SD package. Included once by each
 * asset backend, which defines how the source is chosen. */
static void asset_source_init(void);

static bool use_sd;
static bool sd_mounted;

typedef struct {
    bool used;
    FILE *file;
    int rom;
} AssetFile;

static AssetFile files[16];

static void path_for(char *out, size_t bytes, const char *path) {
    while (*path == '/') {
        ++path;
    }
    assertf(*path && !strstr(path, ".."), "Invalid asset path");
    int n = snprintf(out, bytes, "%s%s", use_sd ? "sd:/ki-port/assets/" : "rom:/", path);
    assertf(n > 0 && (size_t)n < bytes, "Asset path too long");
}

bool ki_n64_sd_mount(void) {
    if (!sd_mounted) {
        sd_mounted = debug_init_sdfs("sd:/", -1);
    }
    return sd_mounted;
}

void ki_n64_assets_init(void) {
    asset_source_init();
}

const char *ki_n64_assets_source(void) {
    return use_sd ? "sd" : "rom";
}

void *ki_n64_asset_load(const char *path, int *size) {
    char full[256];
    path_for(full, sizeof full, path);
    return asset_load(full, size);
}

FILE *ki_n64_asset_fopen(const char *path) {
    char full[256];
    path_for(full, sizeof full, path);
    return fopen(full, "rb");
}

int ki_n64_asset_open(const char *path) {
    for (unsigned i = 0; i < sizeof files / sizeof *files; ++i) {
        if (!files[i].used) {
            if (!use_sd) {
                int rom = dfs_open(path);
                if (rom < 0) {
                    return -1;
                }
                files[i] = (AssetFile){.used = true, .rom = rom};
            } else {
                char full[256];
                path_for(full, sizeof full, path);
                FILE *file = fopen(full, "rb");
                if (!file) {
                    return -1;
                }
                files[i] = (AssetFile){.used = true, .file = file, .rom = -1};
            }
            return (int)i;
        }
    }
    return -1;
}

static AssetFile *file_for(int handle) {
    assertf(handle >= 0 && handle < (int)(sizeof files / sizeof *files) && files[handle].used,
            "Invalid asset handle");
    return &files[handle];
}

int ki_n64_asset_seek(int handle, int offset, int origin) {
    KI_BOOT_TRACE("08D: Before data seek", offset);
    AssetFile *f = file_for(handle);
    return f->file ? fseek(f->file, offset, origin) : dfs_seek(f->rom, offset, origin);
}

int ki_n64_asset_size(int handle) {
    AssetFile *f = file_for(handle);
    if (!f->file) {
        return dfs_size(f->rom);
    }
    long position = ftell(f->file);
    if (position < 0 || fseek(f->file, 0, SEEK_END)) {
        return -1;
    }
    long size = ftell(f->file);
    int restored = fseek(f->file, position, SEEK_SET);
    return restored || size < 0 || size > INT_MAX ? -1 : (int)size;
}

int ki_n64_asset_read(void *out, int size, int count, int handle) {
    assertf(size >= 0 && count >= 0 && (!size || count <= INT_MAX / size),
            "Invalid asset read extent");
    AssetFile *f = file_for(handle);
    KI_BOOT_TRACE("08E: Before data read", (uint32_t)size * (uint32_t)count);
    /* Existing DFS callers observe bytes, including a partial final element. */
    return f->file ? (int)fread(out, 1, (size_t)size * count, f->file)
                   : dfs_read(out, size, count, f->rom);
}

void ki_n64_asset_close(int handle) {
    AssetFile *f = file_for(handle);
    if (f->file) {
        fclose(f->file);
    } else {
        dfs_close(f->rom);
    }
    *f = (AssetFile){0};
}

bool ki_n64_asset_read_at(int handle, uint32_t offset, void *out, size_t bytes) {
    return offset <= INT_MAX && bytes <= INT_MAX &&
           ki_n64_asset_seek(handle, (int)offset, SEEK_SET) == 0 &&
           ki_n64_asset_read(out, 1, (int)bytes, handle) == (int)bytes;
}
