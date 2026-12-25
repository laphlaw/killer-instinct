typedef struct {
    KiLayeredCamera camera;
    unsigned fpu_mode;
    KiLayeredProjection projection;
    bool valid;
} KiColiseumCameraTerms;

static KiColiseumCameraTerms coliseum_camera_terms;

static inline void project_layered_simulation(const KiSimulation *simulation,
                                              const float vertices[][3], int32_t out[][3],
                                              unsigned count) {
    const KiLayeredCamera *camera = &simulation->stage_camera.camera;
    if (simulation->stage != KI1_STAGE_COLISEUM) {
        ki_layered_project_count(camera, vertices, out, count);
        return;
    }
    assert(count > 0);
    unsigned fpu_mode;
    __asm__ volatile("cfc1 %0,$31" : "=r"(fpu_mode));
    /* The rounding and flush modes affect the original float setup. */
    fpu_mode &= 0x01000003;
    const KiColiseumCameraTerms *terms = &coliseum_camera_terms;
    if (!terms->valid || terms->fpu_mode != fpu_mode ||
        memcmp(&terms->camera, camera, sizeof *camera)) {
        coliseum_camera_terms = (KiColiseumCameraTerms){
            .camera = *camera,
            .fpu_mode = fpu_mode,
            .valid = true,
            .projection = ki_layered_prepare_projection(camera),
        };
    }
    for (unsigned i = 0; i < count; ++i) {
        ki_layered_project_point(&terms->projection, vertices[i], out[i]);
    }
}
