/* Replaces runtime/layered_stage/entries.inc. */
int ki_n64_canyon_draw_back(uint16_t *p, const KiLayeredAsset *a, const int32_t points[44][3],
                            uint16_t *native, size_t words, unsigned layers) {
    return layered_foreground(p, a, points, 0, native, words, layers);
}

int ki_n64_layered_draw_front(uint16_t *p, const KiLayeredAsset *a, const int32_t points[44][3],
                              uint16_t *native, size_t words) {
    assert(a && (a->bytes == 4020 * 512 || a->bytes == 3212 * 512));
    // The native painter masks bit 15 on reads and writes. The final display
    // conversion masks untouched pixels too.
    return layered_foreground(p, a, points, 1, native, words, KI_CANYON_ALL_LAYERS);
}
