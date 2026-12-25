# Keep compatibility ROM object names stable while locating their subsystem sources.
N64_PLATFORM_ROOT := $(ROOT)/platform/n64
N64_PLATFORM_DIRS := $(addprefix $(N64_PLATFORM_ROOT)/src/,frontend frontend/media runtime io audio diagnostics)
RSPASFLAGS += -I$(ROOT)
vpath %.c $(N64_PLATFORM_ROOT) $(N64_PLATFORM_DIRS)
vpath %.cpp $(N64_PLATFORM_DIRS)
vpath %.S $(N64_PLATFORM_ROOT) $(N64_PLATFORM_DIRS)
